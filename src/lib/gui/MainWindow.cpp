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
#include "transfer/FileTransferController.h"
#include "widgets/KylinMenu.h"
#include "widgets/TitleBar.h"
#include "widgets/StatusBar.h"

#include <QAbstractItemView>
#include <QButtonGroup>
#include <QCheckBox>
#include <QClipboard>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QDir>
#include <QCloseEvent>
#include <QComboBox>
#include <QLineEdit>
#include <QKeyEvent>

#include <utility>
#include <QLocalServer>
#include <QLocalSocket>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMimeData>
#include <QUrl>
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
#include <QTimer>
#include <QWindow>

#include <memory>

#if defined(Q_OS_MACOS)
#include <ApplicationServices/ApplicationServices.h>

#endif

#if defined(Q_OS_LINUX) || defined(Q_OS_FREEBSD)
#endif

#include "transfer/FileTransferUtils.h"

using namespace deskflow::gui;
using namespace deskflow::gui::transfer;

namespace {

/// 文件传输通道：GUI 自己的端口，和 core 的 24800 互不影响
constexpr quint16 kTransferPort = 24801;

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
      m_guiLegacyServer{new QLocalServer(this)},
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
  applyRoundedWindow(this);

  connect(m_titleBar, &TitleBar::settingsRequested, this, &MainWindow::openSettings);
  connect(m_titleBar, &TitleBar::aboutRequested, this, &MainWindow::showAbout);
  connect(m_titleBar, &TitleBar::quitRequested, this, &MainWindow::quitApplication);

  // 托盘菜单只保留「启动/停止」和「退出」，不带图标、不带快捷键
  m_actionStartCore->setMenuRole(QAction::NoRole);
  m_actionStopCore->setMenuRole(QAction::NoRole);
  m_actionTrayQuit->setMenuRole(QAction::NoRole);

  // TLS 加密与"需要客户端证书"不再提供开关，始终开启。
  // 旧配置里可能残留 false，这里纠正一次并把界面上的联动一起收口。
  if (!Settings::value(Settings::Security::TlsEnabled).toBool() ||
      !Settings::value(Settings::Security::CheckPeers).toBool()) {
    Settings::setValue(Settings::Security::TlsEnabled, true);
    Settings::setValue(Settings::Security::CheckPeers, true);
    Settings::save();
    handleLogLine(tr("[Info] TLS 与客户端证书校验已强制开启（不再提供开关）"));
  }

  // Setup the Instance Checking
  // In case of a previous crash remove first
  QLocalServer::removeServer(m_guiSocketName);
  m_guiDupeChecker->listen(m_guiSocketName);

  // 兼容旧插件：同时监听历史 socket 名（升级后 peony 不重启也能用）
  QLocalServer::removeServer(m_guiLegacySocketName);
  if (!m_guiLegacyServer->listen(m_guiLegacySocketName)) {
    handleLogLine(tr("[Warning] Cannot listen on legacy IPC socket: %1").arg(m_guiLegacySocketName));
  }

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
    // 文件通道的接入令牌由本机证书指纹派生（两端能各自算出同一个值）
    if (m_transfer)
      m_transfer->setLocalFingerprint(QString::fromLatin1(TlsUtility::certFingerprint().toHex()));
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

  // core 起不来（端口被占等）：必须让用户看见，否则界面看着正常、功能全废
  connect(&m_coreProcess, &CoreProcess::startFailed, this, [this](const QString &reason) {
    handleLogLine(tr("[Error] %1").arg(reason));
    m_actionStartCore->setVisible(true);
    m_actionStopCore->setVisible(false);
    if (m_trayIcon) {
      m_trayIcon->showMessage(tr("跨屏键鼠服务未启动"), reason, QSystemTrayIcon::Warning, 8000);
    }
  });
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

  connect(m_guiDupeChecker, &QLocalServer::newConnection, this, &MainWindow::onGuiSocketConnection);
  connect(m_guiLegacyServer, &QLocalServer::newConnection, this, &MainWindow::onGuiSocketConnection);

