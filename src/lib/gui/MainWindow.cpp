/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Deskflow Developers
 * SPDX-FileCopyrightText: (C) 2024 - 2026 Chris Rizzitello <sithord48@gmail.com>
 * SPDX-FileCopyrightText: (C) 2012 - 2024 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2008 Volker Lanz <vl@fidra.de>
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "MainWindow.h"
#include "ui_MainWindow.h"

#include "Diagnostic.h"
#include "StyleUtils.h"

#include "dialogs/AboutDialog.h"
#include "dialogs/FingerprintDialog.h"
#include "dialogs/ScreenLayoutDialog.h"
#include "dialogs/SettingsDialog.h"

#include "common/LogLevel.h"
#include "common/PlatformInfo.h"
#include "common/Settings.h"
#include "common/UrlConstants.h"
#include "common/VersionInfo.h"
#include "gui/Messages.h"
#include "gui/TlsUtility.h"
#include "gui/core/CoreProcess.h"
#include "gui/ipc/DaemonIpcClient.h"
#include "gui/pages/LogPage.h"
#include "net/FingerprintDatabase.h"
#include "widgets/DropGhost.h"
#include "widgets/KylinMenu.h"
#include "widgets/TitleBar.h"
#include "widgets/StatusBar.h"
#include "transfer/FileTransferClient.h"
#include "transfer/FileTransferServer.h"

#include <QAbstractItemView>
#include <QButtonGroup>
#include <QCheckBox>
#include <QFileDialog>
#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QCloseEvent>
#include <QComboBox>
#include <QLineEdit>
#include <QLocalServer>
#include <QLocalSocket>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMimeData>
#include <QMessageBox>
#include <QMouseEvent>
#include <QNetworkAccessManager>
#include <QNetworkInterface>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QScreen>
#include <QScrollBar>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QGraphicsDropShadowEffect>
#include <QGuiApplication>
#include <QPainter>
#include <QStyle>
#include <QElapsedTimer>
#include <QTimer>
#include <QUrl>
#include <QWindow>

#include <memory>

#if defined(Q_OS_MACOS)
#include <ApplicationServices/ApplicationServices.h>
#endif

#if defined(Q_OS_LINUX) || defined(Q_OS_FREEBSD)
#include <sys/select.h>

#include <X11/Xlib.h>
// X11 用宏定义了 None / Status 这些名字，会把 Qt 里的枚举（CoreMode::None）打断
#undef None
#undef Status
#undef Bool
#endif

using namespace deskflow::gui;

namespace {

/// 文件传输通道：GUI 自己的端口，和 core 的 24800 互不影响
constexpr quint16 kTransferPort = 24801;

/**
 * @brief 读全局鼠标左键状态。
 *
 * 用户拖的是文件管理器里的文件，拖拽过程中我们收不到任何事件，
 * 只能直接问 X server「左键现在还按着吗」。
 */
bool primaryButtonDown()
{
#if defined(Q_OS_LINUX) || defined(Q_OS_FREEBSD)
  static Display *display = XOpenDisplay(nullptr);
  if (!display)
    return false;

  Window root = DefaultRootWindow(display);
  Window rootReturn, childReturn;
  int rootX, rootY, winX, winY;
  unsigned int mask = 0;
  if (!XQueryPointer(display, root, &rootReturn, &childReturn, &rootX, &rootY, &winX, &winY, &mask))
    return false;
  return (mask & Button1Mask) != 0;
#else
  return false;
#endif
}

/// @brief 指针是否贴在屏幕任意一条边上（拖到边缘才认为"要送到对面"）
bool pointerAtScreenEdge(int margin = 2)
{
  const auto pos = QCursor::pos();
  const auto *screen = QGuiApplication::screenAt(pos);
  if (!screen)
    return false;
  const auto area = screen->geometry();
  return pos.x() - area.left() <= margin || area.right() - pos.x() <= margin ||
         pos.y() - area.top() <= margin || area.bottom() - pos.y() <= margin;
}

/**
 * @brief 从 XdndSelection 里取正在拖拽的文件。
 *
 * 文件管理器拖文件走的是 XDND 协议，数据挂在 XdndSelection 这个选择上，
 * 并不会写进 CLIPBOARD，所以 QClipboard 看不到。这里直接向选择所有者要一次
 * text/uri-list（最多等 200ms，拿不到就算了）。
 */
QStringList xdndFiles()
{
#if defined(Q_OS_LINUX) || defined(Q_OS_FREEBSD)
  static Display *display = XOpenDisplay(nullptr);
  if (!display)
    return {};

  static Window window = 0;
  static Atom selectionAtom = 0;
  static Atom propertyAtom = 0;
  static Atom uriAtom = 0;
  static Atom textAtom = 0;
  if (!window) {
    window = XCreateSimpleWindow(display, DefaultRootWindow(display), -10, -10, 1, 1, 0, 0, 0);
    selectionAtom = XInternAtom(display, "XdndSelection", False);
    propertyAtom = XInternAtom(display, "KYLIN_KVM_DND_FILES", False);
    uriAtom = XInternAtom(display, "text/uri-list", False);
    textAtom = XInternAtom(display, "text/plain", False);
  }

  auto query = [](Atom target) -> QStringList {
    XDeleteProperty(display, window, propertyAtom);
    XConvertSelection(display, selectionAtom, target, propertyAtom, window, CurrentTime);
    XFlush(display);

    const int fd = ConnectionNumber(display);
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 200) {
      if (!XPending(display)) {
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(fd, &fds);
        timeval timeout{0, 20000};
        if (select(fd + 1, &fds, nullptr, nullptr, &timeout) <= 0)
          continue;
      }

      XEvent event;
      XNextEvent(display, &event);
      if (event.type != SelectionNotify)
        continue;

      // property == 0 就是 None（X11 的 None 宏被我们 undef 了）
      if (event.xselection.property == 0)
        return {};

      Atom type = 0;
      int format = 0;
      unsigned long count = 0;
      unsigned long after = 0;
      unsigned char *data = nullptr;
      if (XGetWindowProperty(
              display, window, propertyAtom, 0, 1 << 20, True, AnyPropertyType, &type, &format, &count, &after, &data
          ) != Success) {
        return {};
      }

      QStringList files;
      if (data && format == 8) {
        const auto text = QString::fromUtf8(reinterpret_cast<char *>(data), static_cast<int>(count));
        for (const auto &line : text.split(QLatin1Char('\n'))) {
          const auto trimmed = line.trimmed();
          if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#')))
            continue;
          const QUrl url(trimmed);
          if (url.isLocalFile()) {
            files << url.toLocalFile();
          } else if (trimmed.startsWith(QLatin1Char('/'))) {
            files << trimmed;
          }
        }
      }
      if (data)
        XFree(data);
      return files;
    }
    return {};
  };

