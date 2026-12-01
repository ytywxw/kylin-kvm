/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 - 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "StatusBar.h"
#include "common/Constants.h"
#include "common/Settings.h"

#include <QEvent>
#include <QLabel>
#include <QPushButton>
#include <QStyle>
#include <QTimer>

namespace {
// 统一用「圆点 + 文案」，不再混用图标：不同状态只改颜色
QString statusText(const QString &text)
{
  return QStringLiteral("● ") + text;
}
} // namespace

StatusBar::StatusBar(QWidget *parent)
    : QStatusBar{parent},
      m_btnFingerprint{new QPushButton(this)},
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

  m_lblStatus->setText(statusText(tr("Not running")));
  insertPermanentWidget(1, m_lblStatus, 1);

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
      setText(tr("Starting..."), QStringLiteral("warn"));
      break;

    case RetryPending:
      m_connectionInterval = -1;
      setText(tr("Waiting to retry..."), QStringLiteral("warn"));
      break;

    case Stopping:
      m_connectionInterval = -1;
      setText(tr("Stopping..."), QStringLiteral("warn"));
      break;

    case Stopped:
      m_connectionInterval = -1;
      setText(tr("Not running"), QStringLiteral("idle"));
      break;

    case Started: {
      switch (connectionState) {
        using enum ConnectionState;

        case Listening:
          if (isServer) {
            setText(tr("Waiting for clients"), QStringLiteral("running"));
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
            setText(tr("Connected"), QStringLiteral("running"));
          } else {
            setText(
                tr("Connected to %1").arg(Settings::value(Settings::Client::RemoteHost).toString()),
                QStringLiteral("running")
            );
          }
          break;

        case Disconnected:
          m_connectionInterval = -1;
          setText(tr("Disconnected"), QStringLiteral("error"));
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
    setText(tr("Waiting for clients"), QStringLiteral("running"));
    m_lblStatus->setToolTip(QString());
    return;
  }

  setText(tr("Connected: %1").arg(clients.join(comma)), QStringLiteral("running"));
  m_lblStatus->setToolTip(clients.size() > 1 ? tr("Clients:\n%1").arg(clients.join(newLine)) : QString());
}

void StatusBar::setText(const QString &text, const QString &state)
{
  m_lblStatus->setText(statusText(text));
  setState(state);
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
  m_btnFingerprint->setToolTip(tr("View local fingerprint"));
}

void StatusBar::updateTimerLabel()
{
  if (m_connectionInterval < 2 || !Settings::value(Settings::Client::DynamicConnectionRetry).toBool()) {
    setText(tr("Connecting..."), QStringLiteral("warn"));
    return;
  }

  setText(tr("Retrying in %1s").arg(m_connectionInterval), QStringLiteral("warn"));
  m_connectionInterval--;
}
