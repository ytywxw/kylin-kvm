/*
 * Kylin KVM -- 一套键鼠跨屏控制多台电脑
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "ScreenLayoutDialog.h"
#include "ui_ScreenLayoutDialog.h"

#include "widgets/TitleBar.h"

#include "common/Settings.h"

#include <QStringList>
#include <QTimer>

ScreenLayoutDialog::ScreenLayoutDialog(
    QWidget *parent, ServerConfig &config, const QHash<QString, QString> &knownIps
)
    : QDialog(parent),
      ui{std::make_unique<Ui::ScreenLayoutDialog>()},
      m_serverConfig(config),
      m_model(
          config.computers(), Settings::value(Settings::Server::GridWidth).toInt(),
          Settings::value(Settings::Server::GridHeight).toInt()
      )
{
  ui->setupUi(this);

  if (auto *bar = TitleBar::attach(this, windowTitle()))
    bar->setMenuVisible(false);

  ensureServerComputer();
  m_model.setKnownIps(knownIps);
  ui->computerSetupView->setModel(&m_model);

  // 拖动是连续事件，攒一下再存：300ms 内没有新动作才算一次改动。
  // 存盘 + 重启 core 都在这个节流窗口之后发生，拖动过程里不会被打断。
  m_saveTimer = new QTimer(this);
  m_saveTimer->setSingleShot(true);
  m_saveTimer->setInterval(300);
  connect(m_saveTimer, &QTimer::timeout, this, &ScreenLayoutDialog::applyLayout);

  // 互换位置后立即写回配置，不需要"确定"按钮
  connect(&m_model, &ComputerSetupModel::computersChanged, m_saveTimer, qOverload<>(&QTimer::start));
}

ScreenLayoutDialog::~ScreenLayoutDialog() = default;

void ScreenLayoutDialog::flushPendingSave()
{
  // 拖完马上关窗口：还在节流窗口里就直接落盘，避免丢布局
  if (m_saveTimer && m_saveTimer->isActive()) {
    m_saveTimer->stop();
    applyLayout();
  }
}

void ScreenLayoutDialog::done(int result)
{
  flushPendingSave();
  QDialog::done(result);
}

void ScreenLayoutDialog::ensureServerComputer()
{
  auto &computers = m_serverConfig.computers();
  const auto serverName = m_serverConfig.getServerName();

  auto server = std::ranges::find_if(computers, [&serverName](const Computer &computer) {
    return computer.name() == serverName;
  });

  if (server == computers.end()) {
    // 本机固定在网格中心
    Computer serverComputer(serverName);
    serverComputer.markAsServer();
    m_model.computer(m_model.columnCount() / 2, m_model.rowCount() / 2) = serverComputer;
  } else {
    server->markAsServer();
  }
}

void ScreenLayoutDialog::applyLayout()
{
  if (m_model.m_computers.isEmpty())
    return;
  saveLayout();
}

void ScreenLayoutDialog::saveLayout()
{
  // 逐台写回 computer_<name> 分组，relay 到配置文件
  QStringList computerNames;
  for (const auto &computer : std::as_const(m_model.m_computers)) {
    const auto name = computer.name();
    if (name.isEmpty()) {
      continue;
    }
    computerNames.append(QStringLiteral("computer_%1").arg(name));
    Settings::setValue(Settings::Computer::Aliases.arg(name), computer.aliases());
    Settings::setValue(Settings::Computer::Name.arg(name), name);
  }

  m_serverConfig.commit();
  Settings::removeUnknownComputers(computerNames);
  Settings::save();

  Q_EMIT layoutChanged();
}
