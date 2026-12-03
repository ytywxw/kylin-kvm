/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 - 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QHash>
#include <QObject>
#include <QStringList>

class FileTransferServer;
class FileTransferClient;
class QLocalSocket;

/**
 * @brief 文件通道的"总控"：把 24801 的启停、角色判断、以及 peony 插件发来的请求
 *        都收在这一层，MainWindow 只负责把状态喂进来、把日志/消息接出去。
 *
 * 角色和运行状态由外部推送（setServerMode / setRunning / setRemoteHost），
 * 收到变化后调用 sync() 重新判断该监听还是该连接。
 */
class FileTransferController : public QObject
{
  Q_OBJECT

public:
  explicit FileTransferController(QObject *parent = nullptr);
  ~FileTransferController() override;

  /// @brief 主控端(true) 还是客户端(false)
  void setServerMode(bool server);
  /// @brief core 是否在运行（不在跑就把通道全关掉）
  void setRunning(bool running);
  /// @brief 客户端模式下要连的服务端地址
  void setRemoteHost(const QString &host);
  /// @brief 文件通道端口（默认 24801，可在设置里改）
  void setTransferPort(quint16 port);

  /// @brief 主控端自己的 TLS 证书指纹：据此生成接入令牌
  void setLocalFingerprint(const QString &fingerprint);
  /// @brief 客户端拿到的「对端（主控端）证书指纹」：据此生成接入令牌
  void setPeerFingerprint(const QString &fingerprint);
  /// @brief 主控端当前已连接的客户端名字（右键菜单的二级菜单用）
  void setConnectedClients(const QStringList &clients);

  /// @brief 按当前状态启停通道
  void sync();

  /// @brief 现在能不能给对端发文件
  [[nodiscard]] bool canSendToPeer() const;
  /// @brief 给对端发文件；asClipboard=true 表示这是"复制粘贴"，对端落到暂存目录并写剪贴板
  bool sendToPeer(const QStringList &paths, bool asClipboard = false);

  /// @brief 插件与主程序之间的本地协议版本，改协议就要加一
  static constexpr int kLocalProtocolVersion = 1;

  /// @brief 处理本地请求（"KVMKVM ..."），返回 true 表示已处理
  bool handleLocalRequest(const QString &request, QLocalSocket *socket);

  /// @brief 学到的 对端名 → IP，屏幕布局页用
  [[nodiscard]] QHash<QString, QString> peerAddresses() const
  {
    return m_peerIps;
  }

Q_SIGNALS:
  void logMessage(const QString &line);
  void filesReceived(const QStringList &paths);
  /// @brief 对端"复制"的文件已落地，调用方应写入本机剪贴板
  void clipboardFilesReceived(const QStringList &paths);

  /// @brief 发送进度（约每 300ms 一次）
  void transferProgress(qint64 sent, qint64 total);
  /// @brief 一次发送结束（ok=false 表示中断）
  void transferFinished(bool ok, int fileCount, qint64 bytes, int elapsedMs);
  /// @brief 从对端 hello 里学到了名字和地址
  void peerAddressKnown(const QString &name, const QString &address);

private:
  void applyState();
  void reply(QLocalSocket *socket, const QByteArray &text) const;

  FileTransferServer *m_server = nullptr;
  FileTransferClient *m_client = nullptr;

  bool m_serverMode = true;
  bool m_running = false;
  QString m_remoteHost;
  quint16 m_port = 24801;
  QStringList m_clients;
  QHash<QString, QString> m_peerIps;
};
