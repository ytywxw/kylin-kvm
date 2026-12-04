/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "FileTransferUtils.h"

#include <QElapsedTimer>
#include <QObject>

class QTimer;
#include <QStringList>

class QFile;
class QTcpSocket;

/**
 * @brief 文件传输的接收端（跑在被控机 / 客户端）。
 *
 * 被控机知道主控机的地址，所以由它主动连 24801 并保持长连接：
 * 收到 offer 就弹出跟随指针的小窗，收到 drop 之后把文件写到桌面。
 */
class FileTransferClient : public QObject
{
  Q_OBJECT

public:
  explicit FileTransferClient(QObject *parent = nullptr);
  ~FileTransferClient() override;

  void start(const QString &host, quint16 port);

  /// @brief 把本机文件推给主控端（右键菜单「跨屏传输到服务端」用）。
  ///        异步分块发送：只读盘、塞进 socket 缓冲，绝不阻塞 GUI 线程。
  bool sendFiles(const QStringList &paths, bool asClipboard = false);
  void stop();
  /// @brief 接入令牌（由对端 TLS 指纹派生）；为空则不发（对端会拒绝，直到拿到指纹）
  void setToken(const QByteArray &token)
  {
    m_token = token;
  }
  [[nodiscard]] bool isConnected() const;

Q_SIGNALS:
  /// @brief 文件已经全部写到桌面
  void filesSaved(const QStringList &paths);
  /// @brief 收到的是"复制粘贴"的文件，已落到暂存目录
  void clipboardFilesReceived(const QStringList &paths);

  /// @brief 发送进度（大约每 300ms 一次）
  void transferProgress(qint64 sent, qint64 total);
  /// @brief 本次发送结束；ok=false 表示中途断了
  void transferFinished(bool ok, int fileCount, qint64 bytes, int elapsedMs);

  void logMessage(const QString &text);

private:
  void connectToServer();
  void scheduleRetry();
  void onReadyRead();
  void handleControlLine(const QByteArray &line);
  void closeCurrentFile();
  void pumpOut();
  void beginSend(const QStringList &paths, bool asClipboard);
  void finishOut(bool ok);

  QTcpSocket *m_socket = nullptr;
  QByteArray m_buffer;
  QByteArray m_token;
  bool m_outClipboard = false;
  bool m_expanding = false;
  bool m_inClipboard = false;
  QString m_inDir;
  QStringList m_inTops;  ///< 顶层条目，剪贴板只引用这些

  QString m_host;
  quint16 m_port = 0;
  bool m_retryScheduled = false;

  QFile *m_file = nullptr;
  qint64 m_remaining = 0;
  QStringList m_saved;

  // 发送侧（反向推送）状态
  QList<deskflow::gui::transfer::TransferEntry> m_outQueue;
  QFile *m_outFile = nullptr;
  qint64 m_outRemaining = 0;
  bool m_outSending = false;
  qint64 m_outTotal = 0;
  qint64 m_outSent = 0;
  qint64 m_outLastProgressAt = 0;
  int m_outFileCount = 0;
  QElapsedTimer m_outElapsed;
  /// 兜底泵：某些情况下 bytesWritten 不会再来（例如 flush 已经写空但仍然缓冲满），
  /// 靠这个 30ms 的定时器保证传输能继续推进。
  QTimer *m_outPump = nullptr;
};
