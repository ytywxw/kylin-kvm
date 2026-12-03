/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 - 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "FileTransferController.h"
#include "FileTransferClient.h"
#include "FileTransferServer.h"
#include "FileTransferUtils.h"

using namespace deskflow::gui::transfer;

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>

namespace {
/// 文件通道默认端口：GUI 自己的，和 core 的 24800 互不影响
constexpr quint16 kDefaultTransferPort = 24801;
} // namespace

FileTransferController::FileTransferController(QObject *parent)
    : QObject(parent),
      m_server(new FileTransferServer(this)),
      m_client(new FileTransferClient(this))
{
  connect(m_server, &FileTransferServer::logMessage, this, &FileTransferController::logMessage);
  connect(m_client, &FileTransferClient::logMessage, this, &FileTransferController::logMessage);

  connect(m_server, &FileTransferServer::peerChanged, this, [this](bool connected) {
    if (!connected)
      return;
    const auto name = m_server->peerName();
    const auto address = m_server->peerAddress();
    if (name.isEmpty() || address.isEmpty())
      return;
    m_peerIps.insert(name, address);
    Q_EMIT peerAddressKnown(name, address);
  });

  connect(m_server, &FileTransferServer::transferProgress, this, &FileTransferController::transferProgress);
  connect(m_server, &FileTransferServer::transferFinished, this, &FileTransferController::transferFinished);
  connect(m_client, &FileTransferClient::transferProgress, this, &FileTransferController::transferProgress);
  connect(m_client, &FileTransferClient::transferFinished, this, &FileTransferController::transferFinished);

  connect(m_client, &FileTransferClient::filesSaved, this, &FileTransferController::filesReceived);
  connect(m_server, &FileTransferServer::clipboardFilesReceived, this, &FileTransferController::clipboardFilesReceived);
  connect(m_client, &FileTransferClient::clipboardFilesReceived, this, &FileTransferController::clipboardFilesReceived);
  connect(m_server, &FileTransferServer::filesReceived, this, &FileTransferController::filesReceived);
}

FileTransferController::~FileTransferController() = default;

void FileTransferController::setServerMode(bool server)
{
  m_serverMode = server;
}

void FileTransferController::setRunning(bool running)
{
  m_running = running;
}

void FileTransferController::setRemoteHost(const QString &host)
{
  m_remoteHost = host;
}

void FileTransferController::setLocalFingerprint(const QString &fingerprint)
{
  const auto token = fileChannelToken(fingerprint);
  if (token.isEmpty())
    return;
  m_server->setExpectedToken(token);
}

void FileTransferController::setPeerFingerprint(const QString &fingerprint)
{
  const auto token = fileChannelToken(fingerprint);
  if (token.isEmpty())
    return;
  m_client->setToken(token);
}

void FileTransferController::setTransferPort(quint16 port)
{
  m_port = port == 0 ? kDefaultTransferPort : port;
}

void FileTransferController::setConnectedClients(const QStringList &clients)
{
  m_clients = clients;
  // 客户端列表变了，接入许可也要跟着变
  if (m_running && m_serverMode)
    m_server->setAcceptingPeers(!m_clients.isEmpty());
}

void FileTransferController::sync()
{
  applyState();
}

void FileTransferController::applyState()
{
  if (m_running && m_serverMode) {
    // 只有键鼠链路上确实有客户端时才允许别人连文件通道
    m_server->setAcceptingPeers(!m_clients.isEmpty());
    if (!m_server->isListening())
      m_server->start(m_port);
    m_client->stop();
    return;
  }

  if (m_running && !m_serverMode) {
    m_server->stop();
    if (!m_client->isConnected() && !m_remoteHost.isEmpty())
      m_client->start(m_remoteHost, m_port);
    return;
  }

  // core 没跑：两条通道都收掉，也不再接受任何接入
  m_server->setAcceptingPeers(false);
  m_server->stop();
  m_client->stop();
}

void FileTransferController::reply(QLocalSocket *socket, const QByteArray &text) const
{
  if (!socket)
    return;
  socket->write(text);
  socket->flush();
}

bool FileTransferController::canSendToPeer() const
{
  if (!m_running)
    return false;
  return m_serverMode ? m_server->hasPeer() : m_client->isConnected();
}

bool FileTransferController::sendToPeer(const QStringList &paths, bool asClipboard)
{
  if (paths.isEmpty() || !canSendToPeer())
    return false;

  if (m_serverMode) {
    m_server->offer(paths, asClipboard);
    m_server->commitDrop();
  } else if (!m_client->sendFiles(paths, asClipboard)) {
    return false;
  }
  return true;
}

bool FileTransferController::handleLocalRequest(const QString &request, QLocalSocket *socket)
{
  const auto payload = request.mid(QStringLiteral("KVMKVM ").size()).trimmed();

  // 握手：插件先问一句，主程序回协议版本；对不上就提示升级，而不是静默失效
  if (payload == QLatin1String("HELLO")) {
    reply(socket, QStringLiteral("OK %1\n").arg(kLocalProtocolVersion).toUtf8());
    return true;
  }

  if (payload == QLatin1String("LIST")) {
    const auto names = (m_running && m_serverMode) ? m_clients.join(QLatin1Char(',')) : QString();
    reply(socket, QStringLiteral("OK %1\n").arg(names).toUtf8());
    return true;
  }

  const auto doc = QJsonDocument::fromJson(payload.toUtf8());
  if (!doc.isObject()) {
    reply(socket, "ERR bad request\n");
    return true;
  }

  const auto obj = doc.object();
  if (obj.value(QStringLiteral("cmd")).toString() != QLatin1String("send")) {
    reply(socket, "ERR unknown command\n");
    return true;
  }

  QStringList paths;
  for (const auto &value : obj.value(QStringLiteral("files")).toArray()) {
    const auto path = value.toString();
    if (!path.isEmpty())
      paths << path;
  }
  const auto target = obj.value(QStringLiteral("to")).toString();

  if (paths.isEmpty()) {
    reply(socket, "ERR no files\n");
    return true;
  }

  const bool asClipboard = obj.value(QStringLiteral("clip")).toBool(false);
  const bool ok = sendToPeer(paths, asClipboard);

  Q_EMIT logMessage(
      ok ? tr("[Info] Sending %1 file(s) to %2").arg(paths.size()).arg(target)
         : tr("[Warning] File transfer is not available right now")
  );

  reply(socket, ok ? "OK\n" : "ERR not connected\n");
  return true;
}
