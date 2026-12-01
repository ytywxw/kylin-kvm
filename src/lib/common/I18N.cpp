/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Chris Rizzitello <sithlord48@gmail.com>
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "I18N.h"

// 产品只发中文包：不再加载任何 .qm 翻译文件，界面文案直接以中文写在源码/界面文件里。
// 保留这个类只是为了兼容既有调用点（例如启动日志里打印当前语言）。

I18N *I18N::instance()
{
  static I18N m;
  return &m;
}

I18N::I18N(QObject *parent) : QObject{parent} { }

QStringList I18N::detectedLanguages()
{
  return {QStringLiteral("zh_CN")};
}

QString I18N::nativeTo639Name(QString)
{
  return QStringLiteral("zh_CN");
}

QString I18N::toNativeName(QString)
{
  return QStringLiteral("简体中文");
}

QString I18N::currentLanguage()
{
  return QStringLiteral("zh_CN");
}

void I18N::setLanguage(const QString &)
{
  // 单语言，忽略切换
}

void I18N::reDetectLanguages() { }

