/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QMenu>

/**
 * @brief 圆角菜单。
 *
 * 普通 QMenu 的弹出窗口有不透明底色，QSS 里的圆角只画在里面，
 * 四个角会露出方形的白底（截图里那条"直角边"）。给弹出窗口开
 * WA_TranslucentBackground 后，圆角外才是真正透明的。
 */
class KylinMenu : public QMenu
{
  Q_OBJECT

public:
  explicit KylinMenu(QWidget *parent = nullptr);
  explicit KylinMenu(const QString &title, QWidget *parent = nullptr);

  /// @brief 子菜单同样要是圆角菜单，否则二级菜单又会出现方角。
  QMenu *addMenu(const QString &title);
};
