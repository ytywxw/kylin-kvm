/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "FingerprintDialog.h"

#include "widgets/FingerprintPreview.h"

#include <QApplication>
#include <QFont>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

FingerprintDialog::FingerprintDialog(
    QWidget *parent, const Fingerprint &localFingerprint, FingerprintDialogMode mode,
    const Fingerprint &remoteFingerprint
)
    : QDialog(parent),
      m_lblHeader{new QLabel(this)},
      m_lblFooter{new QLabel(this)},
      m_buttonBox{new QDialogButtonBox(QDialogButtonBox::Help, this)}
{
  setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Maximum);
  m_lblHeader->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);

  const bool localMode = mode == FingerprintDialogMode::Local;
  const bool isServer = mode == FingerprintDialogMode::Server;

  auto layout = new QVBoxLayout();
  layout->addWidget(m_lblHeader);
  layout->addSpacerItem(new QSpacerItem(0, 10, QSizePolicy::Fixed, QSizePolicy::Fixed));
  layout->addLayout(
      localMode ? makeLocalLayout(localFingerprint) : makeCompareLayout(localFingerprint, isServer, remoteFingerprint)
  );
  layout->addWidget(m_lblFooter);
  layout->addWidget(m_buttonBox);
  setLayout(layout);

  if (localMode) {
    setWindowTitle(tr("本机指纹"));
    setWindowIcon(QApplication::windowIcon());

    m_lblHeader->setText(tr("本地计算机的指纹"));

    m_buttonBox->addButton(QDialogButtonBox::Ok);
    connect(m_buttonBox->button(QDialogButtonBox::Ok), &QPushButton::clicked, this, &QDialog::accept);

  } else {
    setWindowIcon(QApplication::windowIcon());
    m_lblHeader->setAlignment(Qt::AlignHCenter);
    m_lblFooter->setAlignment(Qt::AlignHCenter);

    auto body =
        tr("请把这里的指纹和 %1 上的指纹逐一比对，一致才可连接。");

    if (isServer) {
      setWindowTitle(tr("新客户端正在连接"));
      m_lblHeader->setText(body.arg(tr("客户端")));
      m_lblFooter->setText(tr("\n信任此客户端并允许连接吗？"));
    } else {
      setWindowTitle(tr("正在连接到新服务器"));
      m_lblHeader->setText(body.arg(tr("服务器")));
      m_lblFooter->setText(tr("\n您想连接到此服务器吗？"));
    }

    m_buttonBox->addButton(QDialogButtonBox::Yes);
    m_buttonBox->addButton(QDialogButtonBox::No);
    m_buttonBox->button(QDialogButtonBox::No)->setFocus();
    connect(m_buttonBox->button(QDialogButtonBox::No), &QPushButton::clicked, this, &QDialog::reject);
    connect(m_buttonBox->button(QDialogButtonBox::Yes), &QPushButton::clicked, this, &QDialog::accept);
  }

  updateModeButton(false);
  m_buttonBox->button(QDialogButtonBox::Help)->setCheckable(true);
  m_buttonBox->button(QDialogButtonBox::Help)->setIcon(QIcon());
  connect(
      m_buttonBox->button(QDialogButtonBox::Help), &QPushButton::toggled, this, &FingerprintDialog::togglePreviewMode
  );

  adjustSize();
  setFixedSize(size());
}

QLayout *FingerprintDialog::makeLocalLayout(const Fingerprint &localFingerprint)
{
  m_localPreview = new FingerprintPreview(this, localFingerprint);

  auto layout = new QVBoxLayout();
  layout->addWidget(m_localPreview, 0, Qt::AlignTop | Qt::AlignHCenter);
  return layout;
}

QLayout *FingerprintDialog::makeCompareLayout(
    const Fingerprint &localFingerprint, bool isServer, const Fingerprint &remoteFingerprint
)
{
  const auto serverText = tr("服务器指纹");
  const auto clientText = tr("客户端指纹");

  m_localPreview = new FingerprintPreview(this, localFingerprint, isServer ? serverText : clientText, false);
  m_remotePreview = new FingerprintPreview(this, remoteFingerprint, isServer ? clientText : serverText, false);

  auto fpLayout = new QHBoxLayout();
  fpLayout->setAlignment(Qt::AlignTop);
  if (isServer) {
    fpLayout->addWidget(m_localPreview, 0, Qt::AlignHCenter);
    fpLayout->addWidget(m_remotePreview, 0, Qt::AlignHCenter);
  } else {
    fpLayout->addWidget(m_remotePreview, 0, Qt::AlignHCenter);
    fpLayout->addWidget(m_localPreview, 0, Qt::AlignHCenter);
  }
  return fpLayout;
}

void FingerprintDialog::togglePreviewMode(bool hashMode)
{
  m_localPreview->toggleMode(hashMode);
  if (m_remotePreview)
    m_remotePreview->toggleMode(hashMode);
  updateModeButton(hashMode);
}

void FingerprintDialog::updateModeButton(bool hashMode) const
{
  const auto text = hashMode ? tr("显示图像") : tr("显示哈希值");
  const auto toolTip = hashMode ? tr("以图像形式显示指纹") : tr("以哈希值形式显示指纹");
  m_buttonBox->button(QDialogButtonBox::Help)->setText(text);
  m_buttonBox->button(QDialogButtonBox::Help)->setToolTip(toolTip);
}
