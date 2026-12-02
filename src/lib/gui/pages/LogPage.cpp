/*
 * Kylin KVM -- 一套键鼠跨屏控制多台电脑
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "LogPage.h"
#include "widgets/LogWidget.h"

#include <QVBoxLayout>

LogPage::LogPage(QWidget *parent) : QWidget(parent), m_textLog{new LogWidget(this)}
{
  auto layout = new QVBoxLayout(this);
  layout->setContentsMargins(12, 12, 12, 8);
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