  connect(m_networkMonitor, &NetworkMonitor::ipAddressesChanged, this, &MainWindow::updateIpLabel);
}
void MainWindow::setupUiWiring()
{
  // 点整块卡片就切换服务端/客户端（不只是点单选钮）
  ui->cardServer->installEventFilter(this);
  ui->cardClient->installEventFilter(this);
  // 点服务端地址输入框也要能切到客户端（只读 + NoFocus 时不会自己响应）
  ui->lineServerHost->installEventFilter(this);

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
  // 两个单选钮在不同的卡片里，不属于同一个 autoExclusive 组，
  // 只 setChecked(true) 不会把另一个取消掉，两张卡片会同时显示成"选中"。
  if (server) {
    const QSignalBlocker blocker(ui->rbModeClient);
    ui->rbModeClient->setChecked(false);
    ui->rbModeServer->setChecked(true);
  } else {
    const QSignalBlocker blocker(ui->rbModeServer);
    ui->rbModeServer->setChecked(false);
    ui->rbModeClient->setChecked(true);
  }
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
    handleLogLine(tr("[Error] Enter the hostname or IP address of the other computer."));
  } else if (error == CoreProcess::Error::StartFailed) {
    show();
    auto message = tr("无法启动核心程序，请检查是否有权限运行 %1。").arg(kCoreBinName);

    if (Settings::value(Settings::Core::CoreMode) == Settings::CoreMode::Server) {
      const auto mode =
          Settings::value(Settings::Server::ExternalConfigFile).toBool() ? tr("只读") : tr("读写");
      message.append(tr("另外，请检查您是否能够 %1 服务器配置文件：%2")
                         .arg(mode, Settings::serverConfigFile()));
    }
    handleLogLine(QStringLiteral("[Error] ") + message);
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
  // 清掉过期的"复制粘贴"暂存目录（保留 24 小时，用户可能过很久才粘贴）
  cleanupClipboardDirs();

  m_transfer = new FileTransferController(this);

  connect(m_transfer, &FileTransferController::logMessage, this, &MainWindow::handleLogLine);
  connect(m_transfer, &FileTransferController::peerAddressKnown, this, [this](const QString &name, const QString &address) {
    m_clientIps.insert(name, address);
    // 文件通道握手成功 = 这台机器确实在线。主程序如果是在客户端连上之后才启动，
    // core 不会补发"客户端已连接"事件，菜单就会显示"没有已连接的电脑"。
    if (!name.isEmpty() && !m_connectedClients.contains(name)) {
      m_connectedClients << name;
      if (m_transfer)
        m_transfer->setConnectedClients(m_connectedClients);
      m_statusBar->setServerClients(m_connectedClients);
    }
  });
  // 源端：用户"复制"文件时，自动通过文件通道推给对端（对端会写进剪贴板）
  m_clipboardWatcher = new ClipboardWatcher(this);
  connect(m_clipboardWatcher, &ClipboardWatcher::filesCopied, this, [this](const QStringList &paths) {
    if (!m_transfer || !m_transfer->canSendToPeer()) {
      qInfo("clipboard: %d item(s) copied, but no peer is available right now", int(paths.size()));
      return;
    }
    // 同一批文件短时间内被复制多次（有些管理器会连发）时只发一次
    static QStringList lastSent;
    static qint64 lastSentAt = 0;
    const auto now = QDateTime::currentMSecsSinceEpoch();
    if (paths == lastSent && now - lastSentAt < 3000)
      return;
    lastSent = paths;
    lastSentAt = now;

    if (m_transfer->sendToPeer(paths, true)) {
      const auto line = tr("[Info] Copied %1 item(s), sending to peer for paste").arg(paths.size());
      handleLogLine(line);
      qInfo("%s", qPrintable(line));
    }
  });

  connect(m_transfer, &FileTransferController::transferProgress, this, [this](qint64 sent, qint64 total) {
    if (m_trayIcon && total > 0) {
      m_trayIcon->setToolTip(
          tr("正在发送 %1 / %2 MB").arg(sent / 1024.0 / 1024.0, 0, 'f', 1).arg(total / 1024.0 / 1024.0, 0, 'f', 1)
      );
    }
  });
  connect(m_transfer, &FileTransferController::transferFinished, this, [this](bool ok, int fileCount, qint64 bytes, int elapsedMs) {
    if (m_trayIcon)
      m_trayIcon->setToolTip(kAppDisplayName);

    const auto mb = bytes / 1024.0 / 1024.0;
    if (ok) {
      handleLogLine(
          tr("[Info] Sent %1 file(s), %2 MB in %3 s").arg(fileCount).arg(mb, 0, 'f', 1).arg(elapsedMs / 1000.0, 0, 'f', 1)
      );
      // 文件收发不弹托盘提示：图标和提示文字保持默认即可
    } else {
      handleLogLine(
          tr("[Warning] Sending was interrupted after %1 MB").arg(mb, 0, 'f', 1)
      );

    }
  });
  // 对端"复制"的文件已落地到暂存目录：写进本机剪贴板，用户直接 Ctrl+V 即可粘贴
  connect(m_transfer, &FileTransferController::clipboardFilesReceived, this, [this](const QStringList &paths) {
    if (m_clipboardWatcher)
      m_clipboardWatcher->suppress(2500);

    auto *mime = new QMimeData;
    QList<QUrl> urls;
    urls.reserve(paths.size());
    for (const auto &path : paths)
      urls << QUrl::fromLocalFile(path);
    mime->setUrls(urls);
    // 有些文件管理器只认 text/uri-list 文本形式，顺手也带上
    QStringList lines;
    for (const auto &url : urls)
      lines << url.toString();
    mime->setText(lines.join(QLatin1Char('\n')));
    QGuiApplication::clipboard()->setMimeData(mime);

    handleLogLine(tr("[Info] %1 file(s) ready to paste").arg(paths.size()));
    qInfo("clipboard ready: %d item(s), top=%s", int(paths.size()), qPrintable(paths.value(0)));

  });

  connect(m_transfer, &FileTransferController::filesReceived, this, [this](const QStringList &paths) {
    handleLogLine(tr("[Info] Received %1 file(s) to Desktop").arg(paths.size()));

  });
}

