/*
 * Kylin KVM -- 一套键鼠跨屏控制多台电脑
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "ComputerSetupModel.h"
#include "config/ServerConfig.h"

#include <QDialog>

class QTimer;
#include <QHash>

namespace Ui {
class ScreenLayoutDialog;
}

/// @brief 屏幕布局：只有一个网格，本机在中心，其他电脑拖到想要的位置立即生效。
class ScreenLayoutDialog : public QDialog
{
  Q_OBJECT

public:
  explicit ScreenLayoutDialog(QWidget *parent, ServerConfig &config, const QHash<QString, QString> &knownIps = {});
  ~ScreenLayoutDialog() override;

Q_SIGNALS:
  /// @brief 布局发生变化（已写回配置并落盘），调用方据此重启 core。
  void layoutChanged();

protected:
  void done(int result) override;

private:
  void ensureServerComputer();
  void applyLayout();
  void saveLayout();
  void flushPendingSave();

  QTimer *m_saveTimer = nullptr;

  std::unique_ptr<Ui::ScreenLayoutDialog> ui;
  ServerConfig &m_serverConfig;
  ComputerSetupModel m_model;
};
