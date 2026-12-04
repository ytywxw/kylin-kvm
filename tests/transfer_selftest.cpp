/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 - 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 *
 * 传输层自测：不依赖 Qt Test（我们的打包环境没带 Qt6::Test），
 * 纯 assert + 真实 socket，跑起来是确定性的，约几秒。
 */

#include "transfer/FileTransferClient.h"
#include "transfer/FileTransferServer.h"
#include "transfer/FileTransferUtils.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdio>
#include <functional>

using namespace deskflow::gui::transfer;

static int g_failures = 0;

#define CHECK(cond, msg)                                                                                              \
  do {                                                                                                                \
    if (cond) {                                                                                                       \
      std::printf("   ok  %s\n", msg);                                                                                \
    } else {                                                                                                          \
      std::printf("  !!   %s   (%s:%d)\n", msg, __FILE__, __LINE__);                                                  \
      ++g_failures;                                                                                                   \
    }                                                                                                                 \
  } while (0)

static void waitMs(int ms)
{
  QEventLoop loop;
  QTimer::singleShot(ms, &loop, &QEventLoop::quit);
  loop.exec();
}

static bool waitFor(const std::function<bool()> &pred, int timeoutMs = 5000)
{
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < timeoutMs) {
    if (pred())
      return true;
    waitMs(20);
  }
  return pred();
}

// ---------------------------------------------------------------- uniquePath

static void testUniquePath()
{
  std::printf("\n== uniquePath\n");
  QTemporaryDir dir;
  CHECK(dir.isValid(), "临时目录可用");

  const auto a = dir.filePath(QStringLiteral("a.txt"));
  CHECK(uniquePath(dir.path(), QStringLiteral("a.txt")) == a, "没有同名文件时原样返回");

  QFile f(a);
  CHECK(f.open(QIODevice::WriteOnly), "创建 a.txt");
  f.close();

  CHECK(
      uniquePath(dir.path(), QStringLiteral("a.txt")) == dir.filePath(QStringLiteral("a (1).txt")),
      "冲突时加 (1)"
  );

  QFile g(dir.filePath(QStringLiteral("a (1).txt")));
  CHECK(g.open(QIODevice::WriteOnly), "创建 a (1).txt");
  g.close();
  CHECK(
      uniquePath(dir.path(), QStringLiteral("a.txt")) == dir.filePath(QStringLiteral("a (2).txt")),
      "连续冲突时递增到 (2)"
  );

  QFile h(dir.filePath(QStringLiteral("README")));
  CHECK(h.open(QIODevice::WriteOnly), "创建无扩展名文件");
  h.close();
  CHECK(
      uniquePath(dir.path(), QStringLiteral("README")) == dir.filePath(QStringLiteral("README (1)")),
      "无扩展名也能正确处理"
  );
}

// ------------------------------------------------------------ 接入许可（安全）

static void testAcceptGate()
{
  std::printf("\n== 服务端接入许可\n");
  FileTransferServer server;
  CHECK(server.start(0), "服务端能在随机端口监听");
  CHECK(server.port() > 0, "拿到真实端口");

  // 1) 未授权：应该收到 busy 并被断开
  server.setAcceptingPeers(false);
  QTcpSocket rejected;
  rejected.connectToHost(QHostAddress::LocalHost, server.port());
  CHECK(rejected.waitForConnected(2000), "未授权时 TCP 仍能连上（随后被拒）");
  CHECK(waitFor([&] { return rejected.bytesAvailable() > 0; }, 2000), "收到拒绝响应");
  CHECK(QString::fromUtf8(rejected.readAll()).startsWith(QLatin1String("busy")), "响应是 busy");
  CHECK(waitFor([&] { return rejected.state() == QAbstractSocket::UnconnectedState; }, 2000), "随后被断开");
  CHECK(!server.hasPeer(), "未授权的连接没有成为对端");

  // 2) 授权：正常握手
  server.setAcceptingPeers(true);
  QTcpSocket accepted;
  bool peerChanged = false;
  QObject::connect(&server, &FileTransferServer::peerChanged, [&](bool connected) {
    if (connected)
      peerChanged = true;
  });

  accepted.connectToHost(QHostAddress::LocalHost, server.port());
  CHECK(accepted.waitForConnected(2000), "授权后能连上");
  accepted.write("{\"t\":\"hello\",\"name\":\"selftest\"}\n");
  accepted.flush();
  CHECK(waitFor([&] { return server.hasPeer(); }, 3000), "握手后成为对端");
  CHECK(peerChanged, "peerChanged(true) 已发出");
  CHECK(server.peerName() == QLatin1String("selftest"), "对端名字正确");
}

