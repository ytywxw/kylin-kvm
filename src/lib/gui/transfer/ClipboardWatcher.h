/*
 * Kylin KVM -- 一套键鼠跨屏控制多台电脑
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 *
 * 监听本机剪贴板：用户"复制"文件时通知上层，由文件通道把文件推给对端，
 * 对端落地后写进自己的剪贴板，于是可以在对端直接 Ctrl+V 粘贴。
 */

#pragma once

#include <QObject>
#include <QStringList>
#include <QTimer>

class ClipboardWatcher : public QObject
{
  Q_OBJECT

public:
  explicit ClipboardWatcher(QObject *parent = nullptr);

  /// @brief 我们自己写剪贴板后调用，避免把刚收到的文件又发回去（回声）
  void suppress(int ms = 2000);

  /// @brief 是否启用（对端没连上时没必要监听）
  void setEnabled(bool enabled);

Q_SIGNALS:
  /// @brief 用户复制了文件（路径均为本机存在的本地文件）
  void filesCopied(const QStringList &paths);
  /// @brief 剪贴板里有目录但被跳过（当前传输通道只支持文件）
  void directoriesSkipped(int count);

private:
  void onClipboardChanged();

  QTimer m_debounce;
  qint64 m_suppressUntil = 0;
  bool m_enabled = true;
};
