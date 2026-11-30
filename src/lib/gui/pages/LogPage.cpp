/*
 * Kylin KVM -- 一套键鼠跨屏控制多台电脑
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "LogPage.h"
#include "widgets/LogWidget.h"
#include "widgets/SearchWidget.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

LogPage::LogPage(QWidget *parent)
    : QWidget(parent),
      m_textLog{new LogWidget(this)},
      m_lblTitle{new QLabel(tr("Log"), this)},
      m_searchWidget{new SearchWidget(this)}
{
  connect(m_searchWidget, &SearchWidget::findNext, m_textLog, &LogWidget::findNext);
  connect(m_searchWidget, &SearchWidget::findPrevious, m_textLog, &LogWidget::findPrevious);

  auto header = new QWidget(this);
  auto headerLayout = new QHBoxLayout(header);
  headerLayout->setContentsMargins(0, 0, 0, 0);
  headerLayout->addWidget(m_lblTitle, Qt::AlignLeft | Qt::AlignVCenter);
  headerLayout->addSpacerItem(new QSpacerItem(0, 0, QSizePolicy::Expanding, QSizePolicy::Fixed));
  headerLayout->addWidget(m_searchWidget, Qt::AlignRight | Qt::AlignVCenter);

  auto layout = new QVBoxLayout(this);
  layout->setContentsMargins(16, 16, 16, 16);
  layout->setSpacing(8);
  layout->addWidget(header);
  layout->addWidget(m_textLog, 1);
}

void LogPage::appendLine(const QString &msg)
{
  m_textLog->appendLine(msg);
}

void LogPage::changeEvent(QEvent *e)
{
  QWidget::changeEvent(e);
  if (e->type() == QEvent::LanguageChange)
    updateText();
}

void LogPage::updateText()
{
  m_lblTitle->setText(tr("Log"));
  m_searchWidget->setToolTip(tr("Search the log"));
}
