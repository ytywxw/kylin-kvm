/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2024 Chris Rizzitello <sithord48@gmail.com>
 * SPDX-FileCopyrightText: (C) 2012 - 2024 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2008 Volker Lanz <vl@fidra.de>
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "common/Constants.h"
#include "common/ExitCodes.h"
#include "common/I18N.h"
#include "common/PlatformInfo.h"
#include "common/UrlConstants.h"
#include "common/VersionInfo.h"
#include "gui/Diagnostic.h"
#include "gui/MainWindow.h"
#include "gui/Messages.h"
#include "gui/Theme.h"
#include "gui/StyleUtils.h"

#include <QApplication>

#include <cstdio>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QDir>
#include <QCommandLineParser>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLoggingCategory>
#include <QMessageBox>
#include <QSharedMemory>

#if defined(Q_OS_MACOS)
#include <Carbon/Carbon.h>
#include <cstdlib>
#endif

#if !defined(Q_OS_MACOS) && !defined(Q_OS_WIN)
#include "platform/XDGPortalRegistry.h"
#endif

using namespace deskflow::gui;

#if defined(Q_OS_MACOS)
bool checkMacAssistiveDevices();
#endif

const static auto kHeader = QStringLiteral("%1: %2\n").arg(kAppName, kPackageVersion);


// 更名后配置目录从 ~/.config/Deskflow 变为 ~/.config/kylin-kvm，
// 首次启动时做一次迁移，避免用户丢失服务端布局与设置。

namespace {

constexpr auto kGuiSocketName = "kylin-kvm-gui";
constexpr auto kGuiLegacySocketName = "deskflow-gui";


/// @brief 把日志同时写到文件：桌面启动的程序 stdout 进不了 journal，
///        出问题时完全看不到线索。这里固定落到 ~/.cache/kylin-kvm/logs/。
void installFileLogger()
{
  static const auto kMaxBytes = 2 * 1024 * 1024;
  const auto dir = QDir(QDir::homePath()).filePath(QStringLiteral(".cache/kylin-kvm/logs"));
  QDir().mkpath(dir);
  const auto path = QDir(dir).filePath(QStringLiteral("kylin-kvm.log"));

  if (QFileInfo(path).size() > kMaxBytes)
    QFile::remove(path + QStringLiteral(".1")), QFile::rename(path, path + QStringLiteral(".1"));

  static QFile *file = nullptr;
  if (!file) {
    file = new QFile(path);
    if (!file->open(QIODevice::WriteOnly | QIODevice::Append))
      return;
  }

  // 关键：这里必须链式安装。应用后面还会装自己的 handler（负责界面的日志卡片），
  // 直接覆盖会导致"文件日志只记到启动那一行"。
  static QtMessageHandler s_previous = nullptr;
  s_previous = qInstallMessageHandler([](QtMsgType type, const QMessageLogContext &ctx, const QString &msg) {
    const auto level = type == QtDebugMsg ? "DEBUG" : type == QtInfoMsg ? "INFO"
                       : type == QtWarningMsg ? "WARN" : type == QtCriticalMsg ? "ERROR" : "FATAL";
    const auto line =
        QStringLiteral("[%1] %2: %3\n")
            .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzz")), level, msg);
    std::fputs(line.toUtf8().constData(), stderr);
    if (file && file->isOpen()) {
      file->write(line.toUtf8());
      file->flush();
    }
    if (s_previous)
      s_previous(type, ctx, msg);
  });
}

} // namespace


namespace {

/// @brief 已存在的实例是否真的活着：连上 IPC socket 问一句 HELLO。
///        只看共享内存会把"僵尸段"当成运行中，用户那边表现就是
///        "点了图标没反应 / 启动后无声退出"。
bool existingInstanceHealthy()
{
  for (const auto *name : {kGuiSocketName, kGuiLegacySocketName}) {
    QLocalSocket socket;
    socket.connectToServer(QString::fromLatin1(name));
    if (!socket.waitForConnected(500))
      continue;
    socket.write("KVMKVM HELLO\n");
    socket.flush();
    if (socket.waitForReadyRead(600)) {
      const auto reply = QString::fromUtf8(socket.readAll());
      socket.disconnectFromServer();
      if (reply.startsWith(QLatin1String("OK")))
        return true;
    }
    socket.disconnectFromServer();
  }
  return false;
}

/// @brief 通知已有实例把窗口拉到前面（用户点第二次图标时的正常行为）
void raiseExistingWindow(const QString &shmId)
{
  QLocalSocket socket;
  socket.connectToServer(shmId, QLocalSocket::ReadOnly);
  if (socket.waitForConnected())
    socket.waitForBytesWritten();
  socket.disconnectFromServer();
}

} // namespace

