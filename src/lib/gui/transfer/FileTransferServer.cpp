/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "FileTransferServer.h"

#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpServer>
#include <QTcpSocket>

namespace {
constexpr int kChunkSize = 256 * 1024;
constexpr qint64 kMaxBuffered = 512 * 1024;
} // namespace

FileTransferServer::FileTransferServer(QObject *parent) : QObject(parent), m_server(new QTcpServer(this))
{
  connect(m_server, &QTcpServer::newConnection, this, &FileTransferServer::onNewConnection);
}

FileTransferServer::~FileTransferServer()
{
  resetTransfer();
}

bool FileTransferServer::start(quint16 port)
{
  if (m_server->isListening())
    return true;

  if (!m_server->listen(QHostAddress::AnyIPv4, port)) {
    Q_EMIT logMessage(tr("[Warning] File channel failed to listen on port %1: %2").arg(port).arg(m_server->errorString()));
    return false;
  }
  Q_EMIT logMessage(tr("[Info] File channel ready (port %1)").arg(port));
  return true;
}

void FileTransferServer::stop()
{
  resetTransfer();

  // 先断开信号再收尾：disconnectFromHost() 可能同步触发 disconnected，
  // 那个槽会把 m_socket 置空，之后再 m_socket->deleteLater() 就是野指针
  if (auto *socket = m_socket) {
    m_socket = nullptr;
    socket->disconnect(this);
    socket->disconnectFromHost();
    socket->deleteLater();
    Q_EMIT peerChanged(false);
  }

  if (m_server->isListening())
    m_server->close();
}

bool FileTransferServer::isListening() const
{
  return m_server->isListening();
}

bool FileTransferServer::hasPeer() const
{
  return m_socket && m_socket->state() == QAbstractSocket::ConnectedState;
}

void FileTransferServer::onNewConnection()
{
  while (auto *socket = m_server->nextPendingConnection()) {
    // 只保留一个对端：新连接顶掉旧连接
    if (m_socket) {
      m_socket->disconnect(this);
      m_socket->deleteLater();
      m_socket = nullptr;
    }
    m_socket = socket;
    m_buffer.clear();
    m_peerName.clear();
    m_peerAddress = socket->peerAddress().toString();
    if (m_peerAddress.startsWith(QLatin1String("::ffff:")))
      m_peerAddress = m_peerAddress.mid(7);
    connect(m_socket, &QTcpSocket::readyRead, this, &FileTransferServer::onReadyRead);
    // 缓冲排空后继续发下一块
    connect(m_socket, &QTcpSocket::bytesWritten, this, &FileTransferServer::pump);
    connect(m_socket, &QTcpSocket::disconnected, this, [this, socket] {
      if (m_socket == socket)
        m_socket = nullptr;
      resetTransfer();
      Q_EMIT peerChanged(false);
      Q_EMIT logMessage(tr("[Info] File channel closed"));
    });
    Q_EMIT peerChanged(true);
    Q_EMIT logMessage(tr("[Info] Peer connected to the file channel (%1)").arg(m_peerAddress));
  }
}

void FileTransferServer::onReadyRead()
{
  if (!m_socket)
    return;
  m_buffer.append(m_socket->readAll());
  // 对端只会发 hello（说明自己是谁），按行读掉
  int nl = m_buffer.indexOf('\n');
  while (nl >= 0) {
    const auto line = m_buffer.left(nl);
    m_buffer.remove(0, nl + 1);
    const auto doc = QJsonDocument::fromJson(line);
    if (doc.isObject() && doc.object().value(QStringLiteral("t")).toString() == QLatin1String("hello")) {
      m_peerName = doc.object().value(QStringLiteral("name")).toString();
    }
    nl = m_buffer.indexOf('\n');
  }
  if (m_buffer.size() > 4096)
    m_buffer.clear();
}

void FileTransferServer::sendLine(const QByteArray &json)
{
  if (!hasPeer())
    return;
  m_socket->write(json);
  m_socket->write("\n");
}

void FileTransferServer::offer(const QStringList &paths)
{
  if (!hasPeer()) {
    Q_EMIT logMessage(tr("[Warning] No peer on the file channel, cannot send files."));
    return;
  }

  m_paths = paths;
  m_index = -1;
  m_dropping = false;

  QJsonArray files;
  for (const auto &path : paths) {
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile())
      continue;
    files.append(QJsonObject{{QStringLiteral("n"), info.fileName()}, {QStringLiteral("s"), double(info.size())}});
  }

  if (files.isEmpty()) {
    m_paths.clear();
    return;
  }

  sendLine(QJsonDocument(QJsonObject{{QStringLiteral("t"), QStringLiteral("offer")}, {QStringLiteral("files"), files}})
               .toJson(QJsonDocument::Compact));
}

void FileTransferServer::commitDrop()
{
  if (!hasPeer() || m_paths.isEmpty())
    return;

  m_dropping = true;
  sendLine(QJsonDocument(QJsonObject{{QStringLiteral("t"), QStringLiteral("drop")}}).toJson(QJsonDocument::Compact));
  pump();
}

void FileTransferServer::cancel()
{
  resetTransfer();
  sendLine(QJsonDocument(QJsonObject{{QStringLiteral("t"), QStringLiteral("cancel")}}).toJson(QJsonDocument::Compact));
}

void FileTransferServer::resetTransfer()
{
  if (m_file) {
    m_file->close();
    delete m_file;
    m_file = nullptr;
  }
  m_paths.clear();
  m_index = -1;
  m_fileSize = 0;
  m_sent = 0;
  m_dropping = false;
}

void FileTransferServer::pump()
{
  if (!m_dropping || !hasPeer())
    return;

  // 对端读得慢时先让出，等 bytesWritten 再继续，避免把整份文件堆进内存
  while (m_socket->bytesToWrite() < kMaxBuffered) {
    if (!m_file) {
      ++m_index;
      if (m_index >= m_paths.size()) {
        sendLine(QJsonDocument(QJsonObject{{QStringLiteral("t"), QStringLiteral("end")}}).toJson(QJsonDocument::Compact));
        m_socket->flush();
        resetTransfer();
        return;
      }

      const QFileInfo info(m_paths.at(m_index));
      m_file = new QFile(info.filePath());
      if (!m_file->open(QIODevice::ReadOnly)) {
        delete m_file;
        m_file = nullptr;
        continue;
      }

      m_fileSize = m_file->size();
      m_sent = 0;
      sendLine(QJsonDocument(QJsonObject{
                                {QStringLiteral("t"), QStringLiteral("file")},
                                {QStringLiteral("n"), info.fileName()},
                                {QStringLiteral("s"), double(m_fileSize)},
                            })
                   .toJson(QJsonDocument::Compact));
    }

    const auto chunk = m_file->read(kChunkSize);
    if (chunk.isEmpty()) {
      m_file->close();
      delete m_file;
      m_file = nullptr;
      continue;
    }

    m_socket->write(chunk);
    m_sent += chunk.size();
  }

  m_socket->flush();
}