  // 有的文件管理器只提供 text/plain，挨个试
  auto files = query(uriAtom);
  if (files.isEmpty())
    files = query(textAtom);
  return files;
#else
  return {};
#endif
}

/// @brief 当前拖拽中的文件：先看剪贴板，再看 XdndSelection
QStringList draggedFiles()
{
  const auto *mime = QGuiApplication::clipboard()->mimeData();
  if (mime && mime->hasUrls()) {
    QStringList files;
    for (const auto &url : mime->urls()) {
      if (url.isLocalFile())
        files << url.toLocalFile();
    }
    if (!files.isEmpty())
      return files;
  }
  return xdndFiles();
}




/**
 * @brief 无边框窗口的边缘缩放条。
 *
 * 去掉系统标题栏后，窗口管理器不再提供边框拖拽，只能在窗口四周铺一层很薄的
 * 透明控件，按下时把缩放请求交回窗口管理器（startSystemResize）。
 */
class ResizeHandle : public QWidget
{
public:
  ResizeHandle(QWidget *parent, Qt::Edges edges) : QWidget(parent), m_edges(edges)
  {
    const bool left = edges & Qt::LeftEdge;
    const bool right = edges & Qt::RightEdge;
    const bool top = edges & Qt::TopEdge;
    const bool bottom = edges & Qt::BottomEdge;

    if ((left && top) || (right && bottom))
      setCursor(Qt::SizeFDiagCursor);
    else if ((right && top) || (left && bottom))
      setCursor(Qt::SizeBDiagCursor);
    else if (left || right)
      setCursor(Qt::SizeHorCursor);
    else
      setCursor(Qt::SizeVerCursor);
  }

protected:
  void mousePressEvent(QMouseEvent *event) override
  {
    if (event->button() == Qt::LeftButton) {
      if (auto *w = window(); w && w->windowHandle()) {
        w->windowHandle()->startSystemResize(m_edges);
        event->accept();
        return;
      }
    }
    QWidget::mousePressEvent(event);
  }

private:
  Qt::Edges m_edges;
};

} // namespace



MainWindow::MainWindow()
    : ui{std::make_unique<Ui::MainWindow>()},
      m_coreProcess(m_serverConfig),
      m_trayIcon{new QSystemTrayIcon(this)},
      m_guiDupeChecker{new QLocalServer(this)},
      m_daemonIpcClient{new ipc::DaemonIpcClient(this)},
      m_logPage{new LogPage(this)},
      m_statusBar{new StatusBar(this)},
      m_actionStartCore{new QAction(this)},
      m_actionStopCore{new QAction(this)},
      m_actionTrayQuit{new QAction(this)},
      m_networkMonitor{new NetworkMonitor(this)}
{
  ui->setupUi(this);

  setWindowIcon(QApplication::windowIcon());

  // 系统装饰不画应用图标，也没法把菜单键放到最小化左边，只能自绘标题栏
  setWindowFlag(Qt::FramelessWindowHint, true);
  m_titleBar = new TitleBar(this);
  m_titleBar->setTitle(windowTitle());
  setMenuWidget(m_titleBar);
  setupResizeHandles();

  connect(m_titleBar, &TitleBar::settingsRequested, this, &MainWindow::openSettings);
  connect(m_titleBar, &TitleBar::aboutRequested, this, &MainWindow::showAbout);
  connect(m_titleBar, &TitleBar::quitRequested, this, &MainWindow::quitApplication);

  // 托盘菜单只保留「启动/停止」和「退出」，不带图标、不带快捷键
  m_actionStartCore->setMenuRole(QAction::NoRole);
  m_actionStopCore->setMenuRole(QAction::NoRole);
  m_actionTrayQuit->setMenuRole(QAction::NoRole);

  // Setup the Instance Checking
  // In case of a previous crash remove first
  QLocalServer::removeServer(m_guiSocketName);
  m_guiDupeChecker->listen(m_guiSocketName);

  setupControls();
  setupUiWiring();
  setupFileTransfer();
  updateText();
  connectSlots();
  setupTrayIcon();
  updateComputerName();

  qDebug().noquote() << "active settings path:" << Settings::settingsPath();

  // Force generation of a certificate on the host
  if (TlsUtility::isEnabled()) {
    if (Settings::value(Settings::Security::KeySize).toInt() < 2048) {
      QMessageBox::information(
          this, kAppDisplayName,
          tr("您当前的 TLS 密钥长度小于允许的最小值，将生成一个新的 2048 位密钥。")
      );
      Settings::setValue(Settings::Security::KeySize, 2048);
    }
    if (!TlsUtility::isCertValid()) {
      generateCertificate();
    } else {
      m_fingerprint = {QCryptographicHash::Sha256, TlsUtility::certFingerprint()};
    }
  }

  applyConfig();
  m_statusBar->setSecurityIcon(TlsUtility::isEnabled());
  restoreWindow();

#ifdef Q_OS_MACOS
  // Route native quits (Cmd+Q / Apple menu Quit / Dock "Quit") to the usual close-to-tray decision instead.
  installQuitHandler([this] { return !maybeHideToTray(); });
#endif
}
MainWindow::~MainWindow()
{
  // Stop network monitoring
  if (m_networkMonitor) {
    m_networkMonitor->stopMonitoring();
  }

  m_guiDupeChecker->close();
  m_coreProcess.cleanup();
}

void MainWindow::restoreWindow()
{
  auto windowGeometry = Settings::value(Settings::Gui::WindowGeometry).toRect();
  const auto totalGeometry = QGuiApplication::primaryScreen()->availableGeometry();
  // 内容比较紧凑，最小尺寸比默认尺寸再收一点，窄屏也能用
  setMinimumSize(820, 520);
  if (!windowGeometry.isValid()) {
    resize(880, 620);
    windowGeometry = geometry();
  } else {
    setGeometry(windowGeometry);
  }

  if (!totalGeometry.contains(windowGeometry)) {
    QRect screenGeometry = QGuiApplication::primaryScreen()->geometry();
    move(screenGeometry.center() - rect().center());
  }
}

void MainWindow::setupControls()
{
  secureSocket(false);

  if (Settings::value(Settings::Core::LastVersion).toString() != kVersion) {
    Settings::setValue(Settings::Core::LastVersion, kVersion);
  }

  // 只区分客户端/服务端两态，首次安装默认选中服务端；
  // 客户端模式却没填过服务端地址的（多为上次自动切换误存），也回到服务端
  const auto coreMode = Settings::value(Settings::Core::CoreMode).value<Settings::CoreMode>();
  const bool hasRemoteHost = !Settings::value(Settings::Client::RemoteHost).toString().isEmpty();
  if (coreMode == Settings::CoreMode::Client && hasRemoteHost) {
    ui->rbModeClient->setChecked(true);
  } else {
    ui->rbModeServer->setChecked(true);
  }

  ui->lineServerHost->setVisible(false);
  ui->lineServerHost->setPlaceholderText(tr("输入服务端 IP 地址"));
  ui->lineServerHost->setClearButtonEnabled(true);

  // 指纹按钮放在顶部，图标放大到与两行文字相称；
  // 图标主题里不一定有 fingerprint，优先用内置资源，保证一定画得出来
  QIcon fingerprintIcon(QStringLiteral(":/icons/kylin-kvm-light/actions/22/fingerprint.svg"));
  if (fingerprintIcon.isNull())
    fingerprintIcon = QIcon::fromTheme(QStringLiteral("fingerprint"));
  ui->btnFingerprint->setIconSize(QSize(30, 30));
  ui->btnFingerprint->setIcon(fingerprintIcon);
  m_statusBar->setBtnFingerprintVisible(false);
}

