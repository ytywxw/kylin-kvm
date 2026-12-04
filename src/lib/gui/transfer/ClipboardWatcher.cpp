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
  if (!mime)
    return;

  QStringList uris;
  if (mime->hasUrls()) {
    for (const auto &url : mime->urls())
      uris << url.toString();
  } else if (mime->hasFormat(QStringLiteral("x-special/gnome-copied-files"))) {
    // peony / Nautilus 系的文件管理器有时只提供这个格式：
    // 第一行是 copy/cut，后面每行一个 file:// URI
    const auto raw = QString::fromUtf8(mime->data(QStringLiteral("x-special/gnome-copied-files")));
    const auto lines = raw.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const auto &line : lines) {
      const auto trimmed = line.trimmed();
      if (trimmed.startsWith(QLatin1String("file://")))
        uris << trimmed;
    }
  } else if (mime->hasFormat(QStringLiteral("x-special/kde-copied-files"))) {
    const auto raw = QString::fromUtf8(mime->data(QStringLiteral("x-special/kde-copied-files")));
    for (const auto &line : raw.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
      const auto trimmed = line.trimmed();
      if (trimmed.startsWith(QLatin1String("/")))
        uris << QLatin1String("file://") + trimmed;
    }
  }

  QStringList paths;
  for (const auto &uri : uris) {
    const QUrl url(uri);
    if (!url.isLocalFile())
      continue;
    const auto path = url.toLocalFile();
    // 只处理真实存在的本地文件：远程 URL、纯文本路径都不算
    if (!QFileInfo::exists(path))
      continue;
    // 目录也可以：由传输层递归展开（空目录、嵌套结构都会保留）
    paths << path;
  }

  if (!paths.isEmpty()) {
    qInfo("clipboard: %d item(s) picked up, first=%s", int(paths.size()), qPrintable(paths.first()));
    Q_EMIT filesCopied(paths);
    return;
  }

  // 没识别出文件：把剪贴板实际提供的格式记下来，方便定位"复制了但没反应"
  static qint64 lastReported = 0;
  const auto now = QDateTime::currentMSecsSinceEpoch();
  if (now - lastReported > 3000) {
    lastReported = now;
    qInfo("clipboard: no file recognized, formats=[%s]", qPrintable(mime->formats().join(QLatin1Char(','))));
  }
}