// ------------------------------------------------------ 客户端异步发送（核心）

static void testClientAsyncSend()
{
  std::printf("\n== 客户端异步发送\n");

  // 假的接收端：只统计字节数，检测结尾的 {"t":"end"}
  QTcpServer sink;
  CHECK(sink.listen(QHostAddress::LocalHost, 0), "假接收端开始监听");

  QByteArray received;
  bool sawEnd = false;
  QObject::connect(&sink, &QTcpServer::newConnection, [&] {
    while (auto *socket = sink.nextPendingConnection()) {
      QObject::connect(socket, &QTcpSocket::readyRead, [&, socket] {
        const auto chunk = socket->readAll();
        received += chunk;
        if (chunk.contains("\"t\":\"end\""))
          sawEnd = true;
      });
    }
  });

  FileTransferClient client;
  client.start(QStringLiteral("127.0.0.1"), sink.serverPort());
  CHECK(waitFor([&] { return client.isConnected(); }, 5000), "客户端连上接收端");

  // 造一个 8MB 文件
  QTemporaryDir dir;
  const auto path = dir.filePath(QStringLiteral("payload.bin"));
  QFile file(path);
  CHECK(file.open(QIODevice::WriteOnly), "创建 8MB 测试文件");
  QByteArray block(1024 * 1024, 'x');
  for (int i = 0; i < 8; ++i)
    file.write(block);
  file.close();
  const auto size = QFileInfo(path).size();
  CHECK(size == 8LL * 1024 * 1024, "文件大小 8MB");

  // 进度单调 + 完成信号
  qint64 lastSent = -1;
  bool monotonic = true;
  int progressCount = 0;
  QObject::connect(&client, &FileTransferClient::transferProgress, [&](qint64 sent, qint64 total) {
    if (sent < lastSent)
      monotonic = false;
    lastSent = sent;
    ++progressCount;
    if (total < sent)
      monotonic = false;
  });

  bool finished = false;
  bool finishOk = false;
  qint64 finishBytes = 0;
  QObject::connect(&client, &FileTransferClient::transferFinished, [&](bool ok, int, qint64 bytes, int) {
    finished = true;
    finishOk = ok;
    finishBytes = bytes;
  });

  // 关键：sendFiles 必须立刻返回，不能阻塞事件循环
  QElapsedTimer timer;
  timer.start();
  const bool queued = client.sendFiles({path});
  const auto callMs = timer.elapsed();
  CHECK(queued, "sendFiles 接受任务");
  CHECK(callMs < 100, qPrintable(QStringLiteral("sendFiles 立即返回（%1 ms）").arg(callMs)));

  CHECK(waitFor([&] { return finished; }, 30000), "发送在 30 秒内结束");
  CHECK(finishOk, "transferFinished(ok=true)");
  CHECK(finishBytes == size, "上报字节数等于文件大小");
  CHECK(monotonic, "进度单调不减");
  CHECK(progressCount >= 1, qPrintable(QStringLiteral("进度回调次数 %1（至少一次初始进度）").arg(progressCount)));

  CHECK(waitFor([&] { return sawEnd; }, 5000), "接收端收到 end 标记");
  CHECK(received.size() > size, "接收端收到的字节数大于文件本身（含头部）");
  CHECK(received.size() < size + 4096, "头部开销合理（小于 4KB）");

  client.stop();
}

// ------------------------------------------------- 服务端发送（大文件不卡住）

