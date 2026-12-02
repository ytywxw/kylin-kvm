/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 - 2026 Chris Rizzitello <sithlord48@gmail.com>
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QObject>
#include <QString>
#include <QWidget>

class QPlainTextEdit;

class LogWidget : public QWidget
{
  Q_OBJECT
public:
  explicit LogWidget(QWidget *parent = nullptr);
  void appendLine(const QString &msg);
  void clear();
  void scrollToBottom();

  /// @brief 设置当前日志级别（用于右键菜单里的勾选状态）。
  void setLogLevel(const QString &level);

Q_SIGNALS:
  void logLevelChanged(const QString &level);

private:
  QPlainTextEdit *m_textLog = nullptr;
  QString m_logLevel;
};
