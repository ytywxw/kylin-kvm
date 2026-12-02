/*
 * Kylin KVM -- 一套键鼠跨屏控制多台电脑
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QWidget>

class LogWidget;

/// @brief 日志区：只有日志文本，标题与搜索框已去掉。
class LogPage : public QWidget
{
  Q_OBJECT
public:
  explicit LogPage(QWidget *parent = nullptr);

  void appendLine(const QString &msg);
  void clear();
  void scrollToBottom();
  void setLogLevel(const QString &level);

Q_SIGNALS:
  void logLevelChanged(const QString &level);

private:
  LogWidget *m_textLog = nullptr;
};
