/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "FingerprintPreview.h"
#include "common/PlatformInfo.h"

#include <QDebug>
#include <QFont>
#include <QHBoxLayout>
#include <QLabel>

#include <gui/StyleUtils.h>
#include <net/SecureUtils.h>

FingerprintPreview::FingerprintPreview(
    QWidget *parent, const Fingerprint &fingerprint, const QString &titleText, bool hashMode
)
    : QFrame(parent)
{
  // 外观交给 QSS（白底 + 圆角描边），不再用系统凹凸边框
  setObjectName(QStringLiteral("fingerprintPreview"));
  setFrameShape(QFrame::NoFrame);
  setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Maximum);

  if (fingerprint.type == QCryptographicHash::Sha256) {
    setLayout(sha256Layout(fingerprint, titleText, hashMode));
  } else {
    qWarning() << "cannot render fingerprint, unsupported type:" << Fingerprint::typeToString(fingerprint.type);
    setLayout(emptyLayout());
  }

  adjustSize();

  if (!m_lblArt) {
    qDebug() << "sizing preview without art padding, no art label";
    setFixedSize(size());
    return;
  }

  int artPadding = 48;
  if (deskflow::platform::isMac())
    artPadding = 32;
  setFixedSize(m_lblArt->width() + artPadding, height());
}

void FingerprintPreview::toggleMode(bool hashMode)
{
  if (m_lblHash)
    m_lblHash->setVisible(hashMode);
  if (m_lblArt)
    m_lblArt->setVisible(!hashMode);
}

QLayout *FingerprintPreview::emptyLayout()
{
  auto *label = new QLabel(tr("无效的哈希格式"));
  auto *layout = new QHBoxLayout();
  layout->addWidget(label);
  return layout;
}

QLayout *FingerprintPreview::sha256Layout(const Fingerprint &fingerprint, const QString &titleText, bool hashMode)
{
  auto labelTitle = new QLabel(titleText, this);
  auto f = font();
  f.setBold(true);
  f.setItalic(true);
  labelTitle->setFont(f);
  labelTitle->setAlignment(Qt::AlignTop | Qt::AlignHCenter);
  labelTitle->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
  labelTitle->setVisible(!titleText.isEmpty());

  m_lblHash = new QLabel(deskflow::formatSSLFingerprintColumns(fingerprint.data), this);
  m_lblHash->setAlignment(Qt::AlignVCenter | Qt::AlignHCenter);
  m_lblHash->setTextInteractionFlags(Qt::TextSelectableByMouse);
  // 指纹窗口不提供右键菜单（可选中的 QLabel 默认会弹"复制/全选"）
  m_lblHash->setContextMenuPolicy(Qt::NoContextMenu);
  m_lblHash->setVisible(hashMode);
  m_lblHash->setFont(fixedFont());

  m_lblArt = new QLabel(deskflow::generateFingerprintArt(fingerprint.data), this);
  m_lblArt->setAlignment(Qt::AlignVCenter | Qt::AlignHCenter);
  m_lblArt->setTextInteractionFlags(Qt::TextSelectableByMouse);
  m_lblArt->setContextMenuPolicy(Qt::NoContextMenu);
  m_lblArt->setVisible(!hashMode);
  m_lblArt->setFont(fixedFont());

  auto sha256Layout = new QVBoxLayout();
  sha256Layout->setContentsMargins(0, 0, 0, 0);
  sha256Layout->addWidget(labelTitle);
  sha256Layout->addWidget(m_lblHash);
  sha256Layout->addWidget(m_lblArt);

  auto frameSha256 = new QFrame(this);
  // 外层已经是白底卡片，里面不要再套一层凹陷边框
  frameSha256->setFrameShape(QFrame::NoFrame);
  frameSha256->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
  frameSha256->setLayout(sha256Layout);

  auto layout = new QVBoxLayout();
  layout->addWidget(frameSha256);

  return layout;
}
