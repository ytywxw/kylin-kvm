/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "FileTransferClient.h"

#include <QPointer>
#include <thread>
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
    QJsonObject helloObj{
        {QStringLiteral("t"), QStringLiteral("hello")},
        {QStringLiteral("name"), QHostInfo::localHostName()},
    };
    qInfo("file-channel: connected to %s:%d, token=%s", qPrintable(m_host), int(m_port),
          m_token.isEmpty() ? "empty" : "set");
    if (!m_token.isEmpty())
      helloObj.insert(QStringLiteral("token"), QString::fromLatin1(m_token));
    const auto hello = QJsonDocument(helloObj).toJson(QJsonDocument::Compact);
    m_socket->write(hello);
    m_socket->write("\n");
  });
  connect(m_socket, &QAbstractSocket::errorOccurred, this, [this](QAbstractSocket::SocketError err) {
    qInfo(
        "file-channel: connect failed (%d: %s) host=%s port=%d token=%s", int(err),
        qPrintable(m_socket->errorString()), qPrintable(m_host), int(m_port), m_token.isEmpty() ? "empty" : "set"
    );
    scheduleRetry();
  });
  connect(m_socket, &QTcpSocket::disconnected, this, [this] {
    qInfo("file-channel: disconnected (client)");
    finishOut(false);
    scheduleRetry();
  });
  // 发送是分块的：socket 把缓冲吐出去一部分就再灌一部分
  connect(m_socket, &QTcpSocket::bytesWritten, this, [this] {
    if (m_outSending)
      pumpOut();
  });

  // 兜底：bytesWritten 不是每次都会来（实测 flush 之后可能就断了），
  // 没有它大文件会卡在第一个高水位上。定时器只在发送期间跑。
  m_outPump = new QTimer(this);
  m_outPump->setInterval(30);
  connect(m_outPump, &QTimer::timeout, this, [this] {
    if (m_outSending)
      pumpOut();
  });
}

