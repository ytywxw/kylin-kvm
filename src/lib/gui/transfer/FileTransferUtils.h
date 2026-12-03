/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 - 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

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

/// @brief 对端没给文件名时的兜底
inline QString defaultFileName()
{
  return QStringLiteral("received-file");
}

} // namespace deskflow::gui::transfer
