/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QObject>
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

  /// @brief 把本机文件推给主控端（右键菜单「跨屏传输到服务端」用）
  bool sendFiles(const QStringList &paths);
  void stop();
  [[nodiscard]] bool isConnected() const;

Q_SIGNALS:
  /// @brief 对端开始拖文件（文件名列表 + 总字节数）
  void offerReceived(const QStringList &names, qint64 totalBytes);

  /// @brief 对端取消了这次拖拽
  void offerCanceled();

  /// @brief 文件已经全部写到桌面
  void filesSaved(const QStringList &paths);

  void logMessage(const QString &text);

private:
  void connectToServer();
  void scheduleRetry();
  void onReadyRead();
  void handleControlLine(const QByteArray &line);
  void closeCurrentFile();
  static QString desktopDir();
  static QString uniquePath(const QString &dir, const QString &name);

  QTcpSocket *m_socket = nullptr;
  QByteArray m_buffer;

  QString m_host;
  quint16 m_port = 0;
  bool m_retryScheduled = false;

  QStringList m_names;
  int m_index = -1;
  QFile *m_file = nullptr;
  qint64 m_remaining = 0;
  QStringList m_saved;
};
