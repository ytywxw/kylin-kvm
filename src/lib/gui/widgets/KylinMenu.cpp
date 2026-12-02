/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "KylinMenu.h"

namespace {
void polishPopup(QMenu *menu)
{
  // 让圆角外面真正透明（否则会露出一块方形白底）
  menu->setAttribute(Qt::WA_TranslucentBackground, true);
  menu->setWindowFlag(Qt::FramelessWindowHint, true);
  menu->setWindowFlag(Qt::NoDropShadowWindowHint, true);
}
} // namespace

KylinMenu::KylinMenu(QWidget *parent) : QMenu(parent)
{
  polishPopup(this);
}

KylinMenu::KylinMenu(const QString &title, QWidget *parent) : QMenu(title, parent)
{
  polishPopup(this);
}

QMenu *KylinMenu::addMenu(const QString &title)
{
  auto *sub = new KylinMenu(title, this);
  QMenu::addMenu(sub);
  return sub;
}
