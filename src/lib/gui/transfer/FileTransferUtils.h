/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 - 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QCryptographicHash>
#include <functional>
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

/// @brief 传输队列里的一项：文件或空目录
struct TransferEntry
{
  QString absolutePath;  ///< 本机绝对路径（读文件用）
  QString relativePath;  ///< 对端落盘用的相对路径，如 "photos/2024/a.jpg"
  qint64 size = 0;
  bool isDir = false;
};

/// @brief 相对路径安全检查：不能是绝对路径、不能含 ..
inline bool isSafeRelativePath(const QString &relative)
{
  if (relative.isEmpty() || QDir::isAbsolutePath(relative) || relative.startsWith(QLatin1Char('/')))
    return false;
  for (const auto &part : relative.split(QLatin1Char('/'))) {
    if (part == QLatin1String("..") || part == QLatin1String("."))
      return false;
  }
  return true;
}

/// @brief 把一批路径展开成传输队列：文件原样，目录递归（含空目录），符号链接跳过
/// @param totalBytes 输出：所有文件的总字节数（进度条要用）
/// @param skipped 输出：被跳过的项数（符号链接、读不了的等）
inline QList<TransferEntry> expandTransferEntries(
    const QStringList &paths, qint64 *totalBytes = nullptr, int *skipped = nullptr, int *skippedLinks = nullptr,
    int maxEntries = 20000
)
{
  QList<TransferEntry> entries;
  qint64 total = 0;
  int skip = 0;
  int skipLinks = 0;

  std::function<void(const QString &, const QString &, int)> walk = [&](const QString &absolute,
                                                                       const QString &relative, int depth) {
    if (entries.size() >= maxEntries || depth > 32) {
      ++skip;
      return;
    }

    const QFileInfo info(absolute);
    if (info.isSymLink()) {  // 跟随容易成环，统一跳过
      ++skip;
      ++skipLinks;
      return;
    }

    if (info.isDir()) {
      const auto children = QDir(absolute).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden);
      if (children.isEmpty()) {
        entries.append({absolute, relative, 0, true});  // 空目录也要传，否则对端缺层
        return;
      }
      for (const auto &child : children)
        walk(child.absoluteFilePath(), relative + QLatin1Char('/') + child.fileName(), depth + 1);
      return;
    }

    if (!info.isFile() || !info.isReadable()) {
      ++skip;
      return;
    }

    entries.append({absolute, relative, info.size(), false});
    total += info.size();
  };

  for (const auto &path : paths) {
    const QFileInfo info(path);
    if (!info.exists()) {
      ++skip;
      continue;
    }
    walk(path, info.fileName(), 0);
  }

  if (totalBytes)
    *totalBytes = total;
  if (skipped)
    *skipped = skip;
  if (skippedLinks)
    *skippedLinks = skipLinks;
  return entries;
}


/// @brief 从一批落地路径里取出"顶层项"（第一条路径段），剪贴板只引用这些，
///        否则粘贴时会把目录内容和平铺的文件混在一起。
inline QStringList topLevelPaths(const QString &root, const QStringList &saved)
{
  QStringList tops;
  for (const auto &path : saved) {
    const auto rel = QDir(root).relativeFilePath(path);
    if (rel.isEmpty() || rel.startsWith(QLatin1String("..")))
      continue;
    const auto first = rel.section(QLatin1Char('/'), 0, 0);
    const auto top = QDir(root).filePath(first);
    if (!tops.contains(top))
      tops << top;
  }
  return tops;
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
