/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QWidget>

class QLabel;

/**
 * @brief 自绘标题栏。
 *
 * 系统窗口装饰（Ukui-classic / Aurorae）既不画应用图标，也没法往里塞自定义按钮，
 * 所以主窗口改成无边框 + 自绘标题栏：左侧应用图标与标题，右侧「三道杠 / 最小化 /
 * 最大化 / 关闭」。三道杠里的菜单是「设置 / 关于 / 退出」。
 */
class TitleBar : public QWidget
{
  Q_OBJECT

public:
  explicit TitleBar(QWidget *parent = nullptr);

  void setTitle(const QString &title);

Q_SIGNALS:
  void settingsRequested();
  void aboutRequested();
  void quitRequested();

protected:
  void mousePressEvent(QMouseEvent *event) override;
  void mouseDoubleClickEvent(QMouseEvent *event) override;
  void paintEvent(QPaintEvent *event) override;
  bool eventFilter(QObject *obj, QEvent *event) override;

private:
  void updateMaximizeButton();

  QLabel *m_icon = nullptr;
  QLabel *m_title = nullptr;
  QWidget *m_btnMenu = nullptr;
  QWidget *m_btnMinimize = nullptr;
  QWidget *m_btnMaximize = nullptr;
  QWidget *m_btnClose = nullptr;
};
