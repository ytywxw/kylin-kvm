/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "FingerprintDialog.h"

#include "widgets/FingerprintPreview.h"
#include "widgets/TitleBar.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

FingerprintDialog::FingerprintDialog(
    QWidget *parent, const Fingerprint &localFingerprint, FingerprintDialogMode mode,
    const Fingerprint &remoteFingerprint
)
    : QDialog(parent)
{
  setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Maximum);
  setWindowIcon(QApplication::windowIcon());

  const bool localMode = mode == FingerprintDialogMode::Local;
  const bool isServer = mode == FingerprintDialogMode::Server;

  // 窗口内只有指纹区域 + 底部按钮，没有标题和说明文字
  auto *layout = new QVBoxLayout(this);
  layout->setContentsMargins(20, 18, 20, 16);
  layout->setSpacing(14);
  layout->addLayout(
      localMode ? makeLocalLayout(localFingerprint) : makeCompareLayout(localFingerprint, isServer, remoteFingerprint)
  );

  // 「显示哈希值 / 显示图像」用普通按钮（和「配置服务端」同一套样式），
  // 固定宽度，避免切换时按钮和窗口跟着变宽
  m_previewButton = new QPushButton(this);
  m_previewButton->setFixedWidth(96);
  m_previewButton->setMinimumHeight(32);
  // 不参与 Enter 默认按钮，否则会被 QSS 染成蓝色主按钮
  m_previewButton->setAutoDefault(false);
  m_previewButton->setDefault(false);
  m_previewButton->setCursor(Qt::PointingHandCursor);
  connect(m_previewButton, &QPushButton::clicked, this, [this] { togglePreviewMode(!m_hashMode); });

  auto *bottom = new QHBoxLayout();
  bottom->setContentsMargins(0, 0, 0, 0);
  bottom->setSpacing(8);
  // 按钮统一靠右下角
  bottom->addStretch(1);
  bottom->addWidget(m_previewButton, 0, Qt::AlignVCenter);

  if (localMode) {
    setWindowTitle(tr("本机指纹"));
  } else {
    if (isServer)
      setWindowTitle(tr("新客户端正在连接"));
    else
      setWindowTitle(tr("正在连接到新服务器"));

    // 比对场景仍然要用户明确确认
    auto *rejectButton = new QPushButton(tr("否"), this);
    rejectButton->setMinimumHeight(32);
    rejectButton->setMinimumWidth(78);

    auto *acceptButton = new QPushButton(tr("是"), this);
    acceptButton->setMinimumHeight(32);
    acceptButton->setMinimumWidth(78);
    acceptButton->setDefault(true);

    connect(rejectButton, &QPushButton::clicked, this, &QDialog::reject);
    connect(acceptButton, &QPushButton::clicked, this, &QDialog::accept);

    bottom->addWidget(rejectButton, 0, Qt::AlignVCenter);
    bottom->addWidget(acceptButton, 0, Qt::AlignVCenter);
    rejectButton->setFocus();
  }

  layout->addLayout(bottom);

  if (auto *bar = TitleBar::attach(this, windowTitle()))
    bar->setMenuVisible(false);

  updateModeButton(false);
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

void FingerprintDialog::updateModeButton(bool hashMode)
{
  m_hashMode = hashMode;
  m_previewButton->setText(hashMode ? tr("显示图像") : tr("显示哈希值"));
  m_previewButton->setToolTip(hashMode ? tr("以图像形式显示指纹") : tr("以哈希值形式显示指纹"));
}
