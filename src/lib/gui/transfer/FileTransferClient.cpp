/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "FileTransferClient.h"
#include "FileTransferUtils.h"

using namespace deskflow::gui::transfer;

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QTcpSocket>
#include <QTimer>

namespace {
constexpr int kRetryMs = 5000;
} // namespace

FileTransferClient::FileTransferClient(QObject *parent) : QObject(parent), m_socket(new QTcpSocket(this))
{
  connect(m_socket, &QTcpSocket::readyRead, this, &FileTransferClient::onReadyRead);
  connect(m_socket, &QTcpSocket::connected, this, [this] {
    Q_EMIT logMessage(tr("[Info] Connected to the server file channel (%1:%2)").arg(m_host).arg(m_port));
    // 说明一下自己是谁，方便主控端日志里对号
    const auto hello = QJsonDocument(QJsonObject{
                                         {QStringLiteral("t"), QStringLiteral("hello")},
                                         {QStringLiteral("name"), QHostInfo::localHostName()},
                                     })
                           .toJson(QJsonDocument::Compact);
    m_socket->write(hello);
    m_socket->write("\n");
  });
  connect(m_socket, &QAbstractSocket::errorOccurred, this, [this] {
    scheduleRetry();
  });
  connect(m_socket, &QTcpSocket::disconnected, this, [this] { scheduleRetry(); });
}

FileTransferClient::~FileTransferClient()
{
  closeCurrentFile();
}

bool FileTransferClient::isConnected() const
{
  return m_socket->state() == QAbstractSocket::ConnectedState;
}

void FileTransferClient::start(const QString &host, quint16 port)
{
  if (host.trimmed().isEmpty())
    return;

  m_host = host.trimmed();
  m_port = port;
  connectToServer();
}

bool FileTransferClient::sendFiles(const QStringList &paths)
{
  if (!isConnected() || paths.isEmpty())
    return false;

  for (const auto &path : paths) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
      continue;

    const QFileInfo info(file);
    const auto header = QJsonDocument(QJsonObject{
                                          {QStringLiteral("t"), QStringLiteral("file")},
                                          {QStringLiteral("n"), info.fileName()},
                                          {QStringLiteral("s"), double(file.size())},
                                      })
                            .toJson(QJsonDocument::Compact);
    m_socket->write(header);
    m_socket->write("\n");

    while (!file.atEnd()) {
      const auto chunk = file.read(256 * 1024);
      m_socket->write(chunk);
      m_socket->flush();
      m_socket->waitForBytesWritten(30000);
    }
  }

  m_socket->write(QJsonDocument(QJsonObject{{QStringLiteral("t"), QStringLiteral("end")}}).toJson(QJsonDocument::Compact));
  m_socket->write("\n");
  m_socket->flush();
  m_socket->waitForBytesWritten(30000);
  return true;
}

void FileTransferClient::stop()
{
  m_host.clear();
  if (m_socket->state() != QAbstractSocket::UnconnectedState) {
    m_socket->abort();
  }
}

void FileTransferClient::connectToServer()
{
  if (m_host.isEmpty() || isConnected())
    return;
  if (m_socket->state() != QAbstractSocket::UnconnectedState)
    return;

  // 异步连接：对端没起来时不要卡住界面
  m_socket->connectToHost(m_host, m_port);
}

void FileTransferClient::scheduleRetry()
{
  if (m_host.isEmpty() || m_retryScheduled)
    return;
  m_retryScheduled = true;
  QTimer::singleShot(kRetryMs, this, [this] {
    m_retryScheduled = false;
    if (!m_host.isEmpty() && !isConnected()) {
      m_socket->abort();
      connectToServer();
    }
  });
}

void FileTransferClient::onReadyRead()
{
  m_buffer.append(m_socket->readAll());

  while (!m_buffer.isEmpty()) {
    // 正在收文件内容：能吃多少吃多少
    if (m_remaining > 0) {
      const qint64 take = qMin<qint64>(m_remaining, m_buffer.size());
      if (m_file)
        m_file->write(m_buffer.constData(), take);
      m_buffer.remove(0, int(take));
      m_remaining -= take;
      if (m_remaining == 0)
        closeCurrentFile();
      continue;
    }

    const int nl = m_buffer.indexOf('\n');
    if (nl < 0)
      break;

    const auto line = m_buffer.left(nl);
    m_buffer.remove(0, nl + 1);
    handleControlLine(line);
  }
}

void FileTransferClient::handleControlLine(const QByteArray &line)
{
  const auto doc = QJsonDocument::fromJson(line);
  if (!doc.isObject())
    return;
  const auto obj = doc.object();
  const auto type = obj.value(QStringLiteral("t")).toString();

  if (type == QLatin1String("drop")) {
    m_saved.clear();
    return;
  }

  if (type == QLatin1String("file")) {
    closeCurrentFile();

    const auto name = obj.value(QStringLiteral("n")).toString();
    const auto size = static_cast<qint64>(obj.value(QStringLiteral("s")).toDouble());

    const auto path = uniquePath(desktopDir(), name.isEmpty() ? defaultFileName() : name);
    m_file = new QFile(path);
    if (!m_file->open(QIODevice::WriteOnly)) {
      Q_EMIT logMessage(tr("[Error] Cannot write file: %1").arg(path));
      delete m_file;
      m_file = nullptr;
      m_remaining = size; // 仍然要把数据读完，否则后面全乱
      return;
    }
    m_saved << path;
    m_remaining = size;
    return;
  }

  if (type == QLatin1String("end")) {
    closeCurrentFile();
    if (!m_saved.isEmpty())
      Q_EMIT filesSaved(m_saved);
    m_saved.clear();
    m_remaining = 0;
  }
}

void FileTransferClient::closeCurrentFile()
{
  if (!m_file)
    return;
  m_file->flush();
  m_file->close();
  delete m_file;
  m_file = nullptr;
}

