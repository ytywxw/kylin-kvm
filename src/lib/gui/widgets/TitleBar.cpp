/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "TitleBar.h"

#include "KylinMenu.h"

#include <gui/StyleUtils.h>

#include <QAbstractButton>
#include <QBoxLayout>
#include <QApplication>
#include <QEnterEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QFontMetrics>
#include <QPainter>
#include <QTimer>
#include <QWindow>

namespace {

constexpr int kBarHeight = 42;
constexpr int kButtonWidth = 30;
constexpr int kButtonHeight = 30;

constexpr auto kIconColor = "#262B31";
constexpr auto kHoverBg = "#DCDCDC";
constexpr auto kCloseHoverBg = "#E81123";

/// @brief 标题栏按钮的小提示：圆角、紧凑，和系统提示一个观感。
class TipWindow : public QWidget
{
public:
  TipWindow()
  {
    setWindowFlags(
        Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowTransparentForInput | Qt::NoDropShadowWindowHint |
        Qt::WindowStaysOnTopHint
    );
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
  }

  void setText(const QString &text)
  {
    m_text = text;
    QFont f = font();
    f.setPixelSize(12);
    setFont(f);
    const QFontMetrics metrics(f);
    resize(metrics.horizontalAdvance(text) + 20, metrics.height() + 12);
    update();
  }

  void showAt(const QWidget *owner)
  {
    const QPoint local(owner->width() / 2 - width() / 2, owner->height() + 4);
    move(owner->mapToGlobal(local));
    show();
    raise();
  }

protected:
  void paintEvent(QPaintEvent *) override
  {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QRectF box = QRectF(rect()).adjusted(1, 1, -1, -1);
    p.setPen(QPen(QColor(QStringLiteral("#E3E7EF")), 1));
    p.setBrush(QColor(Qt::white));
    p.drawRoundedRect(box, 7, 7);

    p.setPen(QColor(QStringLiteral("#3A424E")));
    p.drawText(rect(), Qt::AlignCenter, m_text);
  }

private:
  QString m_text;
};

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

    m_tipTimer = new QTimer(this);
    m_tipTimer->setSingleShot(true);
    m_tipTimer->setInterval(420);
    connect(m_tipTimer, &QTimer::timeout, this, [this] {
      if (m_tipText.isEmpty())
        return;
      if (!m_tip)
        m_tip = new TipWindow();
      m_tip->setText(m_tipText);
      m_tip->showAt(this);
    });
  }

  ~TitleBarButton() override
  {
    if (m_tip)
      m_tip->deleteLater();
  }

  void setTipText(const QString &text)
  {
    m_tipText = text;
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
      // 悬浮底：30×30 的圆角方块（系统设置里就是这个尺寸和弧度）
      const qreal side = 30;
      const QRectF hoverRect((width() - side) / 2.0, (height() - side) / 2.0, side, side);
      p.setPen(Qt::NoPen);
      p.setBrush(QColor(closeBtn ? kCloseHoverBg : kHoverBg));
      p.drawRoundedRect(hoverRect, 8, 8);
    }

    QColor color(kIconColor);
    if (closeBtn && underMouse())
      color = Qt::white;

    QPen pen(color, 1.2);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    const QPointF c = rect().center() + QPointF(0.5, 0.5);
    switch (m_kind) {
    case Menu:
      for (int i = -1; i <= 1; ++i) {
        const qreal y = c.y() + i * 3.6;
        p.drawLine(QPointF(c.x() - 5.5, y), QPointF(c.x() + 5.5, y));
      }
      break;
    case Minimize:
      p.drawLine(QPointF(c.x() - 4.5, c.y()), QPointF(c.x() + 4.5, c.y()));
      break;
    case Maximize:
      p.drawRect(QRectF(c.x() - 4.5, c.y() - 4.5, 9, 9));
      break;
    case Restore: {
      p.drawRect(QRectF(c.x() - 4.5, c.y() - 2.5, 7, 7));
      p.drawLine(QPointF(c.x() - 2, c.y() - 4.5), QPointF(c.x() + 2.5, c.y() - 4.5));
      p.drawLine(QPointF(c.x() + 2.5, c.y() - 4.5), QPointF(c.x() + 2.5, c.y() + 0.5));
      break;
    }
    case Close:
      p.drawLine(QPointF(c.x() - 4.5, c.y() - 4.5), QPointF(c.x() + 4.5, c.y() + 4.5));
      p.drawLine(QPointF(c.x() + 4.5, c.y() - 4.5), QPointF(c.x() - 4.5, c.y() + 4.5));
      break;
    }
  }

  void enterEvent(QEnterEvent *event) override
  {
    QAbstractButton::enterEvent(event);
    update();
    if (!m_tipText.isEmpty())
      m_tipTimer->start();
  }

  void leaveEvent(QEvent *event) override
  {
    QAbstractButton::leaveEvent(event);
    update();
    m_tipTimer->stop();
    if (m_tip)
      m_tip->hide();
  }

