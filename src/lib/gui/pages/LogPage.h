/*
 * Kylin KVM -- 一套键鼠跨屏控制多台电脑
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QWidget>

class LogWidget;
class QLabel;
class SearchWidget;

/// @brief 日志页：搜索框 + 日志文本，作为主窗口导航页使用。
class LogPage : public QWidget
{
  Q_OBJECT
public:
  explicit LogPage(QWidget *parent = nullptr);

  void appendLine(const QString &msg);

protected:
  void changeEvent(QEvent *e) override;

private:
  void updateText();

  LogWidget *m_textLog = nullptr;
  QLabel *m_lblTitle = nullptr;
  SearchWidget *m_searchWidget = nullptr;
};