static void testServerSend()
{
  std::printf("\n== 服务端发送 8MB\n");

  FileTransferServer server;
  CHECK(server.start(0), "服务端监听");
  server.setAcceptingPeers(true);

  QTcpSocket peer;
  peer.connectToHost(QHostAddress::LocalHost, server.port());
  CHECK(peer.waitForConnected(2000), "对端连上");
  peer.write("{\"t\":\"hello\",\"name\":\"peer\"}\n");
  peer.flush();
  CHECK(waitFor([&] { return server.hasPeer(); }, 3000), "握手完成，对端就绪");

  // 8MB 待发文件
  QTemporaryDir dir;
  const auto path = dir.filePath(QStringLiteral("big.bin"));
  QFile file(path);
  CHECK(file.open(QIODevice::WriteOnly), "创建 8MB 文件");
  QByteArray block(1024 * 1024, 'y');
  for (int i = 0; i < 8; ++i)
    file.write(block);
  file.close();
  const auto size = QFileInfo(path).size();

  qint64 received = 0;
  bool sawEnd = false;
  QObject::connect(&peer, &QTcpSocket::readyRead, [&] {
    const auto chunk = peer.readAll();
    received += chunk.size();
    if (chunk.contains("\"t\":\"end\""))
      sawEnd = true;
  });

  bool finished = false;
  bool ok = false;
  qint64 bytes = 0;
  QObject::connect(&server, &FileTransferServer::transferFinished, [&](bool fOk, int, qint64 fBytes, int) {
    finished = true;
    ok = fOk;
    bytes = fBytes;
  });

  server.offer({path});
  server.commitDrop();

  CHECK(waitFor([&] { return finished; }, 30000), "服务端发送在 30 秒内结束（大文件不卡住）");
  CHECK(ok, "transferFinished(ok=true)");
  CHECK(bytes == size, "上报字节数等于文件大小");
  CHECK(waitFor([&] { return sawEnd; }, 5000), "对端收到 end");
  CHECK(received >= size, "对端收到的数据不少于文件大小");
}


// ------------------------------------------------------------ 接入令牌（安全）

static void testTokenGate()
{
  std::printf("\n== 文件通道令牌\n");

  // 两端用同一份"证书指纹"就能算出同一个令牌
  const auto token = fileChannelToken(QStringLiteral("AA:BB:CC:DD"));
  const auto same = fileChannelToken(QStringLiteral("aabbccdd"));
  CHECK(!token.isEmpty(), "令牌非空");
  CHECK(token == same, "指纹大小写/冒号不影响令牌");

  FileTransferServer server;
  CHECK(server.start(0), "服务端监听");
  server.setAcceptingPeers(true);
  server.setExpectedToken(token);

  // 1) 不带令牌：应被拒绝
  {
    QTcpSocket peer;
    peer.connectToHost(QHostAddress::LocalHost, server.port());
    CHECK(peer.waitForConnected(2000), "TCP 连上");
    peer.write("{\"t\":\"hello\",\"name\":\"intruder\"}\n");
    peer.flush();
    CHECK(waitFor([&] { return peer.bytesAvailable() > 0; }, 3000), "收到拒绝响应");
    CHECK(QString::fromUtf8(peer.readAll()).startsWith(QLatin1String("deny")), "响应是 deny");
    CHECK(waitFor([&] { return !server.hasPeer(); }, 2000), "未通过令牌校验的没有成为对端");
    peer.abort();
  }

  // 2) 令牌错误：同样被拒
  {
    QTcpSocket peer;
    peer.connectToHost(QHostAddress::LocalHost, server.port());
    CHECK(peer.waitForConnected(2000), "TCP 再次连上");
    peer.write("{\"t\":\"hello\",\"name\":\"intruder\",\"token\":\"deadbeef\"}\n");
    peer.flush();
    CHECK(waitFor([&] { return peer.bytesAvailable() > 0; }, 3000), "错误令牌收到响应");
    CHECK(QString::fromUtf8(peer.readAll()).startsWith(QLatin1String("deny")), "错误令牌被 deny");
    peer.abort();
  }

  // 3) 正确令牌：握手成功
  {
    QTcpSocket peer;
    peer.connectToHost(QHostAddress::LocalHost, server.port());
    CHECK(peer.waitForConnected(2000), "TCP 第三次连上");
    const auto hello = QStringLiteral("{\"t\":\"hello\",\"name\":\"trusted\",\"token\":\"%1\"}\n").arg(token);
    peer.write(hello.toLatin1());
    peer.flush();
    CHECK(waitFor([&] { return server.hasPeer(); }, 3000), "正确令牌握手成功");
    CHECK(server.peerName() == QLatin1String("trusted"), "对端名字正确");
    peer.abort();
  }
}