private:
  Kind m_kind;
  QString m_tipText;
  QTimer *m_tipTimer = nullptr;
  TipWindow *m_tip = nullptr;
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
  menuBtn->setTipText(tr("菜单"));
  auto *minBtn = new TitleBarButton(TitleBarButton::Minimize, this);
  minBtn->setTipText(tr("最小化"));
  auto *maxBtn = new TitleBarButton(TitleBarButton::Maximize, this);
  maxBtn->setTipText(tr("最大化"));
  auto *closeBtn = new TitleBarButton(TitleBarButton::Close, this);
  closeBtn->setTipText(tr("关闭"));

  m_btnMenu = menuBtn;
  m_btnMinimize = minBtn;
  m_btnMaximize = maxBtn;
  m_btnClose = closeBtn;

  auto *layout = new QHBoxLayout(this);
  layout->setContentsMargins(12, 0, 6, 0);
  layout->setSpacing(2);
  layout->addWidget(m_icon, 0, Qt::AlignVCenter);
  layout->addWidget(m_title, 0, Qt::AlignVCenter);
  layout->addStretch(1);
  layout->addWidget(menuBtn, 0, Qt::AlignVCenter);
  layout->addSpacing(4);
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

TitleBar *TitleBar::attach(QWidget *window, const QString &title)
{
  window->setWindowFlag(Qt::FramelessWindowHint, true);

  auto *bar = new TitleBar(window);
  bar->m_overlay = true;
  bar->setTitle(title);
  bar->setMenuVisible(false);
  bar->setMinMaxVisible(false);

  const int barHeight = bar->height();

  // 标题栏要顶到窗口两边（和主窗口的关闭按钮一样离边 6px），
  // 所以不能用 insertWidget 塞进带边距的布局，改成浮在上面、把内容整体下移。
  if (auto *layout = window->layout()) {
    const QSize hint = window->sizeHint();
    const auto margins = layout->contentsMargins();
    layout->setContentsMargins(margins.left(), margins.top() + barHeight, margins.right(), margins.bottom());

    // 只能加高、不能压扁：尺寸布局对话框这种"内容没有 sizeHint"的窗口，
    // 按 sizeHint 缩会把里面的网格压成一条。
    const int targetHeight = qMax(window->height(), hint.height()) + barHeight;
    window->setMinimumHeight(targetHeight);
    window->resize(window->width(), targetHeight);
  }

  bar->setGeometry(0, 0, window->width(), barHeight);
  bar->raise();

  deskflow::gui::applyRoundedWindow(window);
  return bar;
}

void TitleBar::setMenuVisible(bool visible)
{
  if (m_btnMenu)
    m_btnMenu->setVisible(visible);
}

void TitleBar::setMinMaxVisible(bool visible)
{
  if (m_btnMinimize)
    m_btnMinimize->setVisible(visible);
  if (m_btnMaximize)
    m_btnMaximize->setVisible(visible);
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
  if (auto *btn = static_cast<TitleBarButton *>(m_btnMaximize))
    btn->setTipText(maximized ? tr("还原") : tr("最大化"));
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
  // 不铺底色、不画分隔线：底色交给窗口自己画，这样窗口的圆角才露得出来
}

bool TitleBar::eventFilter(QObject *obj, QEvent *event)
{
  if (obj == window() && event->type() == QEvent::WindowStateChange) {
    updateMaximizeButton();
  }
  if (m_overlay && obj == window() && event->type() == QEvent::Resize) {
    setGeometry(0, 0, window()->width(), height());
    raise();
  }
  return QWidget::eventFilter(obj, event);
}
