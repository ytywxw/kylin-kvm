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

  /// @brief 把标题栏挂到任意窗口（弹窗）上：无边框 + 顶部内嵌标题栏。
  static TitleBar *attach(QWidget *window, const QString &title);

  void setTitle(const QString &title);

  /// @brief 弹窗不需要「设置/关于/退出」，可以只留窗口按钮。
  void setMenuVisible(bool visible);

  /// @brief 弹窗没有最大化的意义，可以只留关闭按钮。
  void setMinMaxVisible(bool visible);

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

  bool m_overlay = false;
  QLabel *m_icon = nullptr;
  QLabel *m_title = nullptr;
  QWidget *m_btnMenu = nullptr;
  QWidget *m_btnMinimize = nullptr;
  QWidget *m_btnMaximize = nullptr;
  QWidget *m_btnClose = nullptr;
};
