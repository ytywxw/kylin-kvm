/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "TitleBar.h"

#include "KylinMenu.h"

#include <QAbstractButton>
#include <QApplication>
#include <QEnterEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QWindow>

namespace {

constexpr int kBarHeight = 42;
constexpr int kButtonWidth = 32;
constexpr int kButtonHeight = 26;

constexpr auto kIconColor = "#3A424E";
constexpr auto kHoverBg = "#EDF1F7";
constexpr auto kCloseHoverBg = "#E81123";

/// 标题栏上的图标按钮：全部用 QPainter 画，缩放/高 DPI 下都清楚，也不依赖图标主题。
class TitleBarButton : public QAbstractButton
{
public:
  enum Kind
  {
    Menu,
    Minimize,
    Maximize,
    Restore,
    Close
  };

  explicit TitleBarButton(Kind kind, QWidget *parent) : QAbstractButton(parent), m_kind(kind)
  {
    setCursor(Qt::ArrowCursor);
    setFocusPolicy(Qt::NoFocus);
    setFixedSize(kButtonWidth, kButtonHeight);
    setAttribute(Qt::WA_Hover, true);
  }

  void setKind(Kind kind)
  {
    if (m_kind == kind)
      return;
    m_kind = kind;
    update();
  }

protected:
  void paintEvent(QPaintEvent *) override
  {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const bool closeBtn = m_kind == Close;
    if (underMouse()) {
      p.setPen(Qt::NoPen);
      p.setBrush(QColor(closeBtn ? kCloseHoverBg : kHoverBg));
      p.drawRoundedRect(rect(), 6, 6);
    }

    QColor color(kIconColor);
    if (closeBtn && underMouse())
      color = Qt::white;

    QPen pen(color, 1.6);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    const QPointF c = rect().center() + QPointF(0.5, 0.5);
    switch (m_kind) {
    case Menu:
      for (int i = -1; i <= 1; ++i) {
        const qreal y = c.y() + i * 4.2;
        p.drawLine(QPointF(c.x() - 6, y), QPointF(c.x() + 6, y));
      }
      break;
    case Minimize:
      p.drawLine(QPointF(c.x() - 5, c.y() + 3), QPointF(c.x() + 5, c.y() + 3));
      break;
    case Maximize:
      p.drawRoundedRect(QRectF(c.x() - 5, c.y() - 4.5, 10, 9), 1.5, 1.5);
      break;
    case Restore: {
      p.drawRoundedRect(QRectF(c.x() - 5, c.y() - 3.5, 8.5, 8), 1.5, 1.5);
      p.drawLine(QPointF(c.x() - 1.5, c.y() - 6), QPointF(c.x() + 5, c.y() - 6));
      p.drawLine(QPointF(c.x() + 5, c.y() - 6), QPointF(c.x() + 5, c.y() + 1));
      break;
    }
    case Close:
      p.drawLine(QPointF(c.x() - 5, c.y() - 5), QPointF(c.x() + 5, c.y() + 5));
      p.drawLine(QPointF(c.x() + 5, c.y() - 5), QPointF(c.x() - 5, c.y() + 5));
      break;
    }
  }

  void enterEvent(QEnterEvent *event) override
  {
    QAbstractButton::enterEvent(event);
    update();
  }

  void leaveEvent(QEvent *event) override
  {
    QAbstractButton::leaveEvent(event);
    update();
  }

private:
  Kind m_kind;
};

} // namespace

