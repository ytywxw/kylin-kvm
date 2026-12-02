/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 - 2026 Deskflow Developers
 * SPDX-FileCopyrightText: (C) 2012 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2008 Volker Lanz <vl@fidra.de>
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once
#include <QDialog>

class QTimer;

#include "gui/config/ServerConfig.h"

namespace Ui {
class SettingsDialog;
}

/// @brief 网络设置：没有确定/取消按钮，任何改动立即写回并生效。
class SettingsDialog : public QDialog
{
  Q_OBJECT

public:
  SettingsDialog(QWidget *parent, const ServerConfig &serverConfig);
  ~SettingsDialog() override;

Q_SIGNALS:
  void settingsChanged();

protected:
  void changeEvent(QEvent *e) override;
  bool eventFilter(QObject *obj, QEvent *event) override;

private:
  void initConnections() const;
  void loadFromConfig();
  void applyNow();
  void updateTlsControlsEnabled();

  std::unique_ptr<Ui::SettingsDialog> ui;
  const ServerConfig &m_serverConfig;
  QTimer *m_applyTimer = nullptr;
};