//////////////////////////////////////////////////////////////////////////////
// Begin slots
//////////////////////////////////////////////////////////////////////////////

// remember: using queued connection allows the render loop to run before
// executing the slot. the default is to instantly call the slot when the
// signal is emitted from the thread that owns the receiver's object.
void MainWindow::connectSlots()
{
  connect(Settings::instance(), &Settings::serverSettingsChanged, this, &MainWindow::serverConfigSaving);
  connect(Settings::instance(), &Settings::settingsChanged, this, &MainWindow::settingsChanged);

  connect(&m_coreProcess, &CoreProcess::error, this, &MainWindow::coreProcessError);
  connect(&m_coreProcess, &CoreProcess::logLine, this, &MainWindow::handleLogLine);
  connect(
      &m_coreProcess, &CoreProcess::processStateChanged, this, &MainWindow::coreProcessStateChanged,
      Qt::QueuedConnection
  );
  connect(&m_coreProcess, &CoreProcess::connectionStateChanged, this, &MainWindow::coreConnectionStateChanged);
  connect(&m_coreProcess, &CoreProcess::secureSocket, this, &MainWindow::secureSocket);
  connect(
      &m_coreProcess, &CoreProcess::daemonIpcClientConnectionFailed, this, &MainWindow::daemonIpcClientConnectionFailed
  );
  connect(&m_coreProcess, &CoreProcess::securityLevelChanged, m_statusBar, &StatusBar::setSecurityLevel);

  connect(m_actionTrayQuit, &QAction::triggered, this, &MainWindow::quitApplication);
  connect(m_actionStartCore, &QAction::triggered, this, &MainWindow::startCore);
  connect(m_actionStopCore, &QAction::triggered, this, &MainWindow::stopCore);

  // Mac os tray will only show a menu
  if (!deskflow::platform::isMac())
    connect(m_trayIcon, &QSystemTrayIcon::activated, this, &MainWindow::trayIconActivated);

  connect(&m_coreProcess, &CoreProcess::connectedClientsChanged, this, &MainWindow::serverClientsChanged);
  connect(&m_coreProcess, &CoreProcess::unrecognisedClient, this, &MainWindow::handleUnrecognisedClient);
  connect(&m_coreProcess, &CoreProcess::connectionRefused, this, &MainWindow::handleConnectionRefused);
  connect(&m_coreProcess, &CoreProcess::retryIn, this, &MainWindow::updateTimeoutDelay);
  connect(&m_coreProcess, &CoreProcess::peerFingerprint, this, &MainWindow::handlePeerFingerprint);
  connect(&m_coreProcess, &CoreProcess::missingKeyboardLayouts, this, &MainWindow::handleMissingKeyboardLayouts);

  connect(ui->btnToggleCore, &QPushButton::clicked, m_actionStartCore, &QAction::trigger, Qt::UniqueConnection);

  connect(ui->lineServerHost, &QLineEdit::returnPressed, ui->btnToggleCore, &QPushButton::click);
  connect(ui->lineServerHost, &QLineEdit::textChanged, this, &MainWindow::remoteHostChanged);


  connect(ui->rbModeServer, &QRadioButton::toggled, this, &MainWindow::coreModeToggled);
  connect(ui->rbModeClient, &QRadioButton::toggled, this, &MainWindow::coreModeToggled);


  connect(m_statusBar, &StatusBar::requestShowMyFingerprints, this, &MainWindow::showMyFingerprint);

  connect(m_guiDupeChecker, &QLocalServer::newConnection, this, &MainWindow::showAndActivate);

  connect(m_networkMonitor, &NetworkMonitor::ipAddressesChanged, this, &MainWindow::updateIpLabel);
}
void MainWindow::setupUiWiring()
{
  // 日志区与运行状态行直接嵌在主页面的日志卡片里
  // 纯白底上靠阴影分层
  for (auto *card : {ui->cardServer, ui->cardClient, ui->logCard}) {
    auto *shadow = new QGraphicsDropShadowEffect(card);
    shadow->setBlurRadius(18);
    shadow->setOffset(0, 2);
    shadow->setColor(QColor(17, 24, 39, 20));
    card->setGraphicsEffect(shadow);
  }

  ui->logLayout->addWidget(m_logPage);
  m_statusBar->setSizeGripEnabled(false);
  ui->statusLayout->addWidget(m_statusBar);

  // 顶部：指纹 / 启停
  // 图标主题里没有 fingerprint 时退化为文字按钮，避免出现空框
  if (ui->btnFingerprint->icon().isNull()) {
    ui->btnFingerprint->setIcon(QIcon());
    ui->btnFingerprint->setText(QStringLiteral("指纹"));
    ui->btnFingerprint->setMinimumWidth(56);
    ui->btnFingerprint->setMaximumWidth(QWIDGETSIZE_MAX);
  }
  connect(ui->btnFingerprint, &QPushButton::clicked, this, &MainWindow::showMyFingerprint);

  ui->btnSendFiles->setEnabled(false);
  connect(ui->btnSendFiles, &QPushButton::clicked, this, &MainWindow::sendFilesToPeer);

  connect(ui->btnConfigureServer, &QPushButton::clicked, this, [this] {
    selectMode(true);
    openScreenLayout();
  });

  // 日志级别在日志区的右键菜单里
  m_logPage->setLogLevel(Settings::logLevelText());
  connect(m_logPage, &LogPage::logLevelChanged, this, [this](const QString &level) {
    Settings::setValue(Settings::Log::Level, level);
    Settings::save();
    // 桌面模式下 core 只在启动时读一次日志级别，改完要重启才真正生效
    if (m_coreProcess.isBusy()) {
      m_coreProcess.restart();
    }
  });

  updateModeCards();
}

void MainWindow::selectMode(bool server)
{
  // 启动中 / 运行中不允许切角色，避免 core 在运行状态被换掉
  if (m_coreProcess.isBusy()) {
    return;
  }
  if (server)
    ui->rbModeServer->setChecked(true);
  else
    ui->rbModeClient->setChecked(true);
  updateModeCards();
}

