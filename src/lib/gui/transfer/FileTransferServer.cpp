/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "FileTransferServer.h"

#include <QPointer>
#include <thread>
#include "FileTransferUtils.h"

using namespace deskflow::gui::transfer;

#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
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
  // 兜底泵：只在真正传输期间运行
  m_pumpTimer = new QTimer(this);
  m_pumpTimer->setInterval(30);
  connect(m_pumpTimer, &QTimer::timeout, this, [this] {
    if (m_dropping)
      pump();
  });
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

quint16 FileTransferServer::port() const
{
  return m_server->serverPort();
}

bool FileTransferServer::isListening() const
{
  return m_server->isListening();
}

bool FileTransferServer::hasPeer() const
{
  return m_socket && m_socket->state() == QAbstractSocket::ConnectedState;
}

void FileTransferServer::setAcceptingPeers(bool accepting)
{
  m_accepting = accepting;
}

void FileTransferServer::setExpectedToken(const QByteArray &token)
{
  m_expectedToken = token;
}

void FileTransferServer::onNewConnection()
{
  while (auto *socket = m_server->nextPendingConnection()) {
    // 键鼠链路上没有对端时，不接受任何文件通道连接：
    // 否则局域网里谁都能连上来往桌面推文件。
    if (!m_accepting) {
      socket->write("busy\n");
      socket->flush();
      socket->disconnectFromHost();
      socket->deleteLater();
      continue;
    }

    // 同一时间只保留一个对端；但只有同一个 IP 的重连才允许顶掉，
    // 别的机器连进来直接拒掉（避免传输被第三方截走）。
    QString incoming = socket->peerAddress().toString();
    if (incoming.startsWith(QLatin1String("::ffff:")))
      incoming.remove(0, 7);
    if (m_socket && !m_peerAddress.isEmpty() && incoming != m_peerAddress) {
      Q_EMIT logMessage(tr("[Warning] Rejected file channel from %1 (another peer is active)").arg(incoming));
      socket->write("busy\n");
      socket->flush();
      socket->disconnectFromHost();
      socket->deleteLater();
      continue;
    }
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
      const bool interrupted = m_dropping;
      const auto fileCount = m_queue.size();
      const auto sent = m_sentBytes;
      const auto elapsed = int(m_elapsed.elapsed());
      resetTransfer();
      if (interrupted)
        Q_EMIT transferFinished(false, fileCount, sent, elapsed);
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
  consumeIncoming();
}

void FileTransferServer::consumeIncoming()
{
  while (!m_buffer.isEmpty()) {
    // 正在收对端推来的文件内容
    if (m_inRemaining > 0) {
      const qint64 take = qMin<qint64>(m_inRemaining, m_buffer.size());
      if (m_inFile)
        m_inFile->write(m_buffer.constData(), take);
      m_buffer.remove(0, int(take));
      m_inRemaining -= take;
      if (m_inRemaining == 0 && m_inFile) {
        m_inFile->close();
        delete m_inFile;
        m_inFile = nullptr;
      }
      continue;
    }

    const int nl = m_buffer.indexOf('\n');
    if (nl < 0)
      return;

    const auto line = m_buffer.left(nl);
    m_buffer.remove(0, nl + 1);

    const auto doc = QJsonDocument::fromJson(line);
    if (!doc.isObject())
      continue;
    const auto obj = doc.object();
    const auto type = obj.value(QStringLiteral("t")).toString();

    if (type == QLatin1String("hello")) {
      // 令牌校验：不知道主控端指纹的第三方在这里被挡住
      if (!m_expectedToken.isEmpty()) {
        const auto token = obj.value(QStringLiteral("token")).toString().toLatin1();
        if (token != m_expectedToken) {
          Q_EMIT logMessage(
              tr("[Warning] File channel rejected: token mismatch from %1").arg(m_peerAddress)
          );
          sendLine(QByteArrayLiteral("deny"));
          m_socket->flush();
          m_socket->disconnectFromHost();
          continue;
        }
      }
      // 名字是握手包里才带来的：刚连上时 peerName 还是空的，
      // 控制器那一侧会直接 return，结果"对端名→IP"永远登记不上（布局页显示未连接）。
      // 这里补发一次，让上层拿到完整信息。
      m_peerName = obj.value(QStringLiteral("name")).toString();
      Q_EMIT peerChanged(true);
      Q_EMIT logMessage(tr("[Info] Peer identified: %1 (%2)").arg(m_peerName, m_peerAddress));
      continue;
    }

    // 对端推文件过来（客户端 → 主控端）
    if (type == QLatin1String("file")) {
      if (m_inFile) {
        m_inFile->close();
        delete m_inFile;
        m_inFile = nullptr;
      }
      const auto name = obj.value(QStringLiteral("n")).toString();
      const auto size = static_cast<qint64>(obj.value(QStringLiteral("s")).toDouble());
      const bool clip = obj.value(QStringLiteral("clip")).toBool();
      if (clip && m_inDir.isEmpty()) {
        m_inClipboard = true;
        m_inDir = newClipboardDir();
      }
      const auto root = m_inClipboard && !m_inDir.isEmpty() ? m_inDir : desktopDir();
      // 有相对路径就按原结构落盘（目录复制），没有就当单个文件放根目录
      const auto relative = obj.value(QStringLiteral("p")).toString();
      QString targetPath;
      QString targetName;
      if (!relative.isEmpty() && isSafeRelativePath(relative)) {
        targetPath = QDir(root).filePath(relative);
        targetName = QFileInfo(relative).fileName();
        QDir().mkpath(QFileInfo(targetPath).absolutePath());
      } else {
        targetName = name.isEmpty() ? defaultFileName() : name;
        targetPath = QDir(root).filePath(targetName);
      }
      const auto target = targetPath;
      m_inFile = new QFile(uniquePath(QFileInfo(targetPath).absolutePath(), QFileInfo(targetPath).fileName()));
      if (!m_inFile->open(QIODevice::WriteOnly)) {
        Q_EMIT logMessage(tr("[Error] Cannot write file: %1").arg(target));
        delete m_inFile;
        m_inFile = nullptr;
        m_inRemaining = size;
        continue;
      }
      m_inSaved << m_inFile->fileName();
      if (!relative.isEmpty() && !relative.contains(QLatin1Char('/')))
        m_inTops << m_inFile->fileName();
      else if (relative.isEmpty())
        m_inTops << m_inFile->fileName();
      m_inRemaining = size;
      continue;
    }

    if (type == QLatin1String("dir")) {
      const auto relative = obj.value(QStringLiteral("p")).toString();
      if (!isSafeRelativePath(relative))
        continue;
      // 只有目录的传输（例如复制空目录）也要落到暂存目录，不能掉到桌面
      if (obj.value(QStringLiteral("clip")).toBool() && m_inDir.isEmpty()) {
        m_inClipboard = true;
        m_inDir = newClipboardDir();
      }
      const auto root = m_inClipboard && !m_inDir.isEmpty() ? m_inDir : desktopDir();
      const auto made = QDir(root).filePath(relative);
      QDir().mkpath(made);
      m_inSaved << made;
      if (!relative.contains(QLatin1Char('/')))
        m_inTops << made;
      continue;
    }

    if (type == QLatin1String("end")) {
      if (m_inFile) {
        m_inFile->close();
        delete m_inFile;
        m_inFile = nullptr;
      }
      if (!m_inSaved.isEmpty()) {
        if (m_inClipboard) {
          Q_EMIT logMessage(tr("[Info] Received %1 item(s) for clipboard").arg(m_inSaved.size()));
          const auto rootDir = m_inDir.isEmpty() ? desktopDir() : m_inDir;
          const auto tops = topLevelPaths(rootDir, m_inSaved);
          Q_EMIT clipboardFilesReceived(tops.isEmpty() ? m_inSaved : tops);
        } else {
          Q_EMIT logMessage(tr("[Info] Received %1 file(s) from peer").arg(m_inSaved.size()));
          Q_EMIT filesReceived(m_inSaved);
        }
      }
      m_inSaved.clear();
      m_inRemaining = 0;
      m_inClipboard = false;
      m_inDir.clear();
      m_inTops.clear();
    }
  }
}

void FileTransferServer::sendLine(const QByteArray &json)
{
  if (!hasPeer())
    return;
  m_socket->write(json);
  m_socket->write("\n");
}

void FileTransferServer::offer(const QStringList &paths, bool asClipboard)
{
  if (!hasPeer()) {
    Q_EMIT logMessage(tr("[Warning] No peer on the file channel, cannot send files."));
    return;
  }

  if (m_dropping || m_expanding) {
    Q_EMIT logMessage(tr("[Warning] A transfer is already running, please retry later"));
    return;
  }
  m_offerClipboard = asClipboard;
  m_dropPending = false;
  beginOffer(paths, asClipboard);
}

void FileTransferServer::beginOffer(const QStringList &paths, bool asClipboard)
{
  // 目录可能很大（几万个文件），展开放在后台线程，避免卡住界面
  m_expanding = true;
  QPointer<FileTransferServer> guard(this);
  std::thread([guard, paths, asClipboard] {
    qint64 total = 0;
    int skipped = 0;
    int links = 0;
    const auto queue = expandTransferEntries(paths, &total, &skipped, &links);
    if (!guard)
      return;
    QMetaObject::invokeMethod(
        guard,
        [guard, queue, total, skipped, links, asClipboard] {
          if (guard)
            guard->onExpanded(queue, total, links, skipped);
        },
        Qt::QueuedConnection
    );
  }).detach();
}

void FileTransferServer::onExpanded(
    const QList<deskflow::gui::transfer::TransferEntry> &queue, qint64 total, int skippedLinks, int skipped
)
{
  m_expanding = false;

  if (skippedLinks > 0)
    Q_EMIT logMessage(tr("[Warning] Skipped %1 symbolic link(s)").arg(skippedLinks));
  if (skipped > skippedLinks)
    Q_EMIT logMessage(tr("[Warning] Skipped %1 unreadable item(s)").arg(skipped - skippedLinks));

  m_queue = queue;
  m_index = -1;
  m_totalBytes = total;
  m_sentBytes = 0;
  m_lastProgressAt = 0;
  m_elapsed.start();

  if (m_queue.isEmpty())
    return;

  QJsonArray files;
  for (const auto &entry : m_queue) {
    if (entry.isDir)
      continue;
    files.append(
        QJsonObject{{QStringLiteral("n"), QFileInfo(entry.relativePath).fileName()},
                    {QStringLiteral("s"), double(entry.size)}}
    );
  }

  sendLine(QJsonDocument(QJsonObject{{QStringLiteral("t"), QStringLiteral("offer")}, {QStringLiteral("files"), files}})
               .toJson(QJsonDocument::Compact));

  // 展开期间就按下了"松手"（commitDrop）
  if (m_dropPending) {
    m_dropPending = false;
    commitDrop();
  }
}

void FileTransferServer::commitDrop()
{
  if (m_expanding) {
    m_dropPending = true;  // 等展开完再真正开始
    return;
  }
  if (!hasPeer() || m_queue.isEmpty())
    return;

  m_dropping = true;
  if (m_pumpTimer)
    m_pumpTimer->start();
  sendLine(QJsonDocument(QJsonObject{{QStringLiteral("t"), QStringLiteral("drop")}}).toJson(QJsonDocument::Compact));
  pump();
}

void FileTransferServer::resetTransfer()
{
  if (m_file) {
    m_file->close();
    delete m_file;
    m_file = nullptr;
  }
  m_queue.clear();
  m_index = -1;
  m_fileSize = 0;
  m_sent = 0;
  m_dropping = false;
  if (m_pumpTimer)
    m_pumpTimer->stop();
}

void FileTransferServer::pump()
{
  if (!m_dropping || !hasPeer())
    return;

  // 对端读得慢时先让出，等 bytesWritten 再继续，避免把整份文件堆进内存
  while (m_socket->bytesToWrite() < kMaxBuffered) {
    if (!m_file) {
      ++m_index;
      if (m_index < m_queue.size() && m_queue.at(m_index).isDir) {
        // 空目录：只发一条记录，对端 mkpath
        QJsonObject dirMsg{
            {QStringLiteral("t"), QStringLiteral("dir")},
            {QStringLiteral("p"), m_queue.at(m_index).relativePath},
        };
        if (m_offerClipboard)
          dirMsg.insert(QStringLiteral("clip"), true);
        sendLine(QJsonDocument(dirMsg).toJson(QJsonDocument::Compact));
        continue;
      }
      if (m_index >= m_queue.size()) {
        sendLine(QJsonDocument(QJsonObject{{QStringLiteral("t"), QStringLiteral("end")}}).toJson(QJsonDocument::Compact));
        m_socket->flush();
        const auto fileCount = m_queue.size();
        const auto sent = m_sentBytes;
        const auto elapsed = int(m_elapsed.elapsed());
        resetTransfer();
        Q_EMIT transferProgress(sent, qMax(sent, qint64(1)));
        Q_EMIT transferFinished(true, fileCount, sent, elapsed);
        return;
      }

      const auto &entry = m_queue.at(m_index);
      const QFileInfo info(entry.absolutePath);
      m_file = new QFile(entry.absolutePath);
      if (!m_file->open(QIODevice::ReadOnly)) {
        delete m_file;
        m_file = nullptr;
        continue;
      }

      m_fileSize = m_file->size();
      m_sent = 0;
      QJsonObject fileMsg{
          {QStringLiteral("t"), QStringLiteral("file")},
          {QStringLiteral("n"), info.fileName()},
          {QStringLiteral("p"), entry.relativePath},
          {QStringLiteral("s"), double(m_fileSize)},
      };
      if (m_offerClipboard)
        fileMsg.insert(QStringLiteral("clip"), true);
      sendLine(QJsonDocument(fileMsg).toJson(QJsonDocument::Compact));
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
    m_sentBytes += chunk.size();
    const auto elapsed = m_elapsed.elapsed();
    if (elapsed - m_lastProgressAt >= 300) {
      m_lastProgressAt = elapsed;
      Q_EMIT transferProgress(m_sentBytes, m_totalBytes);
    }
  }

  m_socket->flush();
}
