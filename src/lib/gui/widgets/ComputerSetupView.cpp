/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2025 Chris Rizzitello <sithlord48@gmail.com>
 * SPDX-FileCopyrightText: (C) 2012 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2008 Volker Lanz <vl@fidra.de>
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "ComputerSetupView.h"

#include "ComputerSetupModel.h"

#include <QDrag>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QFontMetrics>
#include <QHeaderView>
#include <QMimeData>
#include <QCursor>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QStyledItemDelegate>

namespace {

// 与本机应用图标的两个主色一致：本机取左上角的蓝，其它机器取右下角的青
constexpr auto kServerBlockColor = "#3B77F1";
constexpr auto kClientBlockColor = "#64ECE7";

QColor blockColor(bool isServer)
{
  return QColor(isServer ? kServerBlockColor : kClientBlockColor);
}

QColor blockTextColor(bool isServer)
{
  // 青色块上白字看不清，改用深青；蓝色块上用白字
  return isServer ? QColor(Qt::white) : QColor(0x06, 0x41, 0x4A);
}

void paintBlock(
    QPainter *painter, const QRectF &rect, const QString &name, const QString &ip, bool isServer, bool selected
)
{
  painter->save();
  painter->setRenderHint(QPainter::Antialiasing, true);

  painter->setPen(Qt::NoPen);
  painter->setBrush(blockColor(isServer));
  painter->drawRoundedRect(rect, 10, 10);

  if (selected) {
    painter->setBrush(Qt::NoBrush);
    painter->setPen(QPen(QColor(QStringLiteral("#1E4AAB")), 2));
    painter->drawRoundedRect(rect.adjusted(1, 1, -1, -1), 9, 9);
  }

  const auto textColor = blockTextColor(isServer);
  auto roleColor = textColor;
  roleColor.setAlpha(200);

  auto nameFont = painter->font();
  nameFont.setBold(true);
  nameFont.setPixelSize(qBound(11, static_cast<int>(rect.height() * 0.20), 15));

  auto smallFont = painter->font();
  smallFont.setPixelSize(qBound(9, static_cast<int>(rect.height() * 0.13), 12));

  const QFontMetrics nameMetrics(nameFont);
  const QFontMetrics smallMetrics(smallFont);
  const int padding = 10;
  const int textWidth = static_cast<int>(rect.width()) - padding * 2;

  // 三行：本机/客户端、机器名、IP
  const int nameHeight = nameMetrics.height();
  const int smallHeight = smallMetrics.height();
  const int gap = 2;
  const int totalHeight = smallHeight + gap + nameHeight + gap + smallHeight;
  qreal y = rect.center().y() - totalHeight / 2.0;

  painter->setFont(smallFont);
  painter->setPen(roleColor);
  painter->drawText(
      QRectF(rect.left() + padding, y, textWidth, smallHeight), Qt::AlignCenter,
      isServer ? QObject::tr("本机") : QObject::tr("客户端")
  );
  y += smallHeight + gap;

  painter->setFont(nameFont);
  painter->setPen(textColor);
  painter->drawText(
      QRectF(rect.left() + padding, y, textWidth, nameHeight), Qt::AlignCenter,
      nameMetrics.elidedText(name, Qt::ElideMiddle, textWidth)
  );
  y += nameHeight + gap;

  painter->setFont(smallFont);
  painter->setPen(roleColor);
  const auto ipText = ip.isEmpty() ? QObject::tr("未连接") : ip;
  painter->drawText(
      QRectF(rect.left() + padding, y, textWidth, smallHeight), Qt::AlignCenter,
      smallMetrics.elidedText(ipText, Qt::ElideMiddle, textWidth)
  );

  painter->restore();
}

QPixmap blockPixmap(const QString &name, const QString &ip, bool isServer, const QSize &size, qreal dpr)
{
  QPixmap pixmap(size * dpr);
  pixmap.setDevicePixelRatio(dpr);
  pixmap.fill(Qt::transparent);
  QPainter painter(&pixmap);
  paintBlock(&painter, QRectF(QPointF(0, 0), QSizeF(size)), name, ip, isServer, false);
  return pixmap;
}

/// @brief 屏幕布局里用色块代替显示器图标，机器名直接写在色块中心。
class ComputerItemDelegate : public QStyledItemDelegate
{
public:
  using QStyledItemDelegate::QStyledItemDelegate;