// ---------------------------------------------------- 复制粘贴（剪贴板模式）

static void testClipboardMode()
{
  std::printf("\n== 复制粘贴模式\n");

  // 1) 服务端发送时要把 clip 标记带上
  FileTransferServer server;
  CHECK(server.start(0), "服务端监听");
  server.setAcceptingPeers(true);

  QTcpSocket peer;
  peer.connectToHost(QHostAddress::LocalHost, server.port());
  CHECK(peer.waitForConnected(2000), "对端连上");
  peer.write("{\"t\":\"hello\",\"name\":\"peer\"}\n");
  peer.flush();
  CHECK(waitFor([&] { return server.hasPeer(); }, 3000), "握手完成");

  QTemporaryDir dir;
  const auto path = dir.filePath(QStringLiteral("copied.txt"));
  QFile f(path);
  f.open(QIODevice::WriteOnly);
  f.write("hello clipboard");
  f.close();

  QByteArray received;
  QObject::connect(&peer, &QTcpSocket::readyRead, [&] { received += peer.readAll(); });

  server.offer({path}, true);
  server.commitDrop();
  CHECK(waitFor([&] { return received.contains("\"t\":\"end\""); }, 5000), "发送完成");
  CHECK(received.contains("\"clip\":true"), "file 消息里带 clip 标记");

  // 2) 接收端收到 clip 标记时，应落到暂存目录而不是桌面
  FileTransferServer receiver;
  CHECK(receiver.start(0), "接收端监听");
  receiver.setAcceptingPeers(true);

  QTcpSocket sender;
  sender.connectToHost(QHostAddress::LocalHost, receiver.port());
  CHECK(sender.waitForConnected(2000), "发送端连上接收端");
  sender.write("{\"t\":\"hello\",\"name\":\"sender\"}\n");
  sender.flush();
  CHECK(waitFor([&] { return receiver.hasPeer(); }, 3000), "接收端握手完成");

  QStringList staged;
  QObject::connect(&receiver, &FileTransferServer::clipboardFilesReceived, [&](const QStringList &paths) {
    staged = paths;
  });

  const QByteArray payload = "clipboard payload";
  const auto header = QStringLiteral("{\"t\":\"file\",\"n\":\"pasted.txt\",\"s\":%1,\"clip\":true}\n").arg(payload.size());
  sender.write(header.toLatin1());
  sender.write(payload);
  sender.write("{\"t\":\"end\"}\n");
  sender.flush();

  CHECK(waitFor([&] { return !staged.isEmpty(); }, 5000), "收到 clipboardFilesReceived");
  if (!staged.isEmpty()) {
    const auto root = clipboardRootDir();
    CHECK(staged.first().startsWith(root), qPrintable(QStringLiteral("落在暂存目录：%1").arg(staged.first())));
    QFile stagedFile(staged.first());
    CHECK(stagedFile.open(QIODevice::ReadOnly), "暂存文件可读");
    CHECK(stagedFile.readAll() == payload, "内容正确");
    CHECK(!QFileInfo::exists(desktopDir() + "/pasted.txt"), "没有写到桌面");
  }
}


// ------------------------------------------------------------ 目录传输