void MainWindow::updateModeCards()
{
  auto apply = [](QWidget *card, bool selected) {
    if (card->property("selected").toBool() == selected)
      return;
    card->setProperty("selected", selected);
    card->style()->unpolish(card);
    card->style()->polish(card);
  };
  apply(ui->cardServer, ui->rbModeServer->isChecked());
  apply(ui->cardClient, ui->rbModeClient->isChecked());
}

void MainWindow::settingsChanged(const QString &key)
{
  if (key == Settings::Log::Level) {
    m_coreProcess.applyLogLevel();
    return;
  }

  if (key == Settings::Core::ComputerName)
    updateComputerName();

  if ((key == Settings::Security::Certificate) || (key == Settings::Security::KeySize) ||
      (key == Settings::Security::TlsEnabled) || (key == Settings::Security::CheckPeers)) {
    if (TlsUtility::isEnabled()) {
      if (!TlsUtility::isCertValid()) {
        qWarning() << tr("证书无效，正在生成新证书");
        TlsUtility::generateCertificate();
      }
      m_fingerprint = {QCryptographicHash::Sha256, TlsUtility::certFingerprint()};
      updateFingerprintButton();
    }
    updateSecurityIcon(m_statusBar->securityIconVisible());
    return;
  }
}

void MainWindow::serverConfigSaving()
{
  m_serverConfig.commit();
}

void MainWindow::trayIconActivated(QSystemTrayIcon::ActivationReason reason)
{
  // 左键只负责把窗口叫出来；已经打开就置顶，不做开关式隐藏
  if (reason == QSystemTrayIcon::Trigger)
    showAndActivate();
}

void MainWindow::coreProcessError(CoreProcess::Error error)
{
  if (error == CoreProcess::Error::AddressMissing) {
    handleLogLine(tr("[错误] 请输入另一台计算机的主机名或 IP 地址。"));
  } else if (error == CoreProcess::Error::StartFailed) {
    show();
    auto message = tr("无法启动核心程序，请检查是否有权限运行 %1。").arg(kCoreBinName);

    if (Settings::value(Settings::Core::CoreMode) == Settings::CoreMode::Server) {
      const auto mode =
          Settings::value(Settings::Server::ExternalConfigFile).toBool() ? tr("只读") : tr("读写");
      message.append(tr("另外，请检查您是否能够 %1 服务器配置文件：%2")
                         .arg(mode, Settings::serverConfigFile()));
    }
    handleLogLine(QStringLiteral("[错误] ") + message);
  }
}

void MainWindow::startCore()
{
  // No Mode Set
  if (m_coreProcess.mode() == CoreMode::None) {
    qDebug().noquote() << "skipping core start, no mode set";
    return;
  }

  // Invalid client settings
  if (m_coreProcess.mode() == CoreMode::Client && Settings::value(Settings::Client::RemoteHost).toString().isEmpty()) {
    qDebug().noquote() << "skipping core start, undefined remotehost";
    return;
  }

  // Save current IP state when server starts
  if (m_coreProcess.mode() == CoreMode::Server && Settings::value(Settings::Core::Interface).toString().isEmpty()) {
    m_serverStartIPs = NetworkMonitor::validAddresses();
    m_serverStartSuggestedIP = m_serverStartIPs.isEmpty() ? "" : m_serverStartIPs.first();
  }

  m_actionStartCore->setVisible(false);
  m_actionStopCore->setVisible(true);
  m_coreProcess.start();
}

void MainWindow::stopCore()
{
  qDebug() << "stopping core process";
  m_coreProcess.stop();
  m_actionStartCore->setVisible(true);
  m_actionStopCore->setVisible(false);
}

void MainWindow::openSettings()
{
  SettingsDialog dialog(this, m_serverConfig);

  // 设置项是即时生效的：改完直接应用，运行中则重启 core
  connect(&dialog, &SettingsDialog::settingsChanged, this, [this] {
    applyConfig();
    if (m_coreProcess.isBusy()) {
      m_coreProcess.restart();
    }
  });

  dialog.exec();
}

void MainWindow::setupFileTransfer()
{
  m_transferServer = new FileTransferServer(this);
  m_transferClient = new FileTransferClient(this);
  m_dropGhost = new DropGhost(this);

  connect(m_transferServer, &FileTransferServer::logMessage, this, &MainWindow::handleLogLine);
  connect(m_transferServer, &FileTransferServer::peerChanged, this, [this](bool connected) {
    if (connected && !m_transferServer->peerName().isEmpty() && !m_transferServer->peerAddress().isEmpty())
      m_clientIps.insert(m_transferServer->peerName(), m_transferServer->peerAddress());
    if (ui && ui->btnSendFiles)
      ui->btnSendFiles->setEnabled(connected);
  });
  connect(m_transferClient, &FileTransferClient::logMessage, this, &MainWindow::handleLogLine);

  connect(m_transferClient, &FileTransferClient::offerReceived, this, &MainWindow::handleTransferOffer);
  connect(m_transferClient, &FileTransferClient::offerCanceled, m_dropGhost, &DropGhost::hideGhost);
  connect(m_transferClient, &FileTransferClient::filesSaved, this, [this](const QStringList &paths) {
    m_dropGhost->hideGhost();
    handleLogLine(tr("[信息] 已接收 %1 个文件到桌面").arg(paths.size()));
    if (m_trayIcon) {
      m_trayIcon->showMessage(
          tr("文件已接收"), tr("已复制 %1 个文件到桌面").arg(paths.size()), QSystemTrayIcon::Information, 4000
      );
    }
  });

  m_dragTimer = new QTimer(this);
  m_dragTimer->setInterval(40);
  connect(m_dragTimer, &QTimer::timeout, this, &MainWindow::pollDragState);
  m_dragTimer->start();
}

void MainWindow::updateFileTransfer()
{
  if (!m_transferServer || !m_transferClient)
    return;

  const bool running = m_coreProcess.isStarted();
  const auto mode = m_coreProcess.mode();

  if (running && mode == CoreMode::Server) {
    if (!m_transferServer->isListening())
      m_transferServer->start(kTransferPort);
    m_transferClient->stop();
  } else if (running && mode == CoreMode::Client) {
    m_transferServer->stop();
    if (!m_transferClient->isConnected())
      m_transferClient->start(Settings::value(Settings::Client::RemoteHost).toString(), kTransferPort);
  } else {
    m_transferServer->stop();
    m_transferClient->stop();
  }
}

