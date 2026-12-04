/*
 * Kylin KVM -- 一套键鼠跨屏控制多台电脑
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "ClipboardWatcher.h"

#include <QClipboard>
#include <QDateTime>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMimeData>
#include <QUrl>

ClipboardWatcher::ClipboardWatcher(QObject *parent) : QObject(parent)
{
  // 复制文件时剪贴板会连发几次变化，攒一下
  m_debounce.setSingleShot(true);
  m_debounce.setInterval(250);
  connect(&m_debounce, &QTimer::timeout, this, &ClipboardWatcher::onClipboardChanged);

  if (auto *clipboard = QGuiApplication::clipboard()) {
    connect(clipboard, &QClipboard::dataChanged, this, [this] {
      if (m_enabled)
        m_debounce.start();
    });
  }
}

void ClipboardWatcher::suppress(int ms)
{
  m_suppressUntil = QDateTime::currentMSecsSinceEpoch() + ms;
  m_debounce.stop();
}

void ClipboardWatcher::setEnabled(bool enabled)
{
  m_enabled = enabled;
  if (!enabled)
    m_debounce.stop();
}

void ClipboardWatcher::onClipboardChanged()
{
  if (QDateTime::currentMSecsSinceEpoch() < m_suppressUntil)
    return;

  auto *clipboard = QGuiApplication::clipboard();
  if (!clipboard)
    return;

  const auto *mime = clipboard->mimeData();
  if (!mime || !mime->hasUrls())
    return;

  QStringList paths;
  for (const auto &url : mime->urls()) {
    if (!url.isLocalFile())
      continue;
    const auto path = url.toLocalFile();
    const QFileInfo info(path);
    // 只处理真实存在的本地文件：远程 URL、纯文本路径都不算
    if (!info.exists())
      continue;
    // 目录也可以：由传输层递归展开（空目录、嵌套结构都会保留）
    paths << path;
  }

  if (!paths.isEmpty())
    Q_EMIT filesCopied(paths);
}
