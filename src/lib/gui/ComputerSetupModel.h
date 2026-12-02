/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2012 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2008 Volker Lanz <vl@fidra.de>
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QAbstractTableModel>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include "gui/config/ComputerList.h"

class ComputerSetupView;

class ComputerSetupModel : public QAbstractTableModel
{
  Q_OBJECT

  friend class ComputerSetupView;
  friend class ScreenLayoutDialog;

public:
  ComputerSetupModel(ComputerList &computers, int numColumns, int numRows);

  static const QString &mimeType()
  {
    return m_MimeType;
  }
  QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
  int rowCount() const
  {
    return m_NumRows;
  }
  int columnCount() const
  {
    return m_NumColumns;
  }
  int rowCount(const QModelIndex &) const override
  {
    return rowCount();
  }
  int columnCount(const QModelIndex &) const override
  {
    return columnCount();
  }
  Qt::DropActions supportedDropActions() const override;
  Qt::ItemFlags flags(const QModelIndex &index) const override;
  QStringList mimeTypes() const override;
  QMimeData *mimeData(const QModelIndexList &indexes) const override;
  bool isFull() const;

  /// @brief 已知的机器地址（名称 -> IP），用于色块上显示 IP
  void setKnownIps(const QHash<QString, QString> &ips)
  {
    m_ips = ips;
  }

Q_SIGNALS:
  void computersChanged();

protected:
  bool
  dropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column, const QModelIndex &parent) override;
  const Computer &computer(const QModelIndex &index) const
  {
    return computer(index.column(), index.row());
  }
  Computer &computer(const QModelIndex &index)
  {
    return computer(index.column(), index.row());
  }
  const Computer &computer(int column, int row) const
  {
    return m_computers[row * m_NumColumns + column];
  }
  Computer &computer(int column, int row)
  {
    return m_computers[row * m_NumColumns + column];
  }
  void addComputer(const Computer &newComputer);

private:
  static constexpr int kMaxGridSize = 100;

  ComputerList &m_computers;
  QHash<QString, QString> m_ips;
  int m_NumColumns;
  int m_NumRows;

  static const QString m_MimeType;
};
