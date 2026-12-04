/*
 * Kylin KVM -- 一套键鼠跨屏控制多台电脑
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 *
 * peony（文件管理器）的右键菜单扩展：选中文件 → 右键 → 「跨屏传输到 …」，
 * 把文件通过本程序的 24801 通道送到另一台电脑的桌面。
 *
 * 这个插件只做两件事：
 *   1. 问主程序（本地 socket 「deskflow-gui」）现在有哪些已连接的电脑；
 *   2. 把选中的文件路径发给主程序，具体传输由主程序负责。
 */

#include <QAction>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QMenu>
#include <QSettings>
#include <QUrl>

#include <QtPlugin>

#include "menu-plugin-iface.h"

namespace {

constexpr auto kGuiSocket = "kylin-kvm-gui";
// 旧版主程序用的名字：升级过渡期两边都试一下
constexpr auto kGuiSocketLegacy = "deskflow-gui";
// 右键菜单是同步构建的，这里的等待会直接变成"右键卡顿"，
// 所以给短一点；主程序没开时最多也就卡 120ms。
constexpr int kTimeoutMs = 120;
// 同一次右键里会问两遍（角色 + 客户端列表），缓存一下
constexpr qint64 kCacheMs = 2000;
// 与主程序约定的本地协议版本，改协议要同步改 FileTransferController
constexpr int kProtocolVersion = 1;

/// @brief 问主程序一句，返回 "OK xxx" 后面的内容
QString askGui(const QString &request)
{
  QLocalSocket socket;
  socket.connectToServer(QString::fromLatin1(kGuiSocket));
  if (!socket.waitForConnected(kTimeoutMs)) {
    socket.abort();
    socket.connectToServer(QString::fromLatin1(kGuiSocketLegacy));
    if (!socket.waitForConnected(kTimeoutMs))
      return {};
  }

  socket.write(request.toUtf8());
  socket.write("\n");
  socket.flush();

  if (!socket.waitForReadyRead(kTimeoutMs))
    return {};

  const auto reply = QString::fromUtf8(socket.readAll()).trimmed();
  socket.disconnectFromServer();

  if (!reply.startsWith(QLatin1String("OK")))
    return {};
  return reply.mid(2).trimmed();
}

QStringList connectedClients()
{
  static QStringList cached;
  static qint64 cachedAt = 0;
  const auto now = QDateTime::currentMSecsSinceEpoch();
  if (cachedAt != 0 && now - cachedAt < kCacheMs)
    return cached;

  const auto reply = askGui(QStringLiteral("KVMKVM LIST"));
  cached = reply.isEmpty() ? QStringList() : reply.split(QLatin1Char(','), QString::SkipEmptyParts);
  cachedAt = now;
  return cached;
}

enum class Handshake {
  Unreachable, // 主程序没运行
  Mismatch,    // 版本对不上（多半是主程序升级了、插件还是旧的）
  Ready
};

/// @brief 问主程序协议版本，结果缓存 2 秒
Handshake handshake()
{
  static Handshake cached = Handshake::Unreachable;
  static qint64 cachedAt = 0;
  const auto now = QDateTime::currentMSecsSinceEpoch();
  if (cachedAt != 0 && now - cachedAt < kCacheMs)
    return cached;

  const auto reply = askGui(QStringLiteral("KVMKVM HELLO"));
  if (reply.isEmpty())
    cached = Handshake::Unreachable;
  else
    cached = (reply == QString::number(kProtocolVersion)) ? Handshake::Ready : Handshake::Mismatch;

  cachedAt = now;
  return cached;
}

/// @brief 本机是不是主控端（读主程序的配置，不依赖协议）
bool isServerMode()
{
  QSettings settings(QDir::homePath() + QStringLiteral("/.config/kylin-kvm/kylin-kvm.conf"), QSettings::IniFormat);
  return settings.value(QStringLiteral("core/coreMode")).toInt() == 2;
}

void sendFiles(const QStringList &files, const QString &target)
{
  QJsonArray array;
  for (const auto &file : files)
    array.append(file);

  const auto payload = QJsonDocument(QJsonObject{
                                         {QStringLiteral("cmd"), QStringLiteral("send")},
                                         {QStringLiteral("to"), target},
                                         {QStringLiteral("files"), array},
                                     })
                           .toJson(QJsonDocument::Compact);

  QLocalSocket socket;
  socket.connectToServer(QString::fromLatin1(kGuiSocket));
  if (!socket.waitForConnected(kTimeoutMs))
    return;
  socket.write("KVMKVM ");
  socket.write(payload);
  socket.write("\n");
  socket.flush();
  socket.waitForBytesWritten(kTimeoutMs);
  socket.disconnectFromServer();
}

} // namespace