FileTransferClient::~FileTransferClient()
{
  closeCurrentFile();
  finishOut(false);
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

bool FileTransferClient::sendFiles(const QStringList &paths, bool asClipboard)
{
  if (!isConnected() || paths.isEmpty())
    return false;

  if (m_outSending) {
    // 已经在发了：这一批先不接，避免和进行中的传输抢同一个队列
    Q_EMIT logMessage(tr("[Warning] A transfer is already running, please retry later"));
    return false;
  }
  beginSend(paths, asClipboard);
  return true;
}

void FileTransferClient::beginSend(const QStringList &paths, bool asClipboard)
{
  // 目录可能在几万个文件量级，展开放到后台线程，避免卡住界面
  m_expanding = true;
  m_outSending = true;
  m_outClipboard = asClipboard;
  QPointer<FileTransferClient> guard(this);
  std::thread([guard, paths] {
    qint64 total = 0;
    int skipped = 0;
    int links = 0;
    const auto queue = expandTransferEntries(paths, &total, &skipped, &links);
    if (!guard)
      return;
    QMetaObject::invokeMethod(
        guard,
        [guard, queue, total, skipped, links] {
          if (!guard)
            return;
          auto *self = guard.data();
          self->m_expanding = false;
          if (links > 0)
            Q_EMIT self->logMessage(tr("[Warning] Skipped %1 symbolic link(s)").arg(links));
          if (skipped > links)
            Q_EMIT self->logMessage(tr("[Warning] Skipped %1 unreadable item(s)").arg(skipped - links));
          self->m_outQueue = queue;
          self->m_outTotal = total;
          self->m_outFileCount = queue.size();
          self->m_outSent = 0;
          self->m_outLastProgressAt = 0;
          self->m_outElapsed.start();
          Q_EMIT self->transferProgress(0, self->m_outTotal);
          self->m_outPump->start();
          self->pumpOut();
        },
        Qt::QueuedConnection
    );
  }).detach();
}

void FileTransferClient::pumpOut()
{
  if (!m_socket || m_socket->state() != QAbstractSocket::ConnectedState) {
    finishOut(false);
    return;
  }

  // 只往 socket 里灌到 1MB 水位，剩下的等 bytesWritten 再继续，
  // 这样大文件也不会把界面卡住。
  constexpr qint64 kHighWater = 1024 * 1024;
  constexpr qint64 kChunk = 256 * 1024;

  while (m_socket->bytesToWrite() < kHighWater) {
    if (!m_outFile) {
      if (m_outQueue.isEmpty()) {
        finishOut(true);
        return;
      }
      const auto entry = m_outQueue.takeFirst();
      if (entry.isDir) {
        QJsonObject dirMsg{
            {QStringLiteral("t"), QStringLiteral("dir")},
            {QStringLiteral("p"), entry.relativePath},
        };
        if (m_outClipboard)
          dirMsg.insert(QStringLiteral("clip"), true);
        const auto dirLine = QJsonDocument(dirMsg).toJson(QJsonDocument::Compact);
        m_socket->write(dirLine);
        m_socket->write("\n");
        continue;
      }
      auto *file = new QFile(entry.absolutePath);
      if (!file->open(QIODevice::ReadOnly)) {
        delete file;
        continue;
      }
      m_outFile = file;
      m_outRemaining = file->size();

      const QFileInfo info(*file);
      QJsonObject fileMsg{
          {QStringLiteral("t"), QStringLiteral("file")},
          {QStringLiteral("n"), info.fileName()},
          {QStringLiteral("p"), entry.relativePath},
          {QStringLiteral("s"), double(info.size())},
      };
      if (m_outClipboard)
        fileMsg.insert(QStringLiteral("clip"), true);
      const auto header = QJsonDocument(fileMsg).toJson(QJsonDocument::Compact);
      m_socket->write(header);
      m_socket->write("\n");
      continue;
    }

    if (m_outRemaining <= 0) {
      m_outFile->close();
      delete m_outFile;
      m_outFile = nullptr;
      continue;
    }

    const auto chunk = m_outFile->read(qMin(kChunk, m_outRemaining));
    if (chunk.isEmpty()) {
      // 读盘出错：跳过这个文件，别把后面全卡死
      m_outFile->close();
      delete m_outFile;
      m_outFile = nullptr;
      m_outRemaining = 0;
      continue;
    }
    m_socket->write(chunk);
    m_outRemaining -= chunk.size();
    m_outSent += chunk.size();
    const auto elapsed = m_outElapsed.elapsed();
    if (elapsed - m_outLastProgressAt >= 300) {
      m_outLastProgressAt = elapsed;
      Q_EMIT transferProgress(m_outSent, m_outTotal);
    }
  }

  m_socket->flush();
}

void FileTransferClient::finishOut(bool ok)
{
  // 没在发东西的时候断线（重连、服务端重启）不该报"发送中断"
  const bool wasActive = m_outSending || m_outFile != nullptr || !m_outQueue.isEmpty();

  if (m_outFile) {
    m_outFile->close();
    delete m_outFile;
    m_outFile = nullptr;
  }
  m_outRemaining = 0;
  m_outQueue.clear();
  m_outSending = false;
  if (m_outPump)
    m_outPump->stop();

  if (!wasActive) {
    m_outSent = 0;
    m_outFileCount = 0;
    return;
  }

  const auto sent = m_outSent;
  const auto count = m_outFileCount;
  const auto elapsed = int(m_outElapsed.elapsed());

  if (ok && m_socket && m_socket->state() == QAbstractSocket::ConnectedState) {
    m_socket->write(
        QJsonDocument(QJsonObject{{QStringLiteral("t"), QStringLiteral("end")}}).toJson(QJsonDocument::Compact)
    );
    m_socket->write("\n");
    m_socket->flush();
  } else if (!ok) {
    Q_EMIT logMessage(tr("[Warning] Sending files was interrupted"));
  }

  Q_EMIT transferFinished(ok, count, sent, elapsed);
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
    m_inTops.clear();
    return;
  }

  if (type == QLatin1String("file")) {
    closeCurrentFile();

    const auto name = obj.value(QStringLiteral("n")).toString();
    const auto size = static_cast<qint64>(obj.value(QStringLiteral("s")).toDouble());

    if (obj.value(QStringLiteral("clip")).toBool() && m_inDir.isEmpty()) {
      m_inClipboard = true;
      m_inDir = newClipboardDir();
    }
    const auto root = m_inClipboard && !m_inDir.isEmpty() ? m_inDir : desktopDir();
    const auto relative = obj.value(QStringLiteral("p")).toString();
    QString path;
    if (!relative.isEmpty() && isSafeRelativePath(relative)) {
      const auto target = QDir(root).filePath(relative);
      QDir().mkpath(QFileInfo(target).absolutePath());
      path = uniquePath(QFileInfo(target).absolutePath(), QFileInfo(target).fileName());
      if (!relative.contains(QLatin1Char('/')))
        m_inTops << path;
    } else {
      path = uniquePath(root, name.isEmpty() ? defaultFileName() : name);
    }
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

  if (type == QLatin1String("dir")) {
    const auto relative = obj.value(QStringLiteral("p")).toString();
    if (isSafeRelativePath(relative)) {
      if (obj.value(QStringLiteral("clip")).toBool() && m_inDir.isEmpty()) {
        m_inClipboard = true;
        m_inDir = newClipboardDir();
      }
      const auto root = m_inClipboard && !m_inDir.isEmpty() ? m_inDir : desktopDir();
      const auto made = QDir(root).filePath(relative);
      QDir().mkpath(made);
      m_saved << made;
      if (!relative.contains(QLatin1Char('/')))
        m_inTops << made;
    }
    return;
  }

  if (type == QLatin1String("end")) {
    closeCurrentFile();
    if (!m_saved.isEmpty())
      if (m_inClipboard) {
        Q_EMIT logMessage(tr("[Info] Received %1 item(s) for clipboard").arg(m_saved.size()));
        const auto rootDir = m_inDir.isEmpty() ? desktopDir() : m_inDir;
        const auto tops = topLevelPaths(rootDir, m_saved);
        Q_EMIT clipboardFilesReceived(tops.isEmpty() ? m_saved : tops);
      } else {
        Q_EMIT filesSaved(m_saved);
      }
      m_inClipboard = false;
      m_inDir.clear();
      m_inTops.clear();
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

