/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Kylin KVM Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/Theme.h"

#include <QApplication>
#include <QDebug>
#include <QFile>
#include <QFont>
#include <QFontDatabase>
#include <QPalette>
#include <QStyleFactory>

// gui 是 STATIC 库：.qrc 生成的注册代码若无人引用，链接器会把整个目标文件丢掉，
// 于是运行期找不到 :/theme/kylin.qss。必须在全局作用域显式初始化一次。
// 注意 Q_INIT_RESOURCE 只能在全局作用域调用（宏里声明的 extern 函数不能落在命名空间内）。
void kylinKvmInitThemeResource()
{
  Q_INIT_RESOURCE(theme);
}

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

  ::kylinKvmInitThemeResource();

  QFile qss(QStringLiteral(":/theme/kylin.qss"));
  if (qss.open(QIODevice::ReadOnly | QIODevice::Text)) {
    app->setStyleSheet(QString::fromUtf8(qss.readAll()));
  } else {
    // Theme 在 main 里执行得很早，此时 Log 单例尚未初始化，不能用 LOG_* 宏
    qWarning("主题样式表未找到，使用默认外观");
  }
}

} // namespace deskflow::gui
