/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 - 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QCryptographicHash>
#include <QDateTime>
#include <QStandardPaths>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QString>

namespace deskflow::gui::transfer {

/// @brief 收文件的目录：优先用系统桌面，没有就退回 home（中文/英文桌面都照顾到）
inline QString desktopDir()
{
  auto dir = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
  if (!dir.isEmpty() && QDir(dir).exists())
    return dir;

  for (const auto &candidate :
       {QDir::homePath() + QStringLiteral("/桌面"), QDir::homePath() + QStringLiteral("/Desktop")}) {
    if (QDir(candidate).exists())
      return candidate;
  }
  return QDir::homePath();
}

/// @brief 目标文件重名时自动加 " (1)"，不覆盖桌面已有文件
inline QString uniquePath(const QString &dir, const QString &name)
{
  const QFileInfo info(name);
  const auto base = info.completeBaseName().isEmpty() ? name : info.completeBaseName();
  const auto suffix = info.suffix().isEmpty() ? QString() : QStringLiteral(".") + info.suffix();

  auto path = QDir(dir).filePath(name);
  int counter = 1;
  while (QFileInfo::exists(path))
    path = QDir(dir).filePath(QStringLiteral("%1 (%2)%3").arg(base).arg(counter++).arg(suffix));
  return path;
}

/// @brief 文件通道的接入令牌：由「主控端 TLS 证书指纹」派生。
///        两端都能独立算出同一个值（客户端从 core 拿到对端指纹），
///        局域网里不知道指纹的第三方算不出来。
inline QByteArray fileChannelToken(const QString &fingerprint)
{
  auto normalized = fingerprint;
  normalized.remove(QLatin1Char(':')).remove(QLatin1Char(' '));
  normalized = normalized.toLower();  // toLower() 返回副本，不能链式写在 remove 后面
  if (normalized.isEmpty())
    return {};
  return QCryptographicHash::hash(QByteArrayLiteral("kylin-kvm-file:") + normalized.toUtf8(), QCryptographicHash::Sha256)
      .toHex();
}

/// @brief 剪贴板粘贴用的暂存根目录：~/.cache/kylin-kvm/clipboard
inline QString clipboardRootDir()
{
  // 路径写死成 ~/.cache/kylin-kvm/clipboard：
  // CacheLocation 会拼成 kylin-kvm/kylin-kvm，GenericCacheLocation 又受 XDG_CACHE_HOME 影响
  // （实测有的机器把它设成了 ~/.cache/kylin-kvm），只有 homePath 是稳定可预期的。
  const auto root = QDir(QDir::homePath()).filePath(QStringLiteral(".cache/kylin-kvm/clipboard"));
  QDir().mkpath(root);
  return root;
}

/// @brief 为一次"复制粘贴"建立独立子目录，避免和历史内容混在一起
inline QString newClipboardDir()
{
  const auto stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
  auto dir = QDir(clipboardRootDir()).filePath(stamp);
  QDir().mkpath(dir);
  return dir;
}

/// @brief 清理超过 maxAgeHours 的暂存目录（启动时调用）
inline void cleanupClipboardDirs(int maxAgeHours = 24)
{
  QDir root(clipboardRootDir());
  const auto cutoff = QDateTime::currentDateTime().addSecs(-3600 * maxAgeHours);
  for (const auto &info : root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
    if (info.lastModified() < cutoff)
      QDir(info.absoluteFilePath()).removeRecursively();
  }
}

/// @brief 对端没给文件名时的兜底
inline QString defaultFileName()
{
  return QStringLiteral("received-file");
}

} // namespace deskflow::gui::transfer