void MainWindow::pollDragState()
{
  if (!m_transferServer || !m_dropGhost)
    return;

  const bool canSend = m_coreProcess.isStarted() && m_coreProcess.mode() == CoreMode::Server;

  const bool pressed = primaryButtonDown();

  // 按下的一刻开始计时：跨屏之后文件管理器往往已经把拖拽取消了，
  // 那会儿再去问 XdndSelection 会拿到空，所以拖拽过程中先把文件列表缓存下来
  if (pressed && !m_wasPressed) {
    m_pressTimer.start();
    m_dragProbes = 0;
    m_cachedDragFiles.clear();
  }
  m_wasPressed = pressed;

  if (pressed && m_cachedDragFiles.isEmpty() && m_dragProbes < 3 &&
      m_pressTimer.elapsed() > 150 + m_dragProbes * 250) {
    ++m_dragProbes;
    const auto files = draggedFiles();
    if (!files.isEmpty())
      m_cachedDragFiles = files;
  }

  if (!canSend) {
    if (m_dragOffered) {
      m_transferServer->cancel();
      m_dragOffered = false;
    }
    m_dragArmed = !pressed;
    return;
  }

  if (!pressed) {
    m_cachedDragFiles.clear();
    m_dragProbes = 0;

    // 松手：如果刚才是"拖到边缘"，这一刻才真正开始传文件
    if (m_dragOffered) {
      m_transferServer->commitDrop();
      m_dragOffered = false;
    }
    m_dragArmed = true;
    return;
  }

  if (!m_dragArmed || m_dragOffered)
    return;

  // 左键按下 + 指针贴在屏幕边缘 → 认为用户在把文件拖向对面
  if (!pointerAtScreenEdge())
    return;

  // 一次拖拽只探测一次：取列表要等 X 往返（最多 200ms），不能每 40ms 都来一遍
  m_dragArmed = false;

  auto files = m_cachedDragFiles;
  if (files.isEmpty())
    files = draggedFiles();
  if (files.isEmpty()) {
    handleLogLine(tr("[提示] 检测到拖拽，但没能取到文件列表（该文件管理器可能没有提供 text/uri-list）"));
    return;
  }
  if (!m_transferServer->hasPeer()) {
    handleLogLine(tr("[警告] 已识别到拖拽，但与对端的文件通道还没建立（检查对端是否在运行、24801 端口是否放行）"));
    return;
  }

  m_transferServer->offer(files);
  m_dragOffered = true;
}

void MainWindow::handleTransferOffer(const QStringList &names, qint64 totalBytes)
{
  m_dropGhost->showFiles(names, totalBytes);
}

void MainWindow::sendFilesToPeer()
{
  if (!m_transferServer || !m_transferServer->hasPeer()) {
    handleLogLine(tr("[警告] 还没有已连接的对端，无法发送文件。"));
    return;
  }

  const auto files = QFileDialog::getOpenFileNames(this, tr("选择要发送的文件"), QDir::homePath());
  if (files.isEmpty())
    return;

  m_transferServer->offer(files);
  m_transferServer->commitDrop();
  handleLogLine(tr("[信息] 正在发送 %1 个文件到对端桌面").arg(files.size()));
}

void MainWindow::showAbout()
{
  AboutDialog dialog(this);
  dialog.exec();
}

void MainWindow::quitApplication()
{
  m_forceQuit = true;
  close();
}

void MainWindow::setupResizeHandles()
{
  const Qt::Edges edges[] = {
      Qt::LeftEdge | Qt::TopEdge,    Qt::TopEdge,    Qt::RightEdge | Qt::TopEdge,
      Qt::LeftEdge,                  Qt::RightEdge,  Qt::LeftEdge | Qt::BottomEdge,
      Qt::BottomEdge,                Qt::RightEdge | Qt::BottomEdge,
  };
  for (auto edge : edges)
    m_resizeHandles << new ResizeHandle(this, edge);
}

void MainWindow::layoutResizeHandles()
{
  if (m_resizeHandles.size() != 8)
    return;

  const bool maximized = isMaximized() || isFullScreen();
  const int t = 5;
  const int w = width();
  const int h = height();

  const QRect rects[8] = {
      QRect(0, 0, t, t),
      QRect(t, 0, w - 2 * t, t),
      QRect(w - t, 0, t, t),
      QRect(0, t, t, h - 2 * t),
      QRect(w - t, t, t, h - 2 * t),
      QRect(0, h - t, t, t),
      QRect(t, h - t, w - 2 * t, t),
      QRect(w - t, h - t, t, t),
  };

  for (int i = 0; i < 8; ++i) {
    auto *handle = m_resizeHandles.at(i);
    handle->setVisible(!maximized);
    if (!maximized) {
      handle->setGeometry(rects[i]);
      handle->raise();
    }
  }
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
  QMainWindow::resizeEvent(event);
  layoutResizeHandles();
}

void MainWindow::showMyFingerprint()
{
  FingerprintDialog fingerprintDialog(this, m_fingerprint);
  fingerprintDialog.exec();
}

void MainWindow::coreModeToggled(bool checked)
{
  // this method is called when rbClient or rbServer toggles
  // with both being in the same group one must be turned on if the other is turned off
  // only react to toggle on to avoid calling everything twice when the user switches modes
  if (!checked)
    return;

  Settings::CoreMode mode = Settings::CoreMode::None;

  if (ui->rbModeServer->isChecked())
    mode = Settings::CoreMode::Server;
  if (ui->rbModeClient->isChecked())
    mode = Settings::CoreMode::Client;

  qDebug() << QStringLiteral("change mode to: %1").arg(QVariant::fromValue(mode).toString());

  if (m_coreProcess.isStarted() && m_coreProcess.mode() != mode)
    m_coreProcess.stop();
  m_coreProcess.setMode(mode);

  Settings::setValue(Settings::Core::CoreMode, mode);
  Settings::save();

  updateModeControls();
}

void MainWindow::updateModeControls()
{
  const auto mode = m_coreProcess.mode();
  const bool isServer = mode == Settings::CoreMode::Server;
  const bool isClient = mode == Settings::CoreMode::Client;

  // 顶部始终显示本机信息；服务端地址输入框常显
  ui->lblIpAddresses->setVisible(true);
  ui->lineServerHost->setVisible(true);
  // 只有「客户端 + 未运行」才能真正编辑；未运行但还没切到客户端时仍可点（点了会切过去）
  const bool editable = isClient && !m_coreProcess.isBusy();
  ui->lineServerHost->setReadOnly(!editable);
  // 运行中连焦点都不给，否则会留下光标/选中态
  ui->lineServerHost->setFocusPolicy(editable ? Qt::StrongFocus : Qt::NoFocus);
  if (!editable) {
    // 只改 focusPolicy 不会主动丢掉已有焦点，切回服务端时要手动清掉
    ui->lineServerHost->clearFocus();
  }

  updateModeCards();
  toggleCanRunCore(canRunCore());

  // 运行中只锁「切换」，卡片本身保持可读（不置灰，避免看着像全禁用）
  const bool locked = m_coreProcess.isBusy();
  const auto lockHint = locked ? tr("先停止或断开才能切换角色") : QString();
  ui->cardServer->setToolTip(lockHint);
  ui->cardClient->setToolTip(lockHint);

  if (ui->lblIpAddresses->isVisible())
    updateNetworkInfo();

  if (isServer) {
    m_networkMonitor->startMonitoring();
  } else {
    m_networkMonitor->stopMonitoring();
  }

  if (isServer || isClient)
    updateModeControlLabels();
  updateFileTransfer();
}

