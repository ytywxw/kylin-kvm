/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 - 2026 Deskflow Developers
 * SPDX-FileCopyrightText: (C) 2012 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2008 Volker Lanz <vl@fidra.de>
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "SettingsDialog.h"

#include <QDir>
#include <QFile>
#include "ui_SettingsDialog.h"

#include "widgets/TitleBar.h"

#include "common/Settings.h"
#include "gui/TlsUtility.h"
#include "gui/core/NetworkMonitor.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QSpinBox>
#include <QTimer>

using namespace deskflow::gui;

SettingsDialog::SettingsDialog(QWidget *parent, const ServerConfig &serverConfig)
    : QDialog(parent),
      ui{std::make_unique<Ui::SettingsDialog>()},
      m_serverConfig(serverConfig),
      m_applyTimer{new QTimer(this)}
{
  ui->setupUi(this);

  // 和主界面同一套标题栏标准
  if (auto *bar = TitleBar::attach(this, windowTitle()))
    bar->setMenuVisible(false);

  // 连续改数值时不要每敲一下就重启一次 core
  m_applyTimer->setSingleShot(true);
  m_applyTimer->setInterval(400);
  connect(m_applyTimer, &QTimer::timeout, this, &SettingsDialog::settingsChanged);

  // 第 0 项固定是「自动」：空数据即表示由程序挑选网卡
  ui->comboInterface->addItem(tr("自动"), QString());

  const auto validAddresses = NetworkMonitor::validAddresses();
  for (const auto &address : validAddresses) {
    if (ui->comboInterface->findText(address) == -1) {
      ui->comboInterface->addItem(address, address);
    }
  }

  if (const auto interface = Settings::value(Settings::Core::Interface).toString();
      !interface.isEmpty() && ui->comboInterface->findData(interface) == -1) {
    ui->comboInterface->addItem(interface, interface);
  }

  loadFromConfig();

  ui->comboInterface->view()->installEventFilter(this);

  adjustSize();
}

SettingsDialog::~SettingsDialog() = default;

void SettingsDialog::changeEvent(QEvent *e)
{
  QDialog::changeEvent(e);
}

bool SettingsDialog::eventFilter(QObject *obj, QEvent *event)
{
  if (obj == ui->comboInterface->view() && event->type() == QEvent::Show) {
    const int current = ui->comboInterface->currentIndex();
    if (current >= 0) {
      auto *view = ui->comboInterface->view();
      view->setCurrentIndex(ui->comboInterface->model()->index(current, 0));
      view->scrollTo(view->currentIndex());
    }
    return false;
  }
  return QDialog::eventFilter(obj, event);
}

void SettingsDialog::initConnections() const
{
  // 没有保存按钮：任何改动立即写回
  connect(ui->sbPort, &QSpinBox::valueChanged, this, &SettingsDialog::applyNow);
  connect(ui->sbTransferPort, &QSpinBox::valueChanged, this, &SettingsDialog::applyNow);
  connect(ui->comboInterface, &QComboBox::currentIndexChanged, this, &SettingsDialog::applyNow);
  connect(ui->cbAutoStart, &QCheckBox::toggled, this, &SettingsDialog::applyNow);
}

void SettingsDialog::loadFromConfig()
{
  QSignalBlocker portBlocker(ui->sbPort);
  QSignalBlocker transferPortBlocker(ui->sbTransferPort);
  QSignalBlocker interfaceBlocker(ui->comboInterface);
  QSignalBlocker autoStartBlocker(ui->cbAutoStart);

  ui->sbPort->setValue(Settings::value(Settings::Core::Port).toInt());
  const auto transferPort = Settings::value(Settings::Core::TransferPort).toInt();
  ui->sbTransferPort->setValue(transferPort > 0 ? transferPort : 24801);

  const auto interface = Settings::value(Settings::Core::Interface).toString();
  const int interfaceIndex = ui->comboInterface->findData(interface);
  ui->comboInterface->setCurrentIndex(interfaceIndex < 0 ? 0 : interfaceIndex);

  // 默认开启：读不到配置时当作勾选（包里本来就装了 /etc/xdg 自启项）
  const auto autoStartValue = Settings::value(Settings::Core::AutoStart);
  ui->cbAutoStart->setChecked(autoStartValue.isValid() ? autoStartValue.toBool() : true);

  initConnections();
}

/// @brief 开机自启：系统级条目在 /etc/xdg/autostart，用户要关就在
///        ~/.config/autostart 里放一个 Hidden=true 的覆盖项（XDG 标准做法）
static void applyAutoStart(bool enabled)
{
  const auto dir = QDir(QDir::homePath()).filePath(QStringLiteral(".config/autostart"));
  const auto path = QDir(dir).filePath(QStringLiteral("kylin-kvm.desktop"));

  if (enabled) {
    if (QFile::exists(path))
      QFile::remove(path);
    return;
  }

  QDir().mkpath(dir);
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    return;
  file.write("[Desktop Entry]\n"
             "Type=Application\n"
             "Name=麒麟跨屏键鼠\n"
             "Exec=/opt/kylin-kvm/bin/kylin-kvm --tray\n"
             "X-GNOME-Autostart-enabled=false\n"
             "Hidden=true\n");
  file.close();
}

void SettingsDialog::applyNow()
{
  Settings::setValue(Settings::Core::Port, ui->sbPort->value());
  Settings::setValue(Settings::Core::TransferPort, ui->sbTransferPort->value());
  Settings::setValue(Settings::Core::Interface, ui->comboInterface->currentData());
  Settings::setValue(Settings::Core::AutoStart, ui->cbAutoStart->isChecked());
  applyAutoStart(ui->cbAutoStart->isChecked());
  Settings::save();

  m_applyTimer->start();
}

