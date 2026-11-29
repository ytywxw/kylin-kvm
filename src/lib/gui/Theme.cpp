/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Kylin KVM Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/Theme.h"

#include "base/Log.h"

#include <QApplication>
#include <QFile>
#include <QFont>
#include <QFontDatabase>
#include <QPalette>
#include <QStyleFactory>

namespace deskflow::gui {

namespace {
// 与 shared/ui/tokens.css 对齐的关键色值
constexpr auto kBg = 0xF4F6F9;
constexpr auto kSurface = 0xFFFFFF;
constexpr auto kSurface2 = 0xF7F9FB;
constexpr auto kText = 0x17212B;
constexpr auto kTextMuted = 0x4B5B6A;
constexpr auto kBorder = 0xD8E0E8;
constexpr auto kPrimary = 0x3C6485;
} // namespace

void Theme::apply(QApplication *app)
{
  if (app == nullptr) {
    return;
  }

  app->setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

  QPalette palette;
  palette.setColor(QPalette::Window, QColor(kBg));
  palette.setColor(QPalette::WindowText, QColor(kText));
  palette.setColor(QPalette::Base, QColor(kSurface));
  palette.setColor(QPalette::AlternateBase, QColor(kSurface2));
  palette.setColor(QPalette::Text, QColor(kText));
  palette.setColor(QPalette::Button, QColor(kSurface));
  palette.setColor(QPalette::ButtonText, QColor(kText));
  palette.setColor(QPalette::ToolTipBase, QColor(kSurface));
  palette.setColor(QPalette::ToolTipText, QColor(kText));
  palette.setColor(QPalette::Highlight, QColor(kPrimary));
  palette.setColor(QPalette::HighlightedText, QColor(Qt::white));
  palette.setColor(QPalette::Link, QColor(kPrimary));
  palette.setColor(QPalette::PlaceholderText, QColor(kTextMuted));
  palette.setColor(QPalette::Mid, QColor(kBorder));
  app->setPalette(palette);

  // 中文字体优先，逐级回退
  const QStringList families = {
      QStringLiteral("Noto Sans CJK SC"), QStringLiteral("Source Han Sans CN"),
      QStringLiteral("Noto Sans CJK"),    QStringLiteral("WenQuanYi Micro Hei"),
      QStringLiteral("DejaVu Sans"),
  };
  const auto available = QFontDatabase::families();
  for (const auto &family : families) {
    if (available.contains(family)) {
      QFont font(family);
      font.setPointSize(10);
      font.setHintingPreference(QFont::PreferFullHinting);
      app->setFont(font);
      break;
    }
  }

  QFile qss(QStringLiteral(":/theme/kylin.qss"));
  if (qss.open(QIODevice::ReadOnly | QIODevice::Text)) {
    app->setStyleSheet(QString::fromUtf8(qss.readAll()));
  } else {
    LOG_WARN("主题样式表未找到，使用默认外观");
  }
}

} // namespace deskflow::gui