void MainWindow::updateModeControlLabels()
{
  const bool isServer = m_coreProcess.mode() == CoreMode::Server;
  const bool isStarted = m_coreProcess.isStarted();

  QString startText;
  QString stopText;
  QIcon startIcon;
  QIcon stopIcon;

  if (isServer) {
    startText = tr("启动");
    stopText = tr("停止");
    startIcon = QIcon::fromTheme(QStringLiteral("system-run"));
    stopIcon = QIcon::fromTheme(QIcon::ThemeIcon::ProcessStop);
  } else {
    startText = tr("连接");
    stopText = tr("断开");
    startIcon = QIcon::fromTheme(QStringLiteral("network-connect"));
    stopIcon = QIcon::fromTheme(QStringLiteral("network-disconnect"));
  }

  // 托盘菜单只要文字，图标只给主界面按钮
  m_actionStartCore->setText(startText);
  m_actionStopCore->setText(stopText);

  // 主按钮只要文字，不要图标
  ui->btnToggleCore->setIcon(QIcon());
  ui->btnToggleCore->setText(isStarted ? stopText : startText);
}

void MainWindow::updateSecurityIcon(bool visible)
{
  m_statusBar->setSecurityIconVisible(visible);
  if (!visible)
    return;
  m_statusBar->setSecurityIcon(TlsUtility::isEnabled());
}

void MainWindow::updateNetworkInfo()
{
  const auto mode = m_coreProcess.mode();
  if (mode == CoreMode::None) {
    return;
  }

  // 服务端和客户端都显示本机实际地址（客户端也要看到自己是哪个 IP）
  updateIpLabel(NetworkMonitor::validAddresses());
}

void MainWindow::open()
{
  // 启动固定显示主窗口
  showAndActivate();

  // if a critical error was shown just before the main window (i.e. on app
  // load), it will be hidden behind the main window. therefore we need to raise
  // it up in front of the main window.
  // HACK: because the `onShown` event happens just as the window is shown, the
  // message box has a chance of being raised under the main window. to solve
  // this we delay the error dialog raise by a split second. this seems a bit
  // hacky and fragile, so maybe there's a better approach.
  const auto kCriticalDialogDelay = 100;
  QTimer::singleShot(kCriticalDialogDelay, this, &messages::raiseCriticalDialog);

  if (Settings::value(Settings::Gui::AutoStartCore).toBool()) {
    startCore();
  }
}

void MainWindow::setupTrayIcon()
{
  auto trayMenu = new QMenu(this);
  // 只保留两项，且不要图标、不要快捷键
  trayMenu->addAction(m_actionStartCore);
  trayMenu->addAction(m_actionStopCore);
  trayMenu->addAction(m_actionTrayQuit);
  m_trayIcon->setContextMenu(trayMenu);

  m_trayIcon->setToolTip(kAppDisplayName);
  setTrayIcon();
  m_trayIcon->show();
}

void MainWindow::applyConfig()
{
  // 显示名统一用 CMake 里的项目显示名（麒麟跨屏键鼠），标题栏与任务栏一致
  setWindowTitle(kAppDisplayName);

  const auto host = Settings::value(Settings::Client::RemoteHost).toString();
  QSignalBlocker hostnameBlocker(ui->lineServerHost);
  ui->lineServerHost->setText(host);

  updateFingerprintButton();
  setTrayIcon();

  if (const auto ip = Settings::value(Settings::Core::Interface).toString(); !ip.isEmpty()) {
    m_serverStartIPs = {ip};
    m_serverStartSuggestedIP = ip;
  }

  coreModeToggled(true);
}

void MainWindow::saveSettings() const
{
  if (ui->rbModeClient->isChecked()) {
    Settings::setValue(Settings::Core::CoreMode, Settings::CoreMode::Client);
  } else if (ui->rbModeServer->isChecked()) {
    Settings::setValue(Settings::Core::CoreMode, Settings::CoreMode::Server);
  }
  if (!ui->lineServerHost->text().isEmpty()) {
    Settings::setValue(Settings::Client::RemoteHost, ui->lineServerHost->text());
  }
  Settings::save();
}

void MainWindow::setTrayIcon()
{
  // 托盘直接用带圆角白底的应用图标（不再做深浅色适配）
  m_trayIcon->setIcon(QIcon(QStringLiteral(":/icons/kylin-kvm-light/apps/64/kylin-kvm.png")));
}

void MainWindow::handleLogLine(const QString &line)
{
  // core 输出的行自带 "[2026-12-03T10:11:31.452]"，GUI 自己生成的行没有，
  // 这里统一补上同样的前缀，日志看起来才是一列
  static const QRegularExpression timestamped(QStringLiteral("^\\[\\d{4}-\\d{2}-\\d{2}T"));
  if (timestamped.match(line).hasMatch()) {
    m_logPage->appendLine(line);
    return;
  }

  // GUI 自己的提示原来是「[信息] xxx」，改成「信息: xxx」，与 core 的「INFO:」一致
  static const QRegularExpression tag(QStringLiteral("^\\[(信息|警告|提示|错误|调试)\\]\\s*"));
  QString text = line;
  text.replace(tag, QStringLiteral("\\1: "));

  const auto now = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzz"));
  m_logPage->appendLine(QStringLiteral("[%1] %2").arg(now, text));
}

void MainWindow::handleUnrecognisedClient(const QString &clientName)
{
  if (m_ignoredClients.contains(clientName)) {
    qDebug("ignoring %s:", qPrintable(clientName));
    return;
  }

  if (Settings::value(Settings::Server::ExternalConfig).toBool())
    return;

  if (m_serverConfig.isFull() || m_serverConfig.computerExists(clientName))
    return;

  // 接入的客户端直接进屏幕布局，不再弹窗询问
  qDebug().noquote() << "auto adding client to layout:" << clientName;
  m_serverConfig.addClient(clientName);
  m_serverConfig.commit();
  Settings::save();

  // 新屏幕要生效需要重新读取配置
  m_coreProcess.restart();
}

void MainWindow::handleConnectionRefused(deskflow::core::ConnectionRefusal reason)
{
  if (reason != deskflow::core::ConnectionRefusal::AlreadyConnected)
    return;

  if (!isVisible())
    return;

  showAndActivate();

  const auto address = Settings::value(Settings::Client::RemoteHost).toString();
  handleLogLine(
      tr("[错误] 连接 %1 失败：服务器上已有同名客户端。请换一个本机名称，或确认没有重复运行的实例。").arg(address)
  );
}