void MainWindow::updateFileTransfer()
{
  if (!m_transfer)
    return;

  m_transfer->setServerMode(m_coreProcess.mode() == CoreMode::Server);
  m_transfer->setRunning(m_coreProcess.isStarted());
  m_transfer->setRemoteHost(Settings::value(Settings::Client::RemoteHost).toString());
  const auto transferPort = Settings::value(Settings::Core::TransferPort).toInt();
  m_transfer->setTransferPort(static_cast<quint16>(transferPort > 0 ? transferPort : 24801));
  m_transfer->sync();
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

void MainWindow::open(bool startMinimized)
{
  if (startMinimized) {
    // 开机自启：只留托盘，不弹窗打扰。
    // 注意：这里不能提前 return —— 下面启动 core 的逻辑必须照常执行，
    // 否则静默启动后服务根本没起来（曾因此导致对端连不上）。
    if (m_trayIcon)
      m_trayIcon->show();
  } else {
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
  }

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
    qInfo("%s", qPrintable(line));   // 也要进文件日志
    return;
  }

  // GUI 自己的提示写成「[Info] xxx」，统一成 core 那样的「INFO: xxx」
  static const QRegularExpression tag(
      QStringLiteral("^\\[(Info|Warning|Error|Hint|Debug|信息|警告|错误|提示|调试)\\]\\s*")
  );
  QString text = line;
  if (const auto match = tag.match(text); match.hasMatch()) {
    const auto word = match.captured(1);
    QString level = word.toUpper();
    if (word == QStringLiteral("信息"))
      level = QStringLiteral("INFO");
    else if (word == QStringLiteral("警告"))
      level = QStringLiteral("WARNING");
    else if (word == QStringLiteral("错误"))
      level = QStringLiteral("ERROR");
    else if (word == QStringLiteral("提示"))
      level = QStringLiteral("HINT");
    else if (word == QStringLiteral("调试"))
      level = QStringLiteral("DEBUG");
    text = level + QStringLiteral(": ") + text.mid(match.capturedLength());
  }

  const auto now = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzz"));
  m_logPage->appendLine(QStringLiteral("[%1] %2").arg(now, text));
  // 同时进文件日志：界面卡片看过就没了，排查时要能翻历史
  qInfo("%s", qPrintable(text));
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
      tr("[Error] Failed to connect to %1: a client with the same name is already connected. Rename this computer or check for a duplicate instance.").arg(address)
  );
}

void MainWindow::handleMissingKeyboardLayouts(const QString &layouts)
{
  if (Settings::value(Settings::Gui::IgnoreMissingKeyboardLayouts).toBool())
    return;

  // 只写进日志，不再弹框打断操作
  handleLogLine(
      tr("[Warning] Missing keyboard layouts: %1. Install the same layouts on both computers.").arg(layouts)
  );
}

