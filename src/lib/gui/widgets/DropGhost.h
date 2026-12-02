/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QIcon>
#include <QStringList>
#include <QWidget>

class QTimer;

/**
 * @brief 被控机上跟随指针的「拖拽提示」。
 *
 * 真正跨主机的系统拖拽做不到（X11 的 XDND 不能跨 X server），
 * 所以这里画一个假的拖拽影子：文件名 + 文件图标 + 松开提示，
 * 位置跟着本机指针走，但不接收鼠标事件。
 */
class DropGhost : public QWidget
{
  Q_OBJECT

public:
  explicit DropGhost(QWidget *parent = nullptr);

  void showFiles(const QStringList &names, qint64 totalBytes);
  void hideGhost();

protected:
  void paintEvent(QPaintEvent *event) override;

private:
  void followCursor();

  QStringList m_names;
  QString m_title;
  QString m_subtitle;
  QIcon m_icon;
  QString m_extension;
  QTimer *m_followTimer = nullptr;
  QTimer *m_expireTimer = nullptr;
};