void MainWindow::handleMissingKeyboardLayouts(const QString &layouts)
{
  if (Settings::value(Settings::Gui::IgnoreMissingKeyboardLayouts).toBool())
    return;

  // 只写进日志，不再弹框打断操作
  handleLogLine(
      tr("[警告] 缺少键盘布局：%1。请在两端安装相同的键盘布局后再连接。").arg(layouts)
  );
}

void MainWindow::handlePeerFingerprint(const QString &fingerprint)
{
  const auto sha256Text = QString(fingerprint).remove(':');
  const Fingerprint sha256 = {QCryptographicHash::Sha256, QByteArray::fromHex(sha256Text.toLatin1())};

  const bool isClient = m_coreProcess.mode() == CoreMode::Client;
  if ((isClient && m_checkedServers.contains(sha256Text)) || (!isClient && m_checkedClients.contains(sha256Text))) {
    qDebug("ignoring fingerprint, already handled");
    return;
  }

  FingerprintDatabase db;
  db.read(trustedFingerprintDatabase());

  if (db.isTrusted(sha256)) {
    qDebug("fingerprint is trusted");
    return;
  }

  if (isClient) {
    m_checkedServers.append(sha256Text);
    m_coreProcess.stop();
  } else {
    m_checkedClients.append(sha256Text);
  }

  auto mode = isClient ? FingerprintDialogMode::Client : FingerprintDialogMode::Server;
  FingerprintDialog fingerprintDialog(this, m_fingerprint, mode, sha256);

  if (fingerprintDialog.exec() == QDialog::Accepted) {
    db.addTrusted(sha256);
    if (!db.write(trustedFingerprintDatabase())) {
      qCritical().noquote() << "unable to write fingerprint to db:" << trustedFingerprintDatabase();
      m_coreProcess.stop();
      return;
    }
    if (isClient) {
      m_checkedServers.removeAll(sha256Text);
      m_coreProcess.start();
    } else {
      m_checkedClients.removeAll(sha256Text);
    }
  }
}

bool MainWindow::maybeHideToTray()
{
  // 关闭窗口固定转入后台
  Settings::setValue(Settings::Gui::WindowGeometry, geometry());
  qDebug() << "hiding to tray";
  hide();
  return true;
}

void MainWindow::closeEvent(QCloseEvent *event)
{
  // 关窗口 = 收进托盘；只有菜单里的「退出」才真正结束进程
  if (!m_forceQuit) {
    maybeHideToTray();
    event->ignore();
    return;
  }

  Settings::setValue(Settings::Gui::WindowGeometry, geometry());
  Settings::setValue(Settings::Gui::AutoStartCore, m_coreProcess.isStarted());
  qDebug() << "quitting application";

  // any connected dock view acitons will be triggered
  // disconnect them before accepting the event

  event->accept();
  QApplication::quit();
}
void MainWindow::updateStatus()
{
  using enum ProcessState;
  const auto connection = m_coreProcess.connectionState();
  const auto process = m_coreProcess.processState();
  const bool isServer = (m_coreProcess.mode() == CoreMode::Server);
  if (process == Stopped || process == Started) {
    updateNetworkInfo();
  }
  m_statusBar->setStatus(connection, process, isServer);
}

void MainWindow::coreProcessStateChanged(ProcessState state)
{
  using enum ProcessState;
  updateStatus();
  if (state == Started) {
    qDebug() << "recording that core has started";
    Settings::setValue(Settings::Gui::AutoStartCore, true);
  }

  if (state == Started || state == Starting || state == RetryPending) {
    disconnect(ui->btnToggleCore, &QPushButton::clicked, m_actionStartCore, &QAction::trigger);
    connect(ui->btnToggleCore, &QPushButton::clicked, m_actionStopCore, &QAction::trigger, Qt::UniqueConnection);

    m_actionStartCore->setVisible(false);
    m_actionStopCore->setVisible(true);
    m_actionStopCore->setEnabled(true);

    if (state == Starting) {
      saveSettings();
    }

  } else {
    disconnect(ui->btnToggleCore, &QPushButton::clicked, m_actionStopCore, &QAction::trigger);
    connect(ui->btnToggleCore, &QPushButton::clicked, m_actionStartCore, &QAction::trigger, Qt::UniqueConnection);

    m_actionStartCore->setVisible(true);
    m_actionStopCore->setVisible(false);
    m_actionStopCore->setEnabled(false);
  }
  updateModeControlLabels();
  updateFileTransfer();
}

void MainWindow::coreConnectionStateChanged(ConnectionState state)
{
  qDebug() << "core connection state changed:" << static_cast<int>(state);

  updateStatus();

  // always assume connection is not secure when connection changes
  // to anything except connected. the only way the padlock shows is
  // when the correct TLS version string is detected.
  if (state != ConnectionState::Connected) {
    secureSocket(false);
  } else {
    if (m_coreProcess.mode() == CoreMode::Client) {
      if (const auto host = ui->lineServerHost->text(); !host.isEmpty()) {
        QStringList recentHosts = Settings::value(Settings::Client::RecentRemoteHosts).toStringList();
        if (recentHosts.isEmpty() || recentHosts.first() != host) {
          recentHosts.removeAll(host);
          recentHosts.prepend(host);
          while (recentHosts.size() > 10) {
            recentHosts.removeLast();
          }
          Settings::setValue(Settings::Client::RecentRemoteHosts, recentHosts);
        }
      }
    }
  }
}

void MainWindow::updateFingerprintButton()
{
  // 指纹入口常驻可点：没有指纹时对话框里会给出提示，不要让它凭空消失
  ui->btnFingerprint->setVisible(true);
}

void MainWindow::hide()
{
#ifdef Q_OS_MACOS
  macOSNativeHide();
#else
  QMainWindow::hide();
#endif
}

void MainWindow::changeEvent(QEvent *e)
{
  QMainWindow::changeEvent(e);
  if (e->type() == QEvent::PaletteChange) {
    updateIconTheme();
    setWindowIcon(QApplication::windowIcon());
    setTrayIcon();
  } else if (e->type() == QEvent::LanguageChange) {
    ui->retranslateUi(this);
    updateModeControlLabels();
    updateNetworkInfo();
    updateStatus();
    serverClientsChanged({});
    updateText();
  }
}

bool MainWindow::eventFilter(QObject *obj, QEvent *event)
{
  // 点服务端地址输入框：运行中不响应（不给焦点、不出现选中）；
  // 未运行且还没切到客户端时，先切过去，再让输入框自然拿到焦点
  if (obj == ui->lineServerHost && event->type() == QEvent::MouseButtonPress) {
    if (m_coreProcess.isBusy())
      return true;
    if (m_coreProcess.mode() != Settings::CoreMode::Client) {
      selectMode(false);
      ui->lineServerHost->setFocus();
    }
    return false;
  }

  // 模式卡片：点整块区域即切换服务端/客户端
  if (event->type() == QEvent::MouseButtonPress) {
    if (obj == ui->cardServer) {
      selectMode(true);
      return false;
    }
    if (obj == ui->cardClient) {
      selectMode(false);
      return false;
    }
  }

  return false;
}