void MainWindow::handlePeerFingerprint(const QString &fingerprint)
{
  // 客户端：这份指纹就是主控端证书的指纹，用来算文件通道令牌
  if (m_transfer && m_coreProcess.mode() == CoreMode::Client)
    m_transfer->setPeerFingerprint(fingerprint);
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

void MainWindow::keyPressEvent(QKeyEvent *event)
{
  // Esc 关闭主窗口（和点标题栏关闭一致：收进托盘，不结束进程）
  if (event->key() == Qt::Key_Escape && !(event->modifiers() & ~Qt::KeypadModifier)) {
    close();
    event->accept();
    return;
  }
  QMainWindow::keyPressEvent(event);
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
    if (obj == ui->cardServer || obj == ui->cardClient) {
      const bool wantServer = (obj == ui->cardServer);
      if (m_coreProcess.isBusy()) {
        // 运行中不允许切角色，至少要给个明确提示（原来只挂了个 tooltip，点了没反应）
        handleLogLine(tr("[Warning] Stop or disconnect before switching roles"));
        return false;
      }
      selectMode(wantServer);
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

  // 注意：客户端报上来的名字是它的主机名（比如 "kylin-pc"），
  // 而布局里这一屏可能叫 "fn"，两边对不上——所以按名字查经常查不到，
  // 色块就显示"未连接"。这里按"名字 → 别名 → 单客户端直接对应"三级匹配。
  knownIps.insert(m_clientIps);

  const auto peers = m_transfer ? m_transfer->peerAddresses() : QHash<QString, QString>();
  const auto &computers = std::as_const(m_serverConfig).computers();

  for (const auto &computer : computers) {
    if (computer.isServer())
      continue;
    if (peers.contains(computer.name())) {
      knownIps.insert(computer.name(), peers.value(computer.name()));
      continue;
    }
    for (const auto &alias : computer.aliases()) {
      if (peers.contains(alias)) {
        knownIps.insert(computer.name(), peers.value(alias));
        break;
      }
    }
  }

  // 兜底：只连了一台客户端、布局里也只剩一屏没有地址时，直接对应上
  QStringList emptyScreens;
  for (const auto &computer : computers) {
    if (!computer.isServer() && !knownIps.contains(computer.name()))
      emptyScreens << computer.name();
  }
  if (emptyScreens.size() == 1 && peers.size() == 1) {
    knownIps.insert(emptyScreens.first(), peers.cbegin().value());
    qInfo("screen layout: %s <- %s（按名字没匹配上，单客户端直接对应）",
          qPrintable(emptyScreens.first()), qPrintable(peers.cbegin().value()));
  }

  // 排查用：把参与匹配的三份数据都记下来，缺哪一份一眼就能看出来
  {
    QStringList names;
    for (const auto &computer : computers)
      names << QStringLiteral("%1%2").arg(computer.name(), computer.isServer() ? QStringLiteral("(server)") : QString());
    QStringList ipPairs;
    for (auto it = knownIps.cbegin(); it != knownIps.cend(); ++it)
      ipPairs << it.key() + QStringLiteral("=") + it.value();
    QStringList peerPairs;
    for (auto it = peers.cbegin(); it != peers.cend(); ++it)
      peerPairs << it.key() + QStringLiteral("=") + it.value();
    qInfo(
        "screen layout: screens=[%s] knownIps=[%s] peers=[%s]", qPrintable(names.join(QLatin1Char(','))),
        qPrintable(ipPairs.join(QLatin1Char(','))), qPrintable(peerPairs.join(QLatin1Char(',')))
    );
  }

  ScreenLayoutDialog dialog(this, m_serverConfig, knownIps);
  // 拖动即写回配置：窗口开着的时候就重启 core 让新布局生效
  // 节流已经在 ScreenLayoutDialog 里做了（300ms 静默才落盘一次），
  // 这里收到的 layoutChanged 已经是"最终结果"，直接重启即可。
  connect(&dialog, &ScreenLayoutDialog::layoutChanged, this, [this] {
    if (m_coreProcess.isStarted())
      m_coreProcess.restart();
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
  m_connectedClients = clients;
  if (m_transfer)
    m_transfer->setConnectedClients(clients);
  m_statusBar->setServerClients(clients);
}

void MainWindow::onGuiSocketConnection()
{
  // 两个监听端口（新名 + 兼容旧名）共用这个处理函数，
  // 所以必须问 sender() 是谁，不能固定用 m_guiDupeChecker——
  // 否则走旧 socket 的插件连接会一直没人应答（表现是右键菜单卡住/为空）。
  auto *server = qobject_cast<QLocalServer *>(sender());
  if (!server)
    server = m_guiDupeChecker;

  while (auto *socket = server->nextPendingConnection()) {
    connect(socket, &QLocalSocket::readyRead, this, [this, socket] {
      const auto text = QString::fromUtf8(socket->readAll()).trimmed();
      if (text.isEmpty())
        return;
      if (text.startsWith(QStringLiteral("KVMKVM "))) {
        socket->setProperty("kylinHandled", true);
        handlePluginRequest(text, socket);
      } else {
        socket->setProperty("kylinHandled", true);
        showAndActivate();
      }
    });
    // 第二个实例只是连一下就走，没有数据，这时候才把窗口叫到前面
    connect(socket, &QLocalSocket::disconnected, this, [this, socket] {
      if (!socket->property("kylinHandled").toBool())
        showAndActivate();
      socket->deleteLater();
    });
  }
}

void MainWindow::handlePluginRequest(const QString &request, QLocalSocket *socket)
{
  if (m_transfer)
    m_transfer->handleLocalRequest(request, socket);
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