static void testDirectoryTransfer()
{
  std::printf("\n== 目录传输\n");

  QTemporaryDir src;
  QDir().mkpath(src.filePath("tree/sub"));
  QDir().mkpath(src.filePath("tree/empty"));

  auto writeFile = [](const QString &path, const QByteArray &data) {
    QFile f(path);
    f.open(QIODevice::WriteOnly);
    f.write(data);
    f.close();
  };
  writeFile(src.filePath("tree/a.txt"), "AAA");
  writeFile(src.filePath("tree/sub/b.txt"), "BBBB");

  qint64 total = 0;
  int skipped = 0;
  const auto entries = expandTransferEntries({src.filePath("tree")}, &total, &skipped);
  CHECK(total == 7, qPrintable(QStringLiteral("总字节数 7（实际 %1）").arg(total)));
  CHECK(entries.size() == 3, qPrintable(QStringLiteral("3 个条目（2 文件 + 1 空目录，实际 %1）").arg(entries.size())));
  bool hasEmptyDir = false;
  bool hasNested = false;
  for (const auto &e : entries) {
    if (e.isDir && e.relativePath.endsWith("empty"))
      hasEmptyDir = true;
    if (e.relativePath == "tree/sub/b.txt")
      hasNested = true;
  }
  CHECK(hasEmptyDir, "空目录被收录");
  CHECK(hasNested, "嵌套文件的相对路径正确");

  // 相对路径安全检查
  CHECK(isSafeRelativePath("a/b.txt"), "正常相对路径通过");
  CHECK(!isSafeRelativePath("../etc/passwd"), ".. 被拒");
  CHECK(!isSafeRelativePath("/etc/passwd"), "绝对路径被拒");
  CHECK(!isSafeRelativePath("a/../b"), "中间 .. 被拒");

  // 符号链接：跳过并计数（对端不会收到一个空壳）
  QTemporaryDir linkDir;
  QFile target(linkDir.filePath("real.txt"));
  target.open(QIODevice::WriteOnly);
  target.write("real");
  target.close();
  QFile::link(linkDir.filePath("real.txt"), linkDir.filePath("alias.txt"));
  qint64 linkTotal = 0;
  int linkSkipped = 0;
  int linkCount = 0;
  const auto linkEntries = expandTransferEntries({linkDir.path()}, &linkTotal, &linkSkipped, &linkCount);
  CHECK(linkCount == 1, qPrintable(QStringLiteral("识别出 1 个符号链接（实际 %1）").arg(linkCount)));
  CHECK(linkEntries.size() == 1, "符号链接没有进入传输队列");

  // 真发一次，确认日志里会提示跳过了软链
  FileTransferServer srv;
  srv.start(0);
  srv.setAcceptingPeers(true);
  QTcpSocket p2;
  p2.connectToHost(QHostAddress::LocalHost, srv.port());
  p2.waitForConnected(2000);
  p2.write("{\"t\":\"hello\",\"name\":\"peer\"}\n");
  p2.flush();
  CHECK(waitFor([&] { return srv.hasPeer(); }, 3000), "握手完成（软链用例）");

  QStringList logs;
  QObject::connect(&srv, &FileTransferServer::logMessage, [&](const QString &line) { logs << line; });
  srv.offer({linkDir.path()});
  CHECK(waitFor([&] { return !logs.isEmpty(); }, 5000), "收到日志");
  bool warned = false;
  for (const auto &line : logs) {
    if (line.contains(QLatin1String("symbolic link")))
      warned = true;
  }
  CHECK(warned, qPrintable(QStringLiteral("日志里提示跳过软链：%1").arg(logs.join(" | "))));

  // 真的传一遍：服务端发目录，裸 socket 收，检查对端建出同样的结构
  FileTransferServer server;
  CHECK(server.start(0), "服务端监听");
  server.setAcceptingPeers(true);

  QTcpSocket peer;
  peer.connectToHost(QHostAddress::LocalHost, server.port());
  CHECK(peer.waitForConnected(2000), "对端连上");
  peer.write("{\"t\":\"hello\",\"name\":\"peer\"}\n");
  peer.flush();
  CHECK(waitFor([&] { return server.hasPeer(); }, 3000), "握手完成");

  QByteArray received;
  QObject::connect(&peer, &QTcpSocket::readyRead, [&] { received += peer.readAll(); });

  server.offer({src.filePath("tree")});
  server.commitDrop();
  CHECK(waitFor([&] { return received.contains("\"t\":\"end\""); }, 8000), "目录发送完成");
  CHECK(received.contains("\"t\":\"dir\""), "空目录有独立的 dir 消息");
  CHECK(received.contains("\"p\":\"tree/sub/b.txt\""), "嵌套文件带相对路径");

  // 接收端：把一个 file+dir 写进真实暂存目录，验证落地结构
  FileTransferServer receiver;
  CHECK(receiver.start(0), "接收端监听");
  receiver.setAcceptingPeers(true);
  QTcpSocket sender;
  sender.connectToHost(QHostAddress::LocalHost, receiver.port());
  CHECK(sender.waitForConnected(2000), "发送端连上");
  sender.write("{\"t\":\"hello\",\"name\":\"sender\"}\n");
  sender.flush();
  CHECK(waitFor([&] { return receiver.hasPeer(); }, 3000), "接收端握手完成");

  QStringList staged;
  QObject::connect(&receiver, &FileTransferServer::clipboardFilesReceived, [&](const QStringList &paths) {
    staged = paths;
  });

  sender.write("{\"t\":\"dir\",\"p\":\"tree/empty\",\"clip\":true}\n");
  const QByteArray payload = "nested";
  const auto header = QStringLiteral("{\"t\":\"file\",\"n\":\"b.txt\",\"p\":\"tree/sub/b.txt\",\"s\":%1,\"clip\":true}\n")
                          .arg(payload.size());
  sender.write(header.toLatin1());
  sender.write(payload);
  sender.write("{\"t\":\"end\"}\n");
  sender.flush();

  CHECK(waitFor([&] { return !staged.isEmpty(); }, 5000), "接收端报告了落地项");
  CHECK(staged.size() == 1, qPrintable(QStringLiteral("剪贴板只引用顶层 1 项（实际 %1）").arg(staged.size())));
  if (!staged.isEmpty()) {
    const auto top = staged.first();
    CHECK(top.endsWith("/tree"), qPrintable(QStringLiteral("顶层是 tree 目录：%1").arg(top)));
    CHECK(QDir(top + "/empty").exists(), "空目录被创建");
    CHECK(QFileInfo::exists(top + "/sub/b.txt"), "嵌套文件按相对路径落盘");
    QFile nested(top + "/sub/b.txt");
    Q_UNUSED(nested);
  }
}


