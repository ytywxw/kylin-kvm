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

void paintBlock(QPainter *painter, const QRectF &rect, const QString &name, bool isServer, bool selected)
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

  QFont font = painter->font();
  font.setBold(true);
  font.setPixelSize(qBound(11, static_cast<int>(rect.height() * 0.26), 14));
  painter->setFont(font);
  painter->setPen(blockTextColor(isServer));

  const QFontMetrics metrics(font);
  const int padding = 10;
  const auto elided = metrics.elidedText(name, Qt::ElideMiddle, static_cast<int>(rect.width()) - padding * 2);
  painter->drawText(rect, Qt::AlignCenter, elided);

  painter->restore();
}

QPixmap blockPixmap(const QString &name, bool isServer, const QSize &size)
{
  QPixmap pixmap(size);
  pixmap.fill(Qt::transparent);
  QPainter painter(&pixmap);
  paintBlock(&painter, QRectF(pixmap.rect()).adjusted(2, 2, -2, -2), name, isServer, false);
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
    const bool selected = option.state & QStyle::State_Selected;
    paintBlock(painter, QRectF(option.rect).adjusted(6, 4, -6, -4), name, isServer, selected);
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
  auto *pDrag = new QDrag(this);
  pDrag->setPixmap(blockPixmap(computer.name(), computer.isServer(), QSize(140, 84)));
  pDrag->setMimeData(pData);
  pDrag->setHotSpot(QPoint(iconSize().width() / 2, iconSize().height() / 2));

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
