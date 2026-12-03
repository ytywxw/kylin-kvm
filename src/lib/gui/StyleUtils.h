/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2024 Synergy App Ltd
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QDir>
#include <QFileInfoList>
#include <QFontDatabase>
#include <QIcon>
#include <QEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QWidget>
#include <QStyleHints>

#include "common/Constants.h"

namespace deskflow::gui {

/**
 * @brief Detects dark mode in a universal manner (all Qt versions).
 * Until better platform support is added, it's more reliable to use the old way (compare text and window lightness),
 * because the newer versions in Qt 6.5+ are not always correct and some return `UnknownScheme`.
 * https://www.qt.io/blog/dark-mode-on-windows-11-with-qt-6.5
 */
inline bool isDarkMode()
{
  const QPalette defaultPalette;
  const auto text = defaultPalette.color(QPalette::WindowText);
  const auto window = defaultPalette.color(QPalette::Window);
  return text.lightness() > window.lightness();
}
/**
 * @brief get a string for the iconMode
 * @returns "dark" or "light"
 */
inline QString iconMode()
{
  return isDarkMode() ? QStringLiteral("dark") : QStringLiteral("light");
}

inline void updateIconTheme()
{
  // Sets the fallback icon path and fallback theme
  const auto themeName = QStringLiteral("%1-%2").arg(kAppId, iconMode());
  if (QIcon::themeName().isEmpty() || QIcon::themeName().startsWith(kAppId))
    QIcon::setThemeName(themeName);
  else
    QIcon::setFallbackThemeName(themeName);
  QIcon::setFallbackSearchPaths({QStringLiteral(":/icons/%1").arg(themeName)});
}

/**
 * @brief 窗口底色：一张铺满窗口的圆角白卡，窗口本身透明。
 *
 * 直接给窗口写 QSS 的 border-radius 没用（窗口自己没有背景绘制），
 * 在窗口里垫一层透明穿透的子控件来画圆角最稳。
 */
class RoundedWindowBackground : public QWidget
{
public:
  RoundedWindowBackground(QWidget *parent, int radius) : QWidget(parent), m_radius(radius)
  {
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setGeometry(parent->rect());
    parent->installEventFilter(this);
  }

protected:
  void paintEvent(QPaintEvent *) override
  {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    painter.setPen(QPen(QColor(QStringLiteral("#E6E9EF")), 1));
    painter.setBrush(QColor(Qt::white));
    painter.drawRoundedRect(box, m_radius, m_radius);
  }

  bool eventFilter(QObject *watched, QEvent *event) override
  {
    if (watched == parentWidget() && event->type() == QEvent::Resize) {
      setGeometry(parentWidget()->rect());
      lower();
    }
    return false;
  }

private:
  int m_radius;
};

/**
 * @brief 用窗口遮罩把四角裁圆。
 *
 * 只靠样式表 + 透明背景，QDialog 自己的白底仍然会画成方块；
 * 遮罩是最后一道保险，无论 compositor 在不在都能裁出圆角。
 */
class WindowRounder : public QObject
{
public:
  WindowRounder(QWidget *window, int radius) : QObject(window), m_window(window), m_radius(radius)
  {
    m_window->installEventFilter(this);
    apply();
  }

protected:
  bool eventFilter(QObject *watched, QEvent *event) override
  {
    if (watched == m_window && (event->type() == QEvent::Resize || event->type() == QEvent::Show))
      apply();
    return false;
  }

private:
  void apply()
  {
    QPainterPath path;
    path.addRoundedRect(QRectF(m_window->rect()), m_radius, m_radius);
    m_window->setMask(QRegion(path.toFillPolygon().toPolygon()));
  }

  QWidget *m_window;
  int m_radius;
};

/**
 * @brief 给无边框窗口加圆角（弧度与卡片一致，默认 12px）。
 */
inline void applyRoundedWindow(QWidget *window, int radius = 12)
{
  if (!window)
    return;

  window->setAttribute(Qt::WA_TranslucentBackground, true);
  window->setAutoFillBackground(false);

  // 全局 QSS 给 QDialog/QMainWindow 铺了不透明白底，会盖住圆角，
  // 这里用窗口级样式表把它改透明，白底交给下面的圆角控件画
  const auto className = QString::fromLatin1(window->metaObject()->className());
  window->setStyleSheet(QStringLiteral("%1 { background: transparent; border: none; }").arg(className));

  if (window->findChild<QWidget *>(QStringLiteral("kylinWindowBackground"), Qt::FindDirectChildrenOnly))
    return;

  auto *background = new RoundedWindowBackground(window, radius);
  background->setObjectName(QStringLiteral("kylinWindowBackground"));
  background->show();
  background->lower();

  new WindowRounder(window, radius);
}

} // namespace deskflow::gui

inline QFont fixedFont()
{
#if defined(Q_OS_WIN)
  QFont f({"Hack", "Liberation Mono", "Monospace", "Andale Mono"});
  f.setStyleHint(QFont::Monospace);
#else
  QFont f = QFontDatabase::systemFont(QFontDatabase::FixedFont);
#endif

#if defined(Q_OS_MACOS)
  f.setPointSize(12);
#endif
  return f;
}
