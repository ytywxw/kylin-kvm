/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 - 2026 Chris Rizzitello <sithlord48@gmail.com>
 * SPDX-FileCopyrightText: (C) 2012 - 2016 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2008 Volker Lanz <vl@fidra.de>
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "ComputerSetupModel.h"
#include "common/NetworkProtocol.h"
#include "config/ServerConfig.h"

#include <QDialog>

class SettingsDialogButtonBox;
class QItemSelection;

namespace Ui {
class ServerConfigDialog;
}

class ServerConfigDialog : public QDialog
{
  Q_OBJECT

public:
  ServerConfigDialog(QWidget *parent, ServerConfig &config);
  ~ServerConfigDialog() override;

  /// @brief 以“页面”方式嵌入主窗口：保存后不关闭，改发 configSaved()。
  void setEmbedded(bool embedded);
  void setCurrentTab(int index);

  bool addClient(const QString &clientName);
  void message(const QString &message)
  {
    m_message = message;
  }

Q_SIGNALS:
  void configSaved();

protected:
  void onComputerRemoved();
  void addClient();
  bool addComputer(const QString &clientName, bool doSilent);

  void addHotkey();
  void editHotkey();
  void removeHotkey();
  void listHotkeysSelectionChanged(const QItemSelection &selected, [[maybe_unused]] const QItemSelection &deselected);

  void addAction();
  void editAction();
  void removeAction();
  void listActionsSelectionChanged(const QItemSelection &selected, [[maybe_unused]] const QItemSelection &deselected);


  void toggleSwitchDelay(bool enable);
  void setSwitchDelay(int delay);

  void toggleDefaultLockToComputerState(bool state);
  void toggleLockToComputer(bool disabled);

  void toggleClipboard(bool enabled);

  void toggleHeartbeat(bool enabled);
  void setHeartbeat(int rate);



  ServerConfig &serverConfig()
  {
    return m_serverConfig;
  }
  void setOriginalServerConfig(const ServerConfig &s)
  {
    m_originalServerConfig = s;
  }
  ComputerSetupModel &model()
  {
    return m_computerSetupModel;
  }

private:
  void save();
  void saveSettings();
  void cancel();
  void loadFromConfig();
  void resetFromSettings();
  void refreshControls();
  void initConnections() const;
  void updateControls() const;
  void restoreFromDefaults();
  bool isGeneralConfigModified() const;
  bool isGeneralConfigDefault() const;
  void setButtonBoxEnabledButtons() const;
  std::unique_ptr<Ui::ServerConfigDialog> ui;
  QString m_message = "";
  int m_columns;
  int m_rows;
  ServerConfig &m_originalServerConfig;
  NetworkProtocol m_protocol;
  bool m_enableClipboard;
  bool m_enableHeartbeat;
  int m_heartbeatRate;
  int m_switchDelay;
  int m_switchDoubleTap;
  uint m_clipboardSize;
  bool m_relativeMouseMoves;
  bool m_enableSwitchDelay;
  bool m_enableSwitchDoubleTap;
  bool m_win32keepForeground;
  bool m_disableLockToComputer;
  bool m_defaultLockToComputerState;
  ServerConfig m_serverConfig;
  bool m_embedded = false;
  ComputerSetupModel m_computerSetupModel;
  SettingsDialogButtonBox *m_buttonBox = nullptr;
};