  void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
  {
    if (!index.isValid())
      return;

    const auto name = index.data(Qt::DisplayRole).toString();
    if (name.isEmpty())
      return;

    const bool isServer = index.data(Qt::UserRole).toBool();
    const auto ip = index.data(Qt::UserRole + 1).toString();
    const bool selected = option.state & QStyle::State_Selected;
    paintBlock(painter, QRectF(option.rect).adjusted(6, 4, -6, -4), name, ip, isServer, selected);
  }

  QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
  {
    return QSize(120, 78);
  }
};

} // namespace

ComputerSetupView::ComputerSetupView(QWidget *parent) : QTableView(parent)
{
  setItemDelegate(new ComputerItemDelegate(this));
  setDropIndicatorShown(true);
  setDragDropMode(DragDrop);
  setSelectionMode(SingleSelection);

  setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  setShowGrid(true);

  setIconSize(QSize(96, 96));
  horizontalHeader()->hide();
  verticalHeader()->hide();
}

void ComputerSetupView::setModel(QAbstractItemModel *model)
{
  QTableView::setModel(model);
  setTableSize();
}

ComputerSetupModel *ComputerSetupView::model() const
{
  return qobject_cast<ComputerSetupModel *>(QTableView::model());
}

void ComputerSetupView::setTableSize()
{
  for (int i = 0; i < model()->columnCount(); i++)
    setColumnWidth(i, width() / model()->columnCount());

  for (int i = 0; i < model()->rowCount(); i++)
    setRowHeight(i, height() / model()->rowCount());
}

void ComputerSetupView::resizeEvent(QResizeEvent *event)
{
  setTableSize();
  event->ignore();
}

void ComputerSetupView::dragEnterEvent(QDragEnterEvent *event)
{
  // we accept anything that enters us by a drag as long as the
  // mime type is okay. anything else is dealt with in dragMoveEvent()
  if (event->mimeData()->hasFormat(ComputerSetupModel::mimeType()))
    event->accept();
  else
    event->ignore();
}

void ComputerSetupView::dragMoveEvent(QDragMoveEvent *event)
{
  if (event->mimeData()->hasFormat(ComputerSetupModel::mimeType())) {
    // where does the event come from? myself or someone else?
    if (event->source() == this) {
      // myself is ok, but then it must be a move action, never a copy
      event->setDropAction(Qt::MoveAction);
      event->accept();
    } else {
      const auto &point = event->position().toPoint();
      int col = columnAt(point.x());
      int row = rowAt(point.y());

      // a drop from outside is not allowed if there's a computer already there.
      if (!model()->computer(col, row).isNull())
        event->ignore();
      else {
        event->acceptProposedAction();
      }
    }
  } else
    event->ignore();
}

// this is reimplemented from QAbstractItemView::startDrag()
void ComputerSetupView::startDrag(Qt::DropActions)
{
  QModelIndexList indexes = selectedIndexes();

  if (indexes.count() != 1)
    return;

  QMimeData *pData = model()->mimeData(indexes);
  if (pData == nullptr)
    return;

  const auto &computer = model()->computer(indexes[0]);
  const auto itemRect = visualRect(indexes[0]).adjusted(6, 4, -6, -4);

  auto *pDrag = new QDrag(this);
  pDrag->setPixmap(blockPixmap(
      computer.name(), indexes[0].data(Qt::UserRole + 1).toString(), computer.isServer(), itemRect.size(),
      devicePixelRatioF()
  ));
  pDrag->setMimeData(pData);
  // 抓在指针当前落点，拖起来就是"整块跟着手走"，不会跳到别处
  pDrag->setHotSpot(viewport()->mapFromGlobal(QCursor::pos()) - itemRect.topLeft());

  if (pDrag->exec(Qt::MoveAction, Qt::MoveAction) == Qt::MoveAction) {
    selectionModel()->clear();

    // make sure to only delete the drag source if computerss weren't swapped
    // see ComputerSetupModel::dropMimeData
    if (!model()->computer(indexes[0]).swapped())
      model()->computer(indexes[0]) = Computer();
    else
      model()->computer(indexes[0]).setSwapped(false);

    Q_EMIT model()->computersChanged();
  }
}

void ComputerSetupView::initViewItemOption(QStyleOptionViewItem *option) const
{
  // HACK make a basic widget and init from it
  auto w = new QWidget();
  option->initFrom(w);
  w->deleteLater();
  delete w;

  option->decorationSize = QSize(96, 96);
  option->showDecorationSelected = true;
  option->decorationPosition = QStyleOptionViewItem::Top;
  option->decorationAlignment = Qt::AlignHCenter | Qt::AlignVCenter;
  option->displayAlignment = Qt::AlignTop | Qt::AlignHCenter;
  option->textElideMode = Qt::ElideMiddle;
}
