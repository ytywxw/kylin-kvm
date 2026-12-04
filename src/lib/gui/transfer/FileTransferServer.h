/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "FileTransferUtils.h"

#include <QElapsedTimer>
#include <QTimer>
#include <QObject>
#include <QStringList>

class QFile;
class QTcpServer;
class QTcpSocket;

/**
 * @brief 文件传输的发送端（跑在主控机 / 服务端）。
 *
 * 主控机知道"指针正在往屏幕外拖"，但被控机不知道，所以由被控机主动连过来：
 * 服务端只需监听 24801，等被控机连上后就能推「拖了什么」和文件内容。
 *
 * 协议是「一行 JSON + 可能的裸数据」：
 *   {"t":"offer","files":[{"n":"a.png","s":1234}]}   拖拽开始，先告诉对方要传什么
 *   {"t":"cancel"}                                   拖到一半放弃了
 *   {"t":"drop"}                                     松手，开始真正传输
 *   {"t":"file","n":"a.png","s":1234}                紧随其后是 s 字节的文件内容
 *   {"t":"end"}                                      全部发完
 */
class FileTransferServer : public QObject
{
  Q_OBJECT

public:
  explicit FileTransferServer(QObject *parent = nullptr);
  ~FileTransferServer() override;

  bool start(quint16 port);
  void stop();
  [[nodiscard]] bool isListening() const;
  /// @brief 实际监听端口（传 0 让系统分配时，用来取真实端口）
  [[nodiscard]] quint16 port() const;
  [[nodiscard]] bool hasPeer() const;

  /// @brief 只在对端确实在键鼠链路上时才允许接入（防止任意主机推文件到桌面）
  void setAcceptingPeers(bool accepting);

  /// @brief 期望的接入令牌（由本机 TLS 指纹派生）；为空表示不校验
  void setExpectedToken(const QByteArray &token);
  [[nodiscard]] QString peerName() const
  {
    return m_peerName;
  }
  [[nodiscard]] QString peerAddress() const
  {
    return m_peerAddress;
  }

  /// @brief 先把文件清单发给对端（只发清单，不传内容），随后用 commitDrop 开始传
  void offer(const QStringList &paths, bool asClipboard = false);

  /// @brief 松手：真正开始传文件
  void commitDrop();

Q_SIGNALS:
  void peerChanged(bool connected);
  void logMessage(const QString &text);

  /// @brief 对端推过来的文件已经全部写到本机桌面
  void filesReceived(const QStringList &paths);
  /// @brief 收到的是"复制粘贴"的文件，已落到暂存目录，调用方应写进剪贴板
  void clipboardFilesReceived(const QStringList &paths);

  /// @brief 发送进度（大约每 300ms 一次）
  void transferProgress(qint64 sent, qint64 total);
  /// @brief 本次发送结束；ok=false 表示中途断了
  void transferFinished(bool ok, int fileCount, qint64 bytes, int elapsedMs);

private:
  void onNewConnection();
  void onReadyRead();
  void consumeIncoming();
  void pump();
  void sendLine(const QByteArray &json);
  void resetTransfer();
  void beginOffer(const QStringList &paths, bool asClipboard);
  void onExpanded(const QList<deskflow::gui::transfer::TransferEntry> &queue, qint64 total, int skippedLinks, int skipped);

  QTcpServer *m_server = nullptr;
  QTcpSocket *m_socket = nullptr;
  QByteArray m_buffer;
  QString m_peerName;
  QString m_peerAddress;

  // 对端反向推文件时的工作状态
  QFile *m_inFile = nullptr;
  qint64 m_inRemaining = 0;
  QStringList m_inSaved;

  QList<deskflow::gui::transfer::TransferEntry> m_queue;
  int m_index = -1;
  QFile *m_file = nullptr;
  qint64 m_fileSize = 0;
  qint64 m_sent = 0;
  bool m_dropping = false;
  bool m_accepting = false;
  QByteArray m_expectedToken;
  bool m_offerClipboard = false;
  bool m_expanding = false;      ///< 正在后台展开目录
  bool m_dropPending = false;    ///< 展开期间收到了 commitDrop
  bool m_inClipboard = false;
  QString m_inDir;
  QStringList m_inTops;  ///< 顶层条目（相对路径无 '/'），剪贴板只引用这些

  // 进度统计
  qint64 m_totalBytes = 0;
  qint64 m_sentBytes = 0;
  qint64 m_lastProgressAt = 0;
  QElapsedTimer m_elapsed;
  /// 兜底泵：bytesWritten 不保证每次都会来，靠定时器保证大文件不会卡在第一个高水位
  QTimer *m_pumpTimer = nullptr;
};