class KylinKvmMenuPlugin : public QObject, public Peony::MenuPluginInterface
{
  Q_OBJECT
  Q_PLUGIN_METADATA(IID MenuPluginInterface_iid FILE "metadata.json")
  Q_INTERFACES(Peony::MenuPluginInterface)

public:
  PluginType pluginType() override
  {
    return PluginType::MenuPlugin;
  }
  const QString name() override
  {
    return QStringLiteral("kylin-kvm-transfer");
  }
  const QString description() override
  {
    return QStringLiteral("Send files to another computer with Kylin KVM");
  }
  const QIcon icon() override
  {
    return QIcon::fromTheme(QStringLiteral("kylin-kvm"));
  }
  void setEnable(bool enable) override
  {
    m_enabled = enable;
  }
  bool isEnable() override
  {
    return m_enabled;
  }
  QString testPlugin() override
  {
    return QStringLiteral("kylin-kvm-menu-plugin");
  }

  QList<QAction *> menuActions(Types types, const QString &uri, const QStringList &selectionUris) override
  {
    Q_UNUSED(types)
    Q_UNUSED(uri)

    if (selectionUris.isEmpty())
      return {};

    QStringList files;
    for (const auto &value : selectionUris) {
      const QUrl url(value);
      if (!url.isLocalFile())
        return {};
      files << url.toLocalFile();
    }
    if (files.isEmpty())
      return {};

    // 先握手：主程序没开或协议对不上时，给一条不可点的说明，别让用户点了没反应
    switch (handshake()) {
    case Handshake::Unreachable: {
      auto *offline = new QAction(QStringLiteral("跨屏传输（主程序未运行）"), nullptr);
      offline->setIcon(icon());
      offline->setEnabled(false);
      return {offline};
    }
    case Handshake::Mismatch: {
      auto *outdated = new QAction(QStringLiteral("跨屏传输（请更新麒麟跨屏键鼠）"), nullptr);
      outdated->setIcon(icon());
      outdated->setEnabled(false);
      return {outdated};
    }
    case Handshake::Ready:
      break;
    }

    const bool server = isServerMode();
    const auto clients = server ? connectedClients() : QStringList();

    auto *action = new QAction(QStringLiteral("跨屏传输到…"), nullptr);
    action->setIcon(icon());

    if (!server) {
      // 客户端只有一个方向：发给主控端
      action->setText(QStringLiteral("跨屏传输到服务器"));
      QObject::connect(action, &QAction::triggered, [files] { sendFiles(files, QStringLiteral("server")); });
      return {action};
    }

    // 主控端：不管连了几台都放进二级菜单
    auto *menu = new QMenu();
    if (clients.isEmpty()) {
      auto *empty = menu->addAction(QStringLiteral("没有已连接的电脑"));
      empty->setEnabled(false);
    } else {
      for (const auto &client : clients) {
        auto *item = menu->addAction(client);
        QObject::connect(item, &QAction::triggered, [files, client] { sendFiles(files, client); });
      }
    }
    action->setMenu(menu);

    return {action};
  }

private:
  bool m_enabled = true;
};

#include "kylin_kvm_menu_plugin.moc"