int main(int argc, char *argv[])
{
  // Do not show ICC messages
#if defined(Q_OS_UNIX) && defined(QT_DEBUG)
  // Fixes Fedora bug where qDebug() messages aren't printed.
  QLoggingCategory::setFilterRules(QStringLiteral("*.debug=true\nqt.*=false"));
#else
  QLoggingCategory::setFilterRules(QStringLiteral("qt.gui.icc=false"));
#endif

#if !defined(Q_OS_MACOS) && !defined(Q_OS_WIN)
  if (QT_VERSION < QT_VERSION_CHECK(6, 10, 0))
    deskflow::platform::setAppId();
#endif

  // --version / -v 必须在建 QApplication 之前处理：
  // 没有图形会话（SSH、无 DISPLAY）时 Qt 会在 init_platform 里直接 qFatal 崩掉。
  for (int i = 1; i < argc; ++i) {
    const auto arg = QLatin1String(argv[i]);
    if (arg == QLatin1String("--version") || arg == QLatin1String("-v")) {
      std::printf("%s %s\n", kAppName, kPackageVersion);
      return 0;
    }
  }


  QCoreApplication::setApplicationName(kAppName);
  QCoreApplication::setOrganizationName(kAppName);
  QCoreApplication::setApplicationVersion(kPackageVersion);
  QCoreApplication::setOrganizationDomain(kOrgDomain); // used in prefix, can't be a url
  QGuiApplication::setDesktopFileName(kRevFqdnName);

  QApplication app(argc, argv);

  // 应用图标只从内置资源取：系统图标主题里没有本应用时，
  // fromTheme 会返回空图标，标题栏/任务栏就只剩一个空白方块。
  {
    QIcon appIcon(QStringLiteral(":/icons/kylin-kvm-light/apps/64/kylin-kvm.png"));
    if (appIcon.isNull())
      appIcon = QIcon::fromTheme(kRevFqdnName);
    app.setWindowIcon(appIcon);
  }

  // Ensure the I18N object is made before strings
  QTextStream(stdout) << "initial language: " << I18N::currentLanguage() << '\n';

  // Add Command Line Options
  auto helpOption = QCommandLineOption({"h", "help"}, "Display Help on the command line");
  auto versionOption = QCommandLineOption({"v", "version"}, "Display version information");
  auto resetOption = QCommandLineOption("reset", "Reset all settings");
  auto trayOption = QCommandLineOption("tray", "Start minimized to the system tray");

  QCommandLineParser parser;
  parser.setSingleDashWordOptionMode(QCommandLineParser::ParseAsLongOptions);
  parser.addOption(helpOption);
  parser.addOption(versionOption);
  parser.addOption(resetOption);
  parser.addOption(trayOption);
  parser.parse(QCoreApplication::arguments());

  if (!parser.errorText().isEmpty()) {
    qCritical().noquote() << parser.errorText() << "\nUse --help for more information.";
    return s_exitArgs;
  }

  if (parser.isSet(helpOption)) {
    QTextStream(stdout) << kHeader << QStringLiteral("  %1\n\n").arg(kAppDescription)
                        << parser.helpText().replace(QApplication::applicationFilePath(), kAppId);
    return s_exitSuccess;
  }

  if (parser.isSet(versionOption)) {
    QTextStream(stdout) << kHeader << kCopyright << Qt::endl;
    return s_exitSuccess;
  }

  const auto shmId = QStringLiteral("%1-gui").arg(kAppId);
  // Create a shared memory segment with a unique key
  // This is to prevent a new instance from running if one is already running
  QSharedMemory sharedMemory(shmId);

  // Attempt to attach first and detach in order to clean up stale shm chunks
  // This can happen if the previous instance was killed or crashed
  if (sharedMemory.attach())
    sharedMemory.detach();

  // 能创建 1 字节共享内存说明没有别的实例
  if (!sharedMemory.create(1)) {
    // 占着段的实例可能已经死了（被 kill -9、崩溃、或残留）：先确认它应答
    if (existingInstanceHealthy()) {
      raiseExistingWindow(shmId);
      return s_exitDuplicate;
    }

    // 僵尸：清掉共享内存段和残留 socket，自己接管
    qInfo("found stale instance (no IPC response), taking over");
    if (sharedMemory.attach())
      sharedMemory.detach();
    QLocalServer::removeServer(kGuiSocketName);
    QLocalServer::removeServer(kGuiLegacySocketName);

    if (!sharedMemory.create(1)) {
      raiseExistingWindow(shmId);
      return s_exitDuplicate;
    }
  }

  // 统一主题：调色板 + 中文字体 + 样式表（见 gui/theme/kylin.qss）
  deskflow::gui::Theme::apply(&app);

  // Sets the fallback icon path and fallback theme
  updateIconTheme();

  qInstallMessageHandler(deskflow::gui::messages::messageHandler);

  // 再挂一层文件日志（内部会转给上面的界面 handler），
  // 这样界面和 ~/.cache/kylin-kvm/logs/kylin-kvm.log 都有完整记录
  installFileLogger();
  qInfo("=== %s %s starting (pid %d) ===", kAppName, kPackageVersion, int(QCoreApplication::applicationPid()));
  qInfo("%s v%s", kAppName, kPackageVersion);

#if defined(Q_OS_MACOS)

  if (app.applicationDirPath().startsWith("/Volumes/")) {
    QString msgBody = QStringLiteral(
        "Please drag %1 to the Applications folder, "
        "and open it from there."
    );
    QMessageBox::information(nullptr, kAppName, msgBody.arg(kAppName));
    return 1;
  }

  if (!checkMacAssistiveDevices()) {
    return 1;
  }
#endif

  // --no-reset
  if (parser.isSet(resetOption)) {
    diagnostic::clearSettings(false);
  }

  MainWindow mainWindow;
  mainWindow.open(parser.isSet(trayOption));

  return QApplication::exec();
}

#if defined(Q_OS_MACOS)
bool checkMacAssistiveDevices()
{
  // new in mavericks, applications are trusted individually
  // with use of the accessibility api. this call will show a
  // prompt which can show the security/privacy/accessibility
  // tab, with a list of allowed applications. deskflow should
  // show up there automatically, but will be unchecked.

  if (AXIsProcessTrusted()) {
    return true;
  }

  const void *keys[] = {kAXTrustedCheckOptionPrompt};
  const void *trueValue[] = {kCFBooleanTrue};
  CFDictionaryRef options = CFDictionaryCreate(nullptr, keys, trueValue, 1, nullptr, nullptr);

  bool result = AXIsProcessTrustedWithOptions(options);
  CFRelease(options);
  return result;
}
#endif