void MainWindow::updateText()
{
  // 托盘菜单：纯文字，不带图标与快捷键
  m_actionStartCore->setText(tr("启动(&S)"));
  m_actionStopCore->setText(tr("停止(&T)"));
  m_actionTrayQuit->setText(QStringLiteral("退出"));

  m_actionStartCore->setShortcut(QKeySequence());
  m_actionStopCore->setShortcut(QKeySequence());
  m_actionTrayQuit->setShortcut(QKeySequence());
}

void MainWindow::openScreenLayout()
{
  // 色块上要显示 IP：本机取当前网卡地址，对端取文件通道里学到的地址
  QHash<QString, QString> knownIps;
  auto localIp = m_currentIpAddress;
  if (localIp.isEmpty())
    localIp = NetworkMonitor::validAddresses().value(0);
  if (!localIp.isEmpty())
    knownIps.insert(m_serverConfig.getServerName(), localIp);

  knownIps.insert(m_clientIps);
  if (m_transferServer && !m_transferServer->peerAddress().isEmpty() && !m_transferServer->peerName().isEmpty())
    knownIps.insert(m_transferServer->peerName(), m_transferServer->peerAddress());

  ScreenLayoutDialog dialog(this, m_serverConfig, knownIps);
  // 拖动即写回配置：窗口开着的时候就重启 core 让新布局生效
  connect(&dialog, &ScreenLayoutDialog::layoutChanged, this, [this] {
    if (m_coreProcess.isStarted()) {
      m_coreProcess.restart();
    }
  });
  dialog.exec();
  updateModeControls();
}

void MainWindow::secureSocket(bool secureSocket)
{
  m_secureSocket = secureSocket;
  updateSecurityIcon(m_statusBar->securityIconVisible());
}

void MainWindow::updateComputerName()
{
  const auto computerName = Settings::value(Settings::Core::ComputerName).toString();
  ui->lblComputerName->setText(computerName);
  m_serverConfig.updateServerName();
}

void MainWindow::showAndActivate()
{
  const auto wasVisible = isVisible();
#ifdef Q_OS_MACOS
  forceAppActive();
#endif
  showNormal();
  raise();
  activateWindow();
  if (!wasVisible)
    restoreWindow();
}

QString MainWindow::trustedFingerprintDatabase() const
{
  const bool isClient = m_coreProcess.mode() == CoreMode::Client;
  return isClient ? Settings::tlsTrustedServersDb() : Settings::tlsTrustedClientsDb();
}

bool MainWindow::generateCertificate()
{
  const auto certificate = Settings::value(Settings::Security::Certificate).toString();
  if (!QFile::exists(certificate) && !TlsUtility::generateCertificate()) {
    return false;
  }

  m_fingerprint = {QCryptographicHash::Sha256, TlsUtility::certFingerprint()};
  updateFingerprintButton();
  return true;
}

void MainWindow::serverClientsChanged(const QStringList &clients)
{
  if (m_coreProcess.mode() != CoreMode::Server || !m_coreProcess.isStarted())
    return;
  m_statusBar->setServerClients(clients);
}

void MainWindow::daemonIpcClientConnectionFailed()
{
  if (deskflow::gui::messages::showDaemonOffline(this)) {
    m_coreProcess.retryDaemon();
  }
}

void MainWindow::toggleCanRunCore(bool enableButtons)
{
  const bool isStarted = m_coreProcess.isStarted();
  ui->btnToggleCore->setEnabled(enableButtons);
  m_actionStartCore->setEnabled(enableButtons);
  m_actionStopCore->setEnabled(enableButtons && isStarted);
}

void MainWindow::remoteHostChanged(const QString &newRemoteHost)
{
  m_coreProcess.setAddress(newRemoteHost);
  toggleCanRunCore(!newRemoteHost.isEmpty() && ui->rbModeClient->isChecked());
  if (newRemoteHost.isEmpty()) {
    Settings::setValue(Settings::Client::RemoteHost);
  } else {
    Settings::setValue(Settings::Client::RemoteHost, newRemoteHost);
  }
}

void MainWindow::updateIpLabel(const QStringList &addresses)
{
  const auto mode = m_coreProcess.mode();
  if (mode == CoreMode::None) {
    return;
  }

  static const auto colorText = QStringLiteral(R"(<span style="color:%1;">%2</span>)");
  const bool serverStarted = m_coreProcess.isStarted();
  const bool fixedIP = !Settings::value(Settings::Core::Interface).toString().isEmpty();

  if (!fixedIP && addresses.isEmpty() && !serverStarted || (serverStarted && m_serverStartSuggestedIP.isEmpty())) {
    ui->lblIpAddresses->setText(QStringLiteral("未检测到 IP"));
    ui->lblIpAddresses->setToolTip(tr("无法检测到 IP 地址，请检查网络连接。"));
    return;
  }

  QString labelText;
  QString toolTipText = tr("<p>如果通过主机名连接失败，请尝试 %1</p>");

  const bool filterIpList = (serverStarted || fixedIP);
  const QRegularExpression ipListFilter(filterIpList ? QStringLiteral("(%1)").arg(m_serverStartIPs.join("|")) : "");
  const QStringList ipList = addresses.filter(ipListFilter);

  bool IPValid = true;
  if (filterIpList && (m_serverStartSuggestedIP != m_currentIpAddress) || !ipList.contains(m_serverStartSuggestedIP)) {
    IPValid = !ipList.isEmpty();
  }

  if (IPValid) {
    m_currentIpAddress = ipList.first();
    labelText.append(m_currentIpAddress);
  } else {
    labelText.append(colorText.arg(palette().linkVisited().color().name(), m_serverStartSuggestedIP));
    toolTipText.append(tr("已绑定的 IP 已失效，可能需要重启服务器。"));
  }

  if (ipList.count() < 2 || fixedIP) {
    toolTipText = toolTipText.arg(tr("建议的 IP 地址。"));
  } else {
    toolTipText = toolTipText.arg(tr("以下 IP 地址之一：<br/>%1").arg(ipList.join("<br/>")));
  }

  ui->lblIpAddresses->setText(labelText);
  ui->lblIpAddresses->setToolTip(mode == CoreMode::Server ? toolTipText : QString());
}

void MainWindow::updateTimeoutDelay(int newDelay)
{
  m_statusBar->setConnectionInterval(newDelay);
}

bool MainWindow::canRunCore() const
{
  const auto mode = m_coreProcess.mode();
  const bool isServer = mode == Settings::CoreMode::Server;
  const bool isClient = mode == Settings::CoreMode::Client;
  return ((isServer || isClient) && (isClient && !ui->lineServerHost->text().isEmpty()) || isServer);
}
