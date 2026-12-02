/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 - 2026 Chris Rizzitello <sithlord48@gmail.com>
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "LogWidget.h"

#include "KylinMenu.h"

#include "common/LogLevel.h"
#include <gui/Logger.h>
#include <gui/StyleUtils.h>

#include <QAction>
#include <QContextMenuEvent>
#include <QMenu>
#include <QPlainTextEdit>
#include <QRegularExpression>

#include <functional>
#include <QScrollBar>
#include <QVBoxLayout>
#include <QWheelEvent>

namespace {

/// @brief 日志文本视图：隐藏滚动条但保留滚轮，右键只提供「复制」。
class LogView : public QPlainTextEdit
{
public:
  explicit LogView(QWidget *parent) : QPlainTextEdit(parent)
  {
    setReadOnly(true);
    setMaximumBlockCount(10000);
    setLineWrapMode(QPlainTextEdit::NoWrap);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFrameShape(QFrame::NoFrame);
    setObjectName(QStringLiteral("logText"));
  }

  /// @brief 右键菜单的追加回调（用于插入「日志级别」子菜单）。
  std::function<void(KylinMenu *)> menuExtender;

protected:
  void wheelEvent(QWheelEvent *event) override
  {
    // Shift + 滚轮 → 横向滚动；普通滚轮 → 纵向滚动（滚动条隐藏但依然可用）
    if ((event->modifiers() & Qt::ShiftModifier) != 0) {
      const int delta = event->angleDelta().y() != 0 ? event->angleDelta().y() : event->angleDelta().x();
      auto *bar = horizontalScrollBar();
      bar->setValue(bar->value() - delta);
      event->accept();
      return;
    }
    QPlainTextEdit::wheelEvent(event);
  }

  void contextMenuEvent(QContextMenuEvent *event) override
  {
    KylinMenu menu(this);

    // 只有选中了文本才允许复制
    auto *copyAction = menu.addAction(tr("复制"));
    copyAction->setEnabled(textCursor().hasSelection());
    connect(copyAction, &QAction::triggered, this, &QPlainTextEdit::copy);

    // 顺序：复制 / 日志级别 / 回到底部 / 清空
    if (menuExtender) {
      menu.addSeparator();
      menuExtender(&menu);
    }

    menu.addSeparator();

    auto *bottomAction = menu.addAction(tr("回到底部"));
    connect(bottomAction, &QAction::triggered, this, [this] {
      verticalScrollBar()->setValue(verticalScrollBar()->maximum());
    });

    auto *clearAction = menu.addAction(tr("清空"));
    connect(clearAction, &QAction::triggered, this, &QPlainTextEdit::clear);

    menu.exec(event->globalPos());
  }
};

} // namespace

LogWidget::LogWidget(QWidget *parent) : QWidget{parent}, m_textLog{new LogView(this)}
{
  m_textLog->setFont(fixedFont());

  auto layout = new QVBoxLayout;
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);
  layout->addWidget(m_textLog);

  setLayout(layout);

  connect(deskflow::gui::Logger::instance(), &deskflow::gui::Logger::newLine, this, &LogWidget::appendLine);

  // 右键菜单末尾追加「日志级别」二级菜单
  auto *view = static_cast<LogView *>(m_textLog);
  view->menuExtender = [this](KylinMenu *menu) {
    auto *levelMenu = menu->addMenu(tr("日志级别"));

    static const QStringList levelNames = {
        tr("致命"), tr("错误"), tr("警告"), tr("信息"), tr("调试"), tr("详细"),
    };
    const auto options = ::LogLevel::logLevelOptions();

    for (int i = 0; i < options.size() && i < levelNames.size(); ++i) {
      auto *action = levelMenu->addAction(levelNames.at(i));
      action->setCheckable(true);
      action->setChecked(QString::compare(options.at(i), m_logLevel, Qt::CaseInsensitive) == 0);
      const auto level = options.at(i);
      connect(action, &QAction::triggered, this, [this, level] {
        m_logLevel = level;
        Q_EMIT logLevelChanged(level);
      });
    }
  };
}

void LogWidget::setLogLevel(const QString &level)
{
  m_logLevel = level;
}

void LogWidget::clear()
{
  m_textLog->clear();
}

void LogWidget::scrollToBottom()
{
  m_textLog->verticalScrollBar()->setValue(m_textLog->verticalScrollBar()->maximum());
}

void LogWidget::appendLine(const QString &msg)
{
  // 行内着色：时间戳灰、ERROR 红、WARNING 橙，其余用正文色
  static const auto kTimestamp = QRegularExpression(QStringLiteral("^\\[[^\\]]+\\]"));
  static const auto kLevel = QRegularExpression(QStringLiteral("^\\[[^\\]]+\\]\\s*([A-Z]+)"));

  QString color;

  const auto levelMatch = kLevel.match(msg);
  if (levelMatch.hasMatch()) {
    const auto level = levelMatch.captured(1);
    if (level == QLatin1String("ERROR") || level == QLatin1String("FATAL")) {
      color = QStringLiteral("#C0392B");
    } else if (level == QLatin1String("WARNING")) {
      color = QStringLiteral("#B9770E");
    } else if (level == QLatin1String("DEBUG") || level == QLatin1String("VERBOSE")) {
      color = QStringLiteral("#8A94A3");
    }
  }

  QString text = msg.toHtmlEscaped();
  const auto stampMatch = kTimestamp.match(msg);
  if (stampMatch.hasMatch()) {
    const auto stampText = stampMatch.captured(0);
    text = QStringLiteral(R"(<span style="color:#9AA5B4;">%1</span>%2)")
               .arg(stampText.toHtmlEscaped(), msg.mid(stampText.size()).toHtmlEscaped());
  }

  if (!color.isEmpty()) {
    text = QStringLiteral(R"(<span style="color:%1;">%2</span>)").arg(color, text);
  }

  m_textLog->appendHtml(text);
}