// -------------------------------------------------- 大目录不阻塞（异步展开）

static void testLargeDirectoryDoesNotBlock()
{
  std::printf("\n== 大目录不阻塞\n");

  QTemporaryDir root;
  QDir().mkpath(root.filePath("big"));
  for (int i = 0; i < 40; ++i) {
    const auto sub = root.filePath(QStringLiteral("big/d%1").arg(i));
    QDir().mkpath(sub);
    for (int j = 0; j < 50; ++j) {
      QFile f(QDir(sub).filePath(QStringLiteral("f%1.txt").arg(j)));
      f.open(QIODevice::WriteOnly);
      f.write("x");
      f.close();
    }
  }

  FileTransferServer server;
  server.start(0);
  server.setAcceptingPeers(true);
  QTcpSocket peer;
  peer.connectToHost(QHostAddress::LocalHost, server.port());
  peer.waitForConnected(2000);
  peer.write("{\"t\":\"hello\",\"name\":\"peer\"}\n");
  peer.flush();
  CHECK(waitFor([&] { return server.hasPeer(); }, 3000), "握手完成");

  QElapsedTimer timer;
  timer.start();
  server.offer({root.filePath("big")});
  const auto offerMs = timer.elapsed();
  CHECK(offerMs < 50, qPrintable(QStringLiteral("2000 个文件的目录，offer 立刻返回（%1 ms）").arg(offerMs)));

  bool finished = false;
  QObject::connect(&server, &FileTransferServer::transferFinished, [&](bool, int, qint64, int) {
    finished = true;
  });
  server.commitDrop();
  CHECK(waitFor([&] { return finished; }, 30000), "异步展开后仍能完成发送");
}

int main(int argc, char **argv)
{
  QCoreApplication app(argc, argv);

  testUniquePath();
  testAcceptGate();
  testTokenGate();
  testClipboardMode();
  testDirectoryTransfer();
  testLargeDirectoryDoesNotBlock();
  testClientAsyncSend();
  testServerSend();

  std::printf("\n%s（失败 %d 项）\n", g_failures == 0 ? "== 全部通过" : "== 有失败", g_failures);
  return g_failures == 0 ? 0 : 1;
}