TitleBar::TitleBar(QWidget *parent) : QWidget(parent)
{
  setFixedHeight(kBarHeight);
  setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
  setAutoFillBackground(false);

  m_icon = new QLabel(this);
  m_icon->setFixedSize(22, 22);
  m_icon->setPixmap(QApplication::windowIcon().pixmap(QSize(22, 22)));
  m_icon->setAttribute(Qt::WA_TransparentForMouseEvents, true);

  m_title = new QLabel(windowTitle(), this);
  m_title->setAttribute(Qt::WA_TransparentForMouseEvents, true);
  m_title->setStyleSheet(QStringLiteral("color:#2A323E;font-size:13px;font-weight:500;"));

  auto *menuBtn = new TitleBarButton(TitleBarButton::Menu, this);
  menuBtn->setToolTip(tr("菜单"));
  auto *minBtn = new TitleBarButton(TitleBarButton::Minimize, this);
  minBtn->setToolTip(tr("最小化"));
  auto *maxBtn = new TitleBarButton(TitleBarButton::Maximize, this);
  maxBtn->setToolTip(tr("最大化"));
  auto *closeBtn = new TitleBarButton(TitleBarButton::Close, this);
  closeBtn->setToolTip(tr("关闭"));

  m_btnMenu = menuBtn;
  m_btnMinimize = minBtn;
  m_btnMaximize = maxBtn;
  m_btnClose = closeBtn;

  auto *layout = new QHBoxLayout(this);
  layout->setContentsMargins(14, 0, 8, 0);
  layout->setSpacing(8);
  layout->addWidget(m_icon, 0, Qt::AlignVCenter);
  layout->addWidget(m_title, 0, Qt::AlignVCenter);
  layout->addStretch(1);
  layout->addWidget(menuBtn, 0, Qt::AlignVCenter);
  layout->addSpacing(2);
  layout->addWidget(minBtn, 0, Qt::AlignVCenter);
  layout->addWidget(maxBtn, 0, Qt::AlignVCenter);
  layout->addWidget(closeBtn, 0, Qt::AlignVCenter);

  // 三道杠：设置 / 关于 / 退出
  connect(menuBtn, &QAbstractButton::clicked, this, [this, menuBtn] {
    KylinMenu menu(this);
    auto *settings = menu.addAction(tr("设置"));
    auto *about = menu.addAction(tr("关于"));
    menu.addSeparator();
    auto *quit = menu.addAction(tr("退出"));

    const QPoint pos = menuBtn->mapToGlobal(QPoint(0, menuBtn->height() + 4));
    auto *chosen = menu.exec(pos);
    if (chosen == settings)
      Q_EMIT settingsRequested();
    else if (chosen == about)
      Q_EMIT aboutRequested();
    else if (chosen == quit)
      Q_EMIT quitRequested();
  });

  connect(minBtn, &QAbstractButton::clicked, this, [this] {
    if (auto *w = window())
      w->showMinimized();
  });
  connect(maxBtn, &QAbstractButton::clicked, this, [this] {
    auto *w = window();
    if (!w)
      return;
    if (w->isMaximized())
      w->showNormal();
    else
      w->showMaximized();
    updateMaximizeButton();
  });
  connect(closeBtn, &QAbstractButton::clicked, this, [this] {
    if (auto *w = window())
      w->close();
  });

  if (auto *w = window())
    w->installEventFilter(this);
}

void TitleBar::setTitle(const QString &title)
{
  m_title->setText(title);
}

void TitleBar::updateMaximizeButton()
{
  auto *w = window();
  const bool maximized = w && w->isMaximized();
  static_cast<TitleBarButton *>(m_btnMaximize)
      ->setKind(maximized ? TitleBarButton::Restore : TitleBarButton::Maximize);
  m_btnMaximize->setToolTip(maximized ? tr("还原") : tr("最大化"));
}

void TitleBar::mousePressEvent(QMouseEvent *event)
{
  if (event->button() == Qt::LeftButton) {
    if (auto *w = window(); w && w->windowHandle()) {
      // 交给窗口管理器做移动，拖拽时不会出现"窗口跟着鼠标跳"的问题
      w->windowHandle()->startSystemMove();
      event->accept();
      return;
    }
  }
  QWidget::mousePressEvent(event);
}

void TitleBar::mouseDoubleClickEvent(QMouseEvent *event)
{
  if (event->button() == Qt::LeftButton) {
    auto *w = window();
    if (!w)
      return;
    if (w->isMaximized())
      w->showNormal();
    else
      w->showMaximized();
    updateMaximizeButton();
    event->accept();
    return;
  }
  QWidget::mouseDoubleClickEvent(event);
}

void TitleBar::paintEvent(QPaintEvent *)
{
  QPainter p(this);
  p.fillRect(rect(), QColor(0xFF, 0xFF, 0xFF));
  p.setPen(QColor(0xEF, 0xF1, 0xF5));
  p.drawLine(0, height() - 1, width(), height() - 1);
}

bool TitleBar::eventFilter(QObject *obj, QEvent *event)
{
  if (obj == window() && event->type() == QEvent::WindowStateChange) {
    updateMaximizeButton();
  }
  return QWidget::eventFilter(obj, event);
}
