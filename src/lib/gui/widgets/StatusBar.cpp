/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 - 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "StatusBar.h"
#include "common/Constants.h"
#include "common/Settings.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStyle>
#include <QTimer>

namespace {
QString statusDotColor(const QString &state)
{
  if (state == QStringLiteral("running"))
    return QStringLiteral("#22C55E");
  if (state == QStringLiteral("warn"))
    return QStringLiteral("#F59E0B");
  if (state == QStringLiteral("error"))
    return QStringLiteral("#EF4444");
  return QStringLiteral("#B6BDC9");
}
} // namespace

StatusBar::StatusBar(QWidget *parent)
    : QStatusBar{parent},
      m_btnFingerprint{new QPushButton(this)},
      m_dot{new QLabel(this)},
      m_lblStatus{new QLabel(this)},
      m_retryTimer{new QTimer(this)}
{
  static const auto btnHeight = height() - 2;
  static const auto btnSize = QSize(btnHeight, btnHeight);

  m_btnFingerprint->setFlat(true);
  m_btnFingerprint->setIcon(QIcon::fromTheme(QStringLiteral("fingerprint")));
  m_btnFingerprint->setFixedSize(btnSize);
  m_btnFingerprint->setVisible(false);
  insertPermanentWidget(0, m_btnFingerprint);
  connect(m_btnFingerprint, &QPushButton::clicked, this, &StatusBar::requestShowMyFingerprints);

  // 圆点独立成控件：尺寸和垂直居中都能精确控制，不受字体基线影响
  m_dot->setFixedSize(6, 6);
  m_dot->setStyleSheet(QStringLiteral("background:%1;border-radius:3px;").arg(statusDotColor(QStringLiteral("idle"))));
  m_lblStatus->setText(tr("未运行"));

  auto *statusBox = new QWidget(this);
  auto *statusLayout = new QHBoxLayout(statusBox);
  statusLayout->setContentsMargins(0, 0, 0, 0);
  statusLayout->setSpacing(6);
  statusLayout->addWidget(m_dot, 0, Qt::AlignVCenter);
  statusLayout->addWidget(m_lblStatus, 0, Qt::AlignVCenter);
  statusLayout->addStretch(1);
  insertPermanentWidget(1, statusBox, 1);

  m_retryTimer->setInterval(1000);
  m_retryTimer->setSingleShot(false);
  connect(m_retryTimer, &QTimer::timeout, this, &StatusBar::updateTimerLabel);

  updateText();
  adjustSize();
}

void StatusBar::setState(const QString &state)
{
  if (m_lblStatus->property("state").toString() == state)
    return;
  m_lblStatus->setProperty("state", state);
  m_lblStatus->style()->unpolish(m_lblStatus);
  m_lblStatus->style()->polish(m_lblStatus);
}

void StatusBar::setStatus(ConnectionState connectionState, ProcessState processState, bool isServer)
{
  if (m_retryTimer->isActive())
    m_retryTimer->stop();

  switch (processState) {
    using enum ProcessState;
    case Starting:
      m_connectionInterval = -1;
      setText(tr("正在启动…"), QStringLiteral("warn"));
      break;

    case RetryPending:
      m_connectionInterval = -1;
      setText(tr("等待重连…"), QStringLiteral("warn"));
      break;

    case Stopping:
      m_connectionInterval = -1;
      setText(tr("正在停止…"), QStringLiteral("warn"));
      break;

    case Stopped:
      m_connectionInterval = -1;
      setText(tr("未运行"), QStringLiteral("idle"));
      break;

    case Started: {
      switch (connectionState) {
        using enum ConnectionState;

        case Listening:
          if (isServer) {
            setText(tr("等待客户端接入"), QStringLiteral("running"));
          }
          break;

        case Connecting:
          updateTimerLabel();
          if (Settings::value(Settings::Client::DynamicConnectionRetry).toBool())
            m_retryTimer->start();
          break;

        case Connected:
          m_connectionInterval = -1;
          if (isServer) {
            setText(tr("已连接"), QStringLiteral("running"));
          } else {
            setText(
                tr("已连接到 %1").arg(Settings::value(Settings::Client::RemoteHost).toString()),
                QStringLiteral("running")
            );
          }
          break;

        case Disconnected:
          m_connectionInterval = -1;
          setText(tr("连接已断开"), QStringLiteral("error"));
          break;
      }
      break;
    }
  }
}

void StatusBar::setServerClients(const QStringList &clients)
{
  static const auto comma = QStringLiteral(", ");
  static const auto newLine = QStringLiteral("\n");

  if (clients.isEmpty()) {
    setText(tr("等待客户端接入"), QStringLiteral("running"));
    m_lblStatus->setToolTip(QString());
    return;
  }

  setText(tr("已连接：%1").arg(clients.join(comma)), QStringLiteral("running"));
  m_lblStatus->setToolTip(clients.size() > 1 ? tr("客户端：\n%1").arg(clients.join(newLine)) : QString());
}

void StatusBar::setText(const QString &text, const QString &state)
{
  m_lblStatus->setText(text);
  setDotColor(statusDotColor(state));
  setState(state);
}

void StatusBar::setDotColor(const QString &color)
{
  m_dot->setStyleSheet(QStringLiteral("background:%1;border-radius:3px;").arg(color));
}

void StatusBar::setConnectionInterval(int newInterval)
{
  m_connectionInterval = newInterval;
}

void StatusBar::setSecurityIconVisible(bool)
{
  // 状态行已统一为文字 + 圆点，不再显示安全图标
}

bool StatusBar::securityIconVisible() const
{
  return false;
}

void StatusBar::setSecurityIcon(bool encrypted)
{
  m_encrypted = encrypted;
}

void StatusBar::setSecurityLevel(const QString &securityLevel)
{
  m_securityLevel = securityLevel;
}

void StatusBar::setBtnFingerprintVisible(bool visible)
{
  m_btnFingerprint->setVisible(visible);
}

void StatusBar::changeEvent(QEvent *e)
{
  QStatusBar::changeEvent(e);
  if (e->type() == QEvent::LanguageChange)
    updateText();
}

void StatusBar::updateText()
{
  m_btnFingerprint->setToolTip(tr("查看本地指纹"));
}

void StatusBar::updateTimerLabel()
{
  if (m_connectionInterval < 2 || !Settings::value(Settings::Client::DynamicConnectionRetry).toBool()) {
    setText(tr("正在连接…"), QStringLiteral("warn"));
    return;
  }

  setText(tr("%1 秒后重试").arg(m_connectionInterval), QStringLiteral("warn"));
  m_connectionInterval--;
}
