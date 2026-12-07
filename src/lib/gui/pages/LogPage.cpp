/*
 * Kylin KVM -- 一套键鼠跨屏控制多台电脑
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "LogPage.h"
#include "widgets/LogWidget.h"

#include <QVBoxLayout>

LogPage::LogPage(QWidget *parent) : QWidget(parent), m_textLog{new LogWidget(this)}
{
  // 卡片（含标题）在 MainWindow.ui 的 logCard 里，这里只放文本，
  // 不要再套一层边框，否则会变成"卡片套卡片"、标题被挤到边框外。
  auto layout = new QVBoxLayout(this);
  layout->setContentsMargins(14, 6, 14, 10);
  layout->setSpacing(0);
  layout->addWidget(m_textLog, 1);

  connect(m_textLog, &LogWidget::logLevelChanged, this, &LogPage::logLevelChanged);
}

void LogPage::setLogLevel(const QString &level)
{
  m_textLog->setLogLevel(level);
}

void LogPage::appendLine(const QString &msg)
{
  m_textLog->appendLine(msg);
}

void LogPage::clear()
{
  m_textLog->clear();
}

void LogPage::scrollToBottom()
{
  m_textLog->scrollToBottom();
}
