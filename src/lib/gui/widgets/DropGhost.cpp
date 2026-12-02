/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "DropGhost.h"

#include <QCursor>
#include <QGuiApplication>
#include <QFileInfo>
#include <QFontMetrics>
#include <QMimeDatabase>
#include <QPainter>
#include <QScreen>
#include <QTimer>

namespace {
constexpr int kWidth = 300;
constexpr int kHeight = 86;
constexpr int kIconSize = 40;

QString formatSize(qint64 bytes)
{
  if (bytes < 1024)
    return QStringLiteral("%1 B").arg(bytes);
  if (bytes < 1024 * 1024)
    return QStringLiteral("%1 KB").arg(bytes / 1024);
  if (bytes < 1024LL * 1024 * 1024)
    return QStringLiteral("%1 MB").arg(double(bytes) / (1024 * 1024), 0, 'f', 1);
  return QStringLiteral("%1 GB").arg(double(bytes) / (1024LL * 1024 * 1024), 0, 'f', 1);
}

QIcon iconForFile(const QString &name)
{
  const auto mime = QMimeDatabase().mimeTypeForFile(name, QMimeDatabase::MatchExtension);
  auto icon = QIcon::fromTheme(mime.iconName());
  if (icon.isNull())
    icon = QIcon::fromTheme(QStringLiteral("text-x-generic"));
  return icon;
}
} // namespace

DropGhost::DropGhost(QWidget *parent) : QWidget(parent)
{
  setWindowFlags(
      Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowTransparentForInput |
      Qt::NoDropShadowWindowHint
  );
  setAttribute(Qt::WA_TranslucentBackground, true);
  setAttribute(Qt::WA_ShowWithoutActivating, true);
  setAttribute(Qt::WA_TransparentForMouseEvents, true);
  setFixedSize(kWidth, kHeight);

  m_followTimer = new QTimer(this);
  m_followTimer->setInterval(16);
  connect(m_followTimer, &QTimer::timeout, this, &DropGhost::followCursor);

  // 对端掉线时不会有 cancel，兜底 30 秒自动收起，避免影子一直挂在屏幕上
  m_expireTimer = new QTimer(this);
  m_expireTimer->setSingleShot(true);
  m_expireTimer->setInterval(30000);
  connect(m_expireTimer, &QTimer::timeout, this, &DropGhost::hideGhost);
}

void DropGhost::showFiles(const QStringList &names, qint64 totalBytes)
{
  m_names = names;
  if (names.size() == 1) {
    m_title = names.first();
    m_subtitle = tr("%1 · 松开即复制到桌面").arg(formatSize(totalBytes));
    m_icon = iconForFile(names.first());
    m_extension = QFileInfo(names.first()).suffix().toUpper();
  } else {
    m_title = tr("%1 个文件").arg(names.size());
    m_subtitle = tr("共 %1 · 松开即复制到桌面").arg(formatSize(totalBytes));
    m_icon = iconForFile(names.value(0));
  }

  followCursor();
  show();
  raise();
  m_followTimer->start();
  m_expireTimer->start();
}

void DropGhost::hideGhost()
{
  m_followTimer->stop();
  m_expireTimer->stop();
  hide();
}

void DropGhost::followCursor()
{
  const auto pos = QCursor::pos();
  QPoint target = pos + QPoint(18, 18);

  // 贴边时不要把影子推出屏幕
  if (auto *screen = QGuiApplication::screenAt(pos)) {
    const auto area = screen->availableGeometry();
    if (target.x() + width() > area.right())
      target.setX(area.right() - width());
    if (target.y() + height() > area.bottom())
      target.setY(area.bottom() - height());
  }
  move(target);
}

void DropGhost::paintEvent(QPaintEvent *)
{
  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, true);

  const QRectF card = QRectF(rect()).adjusted(1, 1, -1, -1);

  // 白卡片 + 浅阴影
  painter.setPen(Qt::NoPen);
  painter.setBrush(QColor(15, 23, 42, 26));
  painter.drawRoundedRect(card.translated(0, 2), 12, 12);
  painter.setBrush(QColor(Qt::white));
  painter.setPen(QPen(QColor(QStringLiteral("#E1E6EE")), 1));
  painter.drawRoundedRect(card, 12, 12);

  const QRect iconRect(14, (height() - kIconSize) / 2, kIconSize, kIconSize);
  if (m_icon.isNull()) {
    // 图标主题里找不到时用「扩展名方块」兜底，别留一块空白
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(QStringLiteral("#EDF2F9")));
    painter.drawRoundedRect(iconRect, 8, 8);
    QFont extFont = font();
    extFont.setPixelSize(10);
    extFont.setBold(true);
    painter.setFont(extFont);
    painter.setPen(QColor(QStringLiteral("#51607A")));
    auto ext = m_extension.left(3);
    painter.drawText(iconRect, Qt::AlignCenter, ext.isEmpty() ? QStringLiteral("?") : ext);
  } else {
    m_icon.paint(&painter, iconRect);
  }

  const int textLeft = iconRect.right() + 12;
  const int textWidth = width() - textLeft - 16;

  QFont titleFont = font();
  titleFont.setPixelSize(13);
  titleFont.setBold(true);
  painter.setFont(titleFont);
  painter.setPen(QColor(QStringLiteral("#1B222C")));
  const QFontMetrics titleMetrics(titleFont);
  painter.drawText(
      QRect(textLeft, 22, textWidth, 20), Qt::AlignLeft | Qt::AlignVCenter,
      titleMetrics.elidedText(m_title, Qt::ElideMiddle, textWidth)
  );

  QFont subFont = font();
  subFont.setPixelSize(12);
  painter.setFont(subFont);
  painter.setPen(QColor(QStringLiteral("#6B7684")));
  const QFontMetrics subMetrics(subFont);
  painter.drawText(
      QRect(textLeft, 44, textWidth, 20), Qt::AlignLeft | Qt::AlignVCenter,
      subMetrics.elidedText(m_subtitle, Qt::ElideMiddle, textWidth)
  );
}
