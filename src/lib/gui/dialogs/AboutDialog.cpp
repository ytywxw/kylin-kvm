/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2024 Chris Rizzitello <sithlord48@gmail.com>
 * SPDX-FileCopyrightText: (C) 2012 - 2016 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2008 Volker Lanz <vl@fidra.de>
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "AboutDialog.h"

#include "widgets/TitleBar.h"

#include "common/Constants.h"
#include "common/VersionInfo.h"

#include <QApplication>
#include <QLabel>
#include <QVBoxLayout>

AboutDialog::AboutDialog(QWidget *parent) : QDialog(parent)
{
  // 参考系统「设置-关于」：图标 + 名称 + 版本 + 支持邮箱，不放大段版权文字
  setWindowTitle(tr("关于"));
  setWindowIcon(QApplication::windowIcon());
  setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
  setModal(true);
  setFixedWidth(380);

  auto *layout = new QVBoxLayout(this);
  layout->setContentsMargins(28, 30, 28, 30);
  layout->setSpacing(0);

  auto *icon = new QLabel(this);
  icon->setPixmap(QApplication::windowIcon().pixmap(QSize(88, 88)));
  icon->setAlignment(Qt::AlignHCenter);
  layout->addWidget(icon);
  layout->addSpacing(20);

  auto *name = new QLabel(QString::fromUtf8(kAppDisplayName), this);
  name->setAlignment(Qt::AlignHCenter);
  name->setStyleSheet(QStringLiteral("font-size:19px;font-weight:600;color:#1B222C;"));
  layout->addWidget(name);
  layout->addSpacing(14);

  // CMAKE 项目版本是四段（1.0.0.0），界面上只显示前三段
  const auto shortVersion = QString::fromUtf8(kVersion).section(QLatin1Char('.'), 0, 2);
  auto *version = new QLabel(tr("版本：%1").arg(shortVersion), this);
  version->setAlignment(Qt::AlignHCenter);
  version->setStyleSheet(QStringLiteral("font-size:13px;color:#5A6472;"));
  layout->addWidget(version);
  layout->addSpacing(10);

  auto *support = new QLabel(
      tr("服务与支持团队：<a href=\"mailto:ytywxw@163.com\">ytywxw@163.com</a>"), this
  );
  support->setAlignment(Qt::AlignHCenter);
  support->setTextFormat(Qt::RichText);
  support->setOpenExternalLinks(true);
  support->setStyleSheet(QStringLiteral("font-size:13px;color:#5A6472;"));
  layout->addWidget(support);

  layout->addStretch(1);

  if (auto *bar = TitleBar::attach(this, windowTitle()))
    bar->setMenuVisible(false);

  adjustSize();
}

AboutDialog::~AboutDialog() = default;
