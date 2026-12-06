/*
 *  OpenSCAD (www.openscad.org)
 *  Copyright (C) 2009-2014 Clifford Wolf <clifford@clifford.at> and
 *                          Marius Kintel <marius@kintel.net>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  As a special exception, you have permission to link this program
 *  with the CGAL library and distribute executables, as long as you
 *  follow the requirements of the GNU GPL in regard to all of the
 *  software in the executable aside from CGAL.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 *
 */
#pragma once

#include <QAbstractTableModel>
#include <QHBoxLayout>
#include <QLabel>
#include <QModelIndex>
#include <QPushButton>
#include <QString>
#include <QTableView>
#include <QVariant>
#include <QWidget>
#include <boost/property_tree/ptree.hpp>
#include <set>
#include <string>
#include <vector>

#include "core/customizer/ParameterObject.h"
#include "core/customizer/ParameterSet.h"
#include "gui/qtgettext.h"  // IWYU pragma: keep

class ParameterTableModel : public QAbstractTableModel
{
  Q_OBJECT

public:
  static constexpr int kExportColumn = 0;
  static constexpr int kConfigurationColumn = 1;
  static constexpr int kFirstParamColumn = 2;

  explicit ParameterTableModel(QObject *parent = nullptr);

  void setSourceData(const ParameterObjects *parameters, ParameterSets *sets);
  void refresh();

  void notifyRowInserted(int row);
  void notifyRowRemoved(int row);
  void notifyRowRenamed(int row);
  void notifyParameterUpdated(int row, const std::string& paramName);

  int rowCount(const QModelIndex& parent = QModelIndex()) const override;
  int columnCount(const QModelIndex& parent = QModelIndex()) const override;
  QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
  bool setData(const QModelIndex& index, const QVariant& value, int role = Qt::EditRole) override;
  QVariant headerData(int section, Qt::Orientation orientation,
                      int role = Qt::DisplayRole) const override;
  Qt::ItemFlags flags(const QModelIndex& index) const override;

  bool isCellOverridden(int row, int col) const;
  int columnForParameter(const std::string& paramName) const;

  // Batch-export selection (column 0). Row 0 is the <design default> row.
  bool isRowChecked(int row) const;
  void setRowChecked(int row, bool checked);
  void setAllRowsChecked(bool checked);
  std::vector<int> checkedRows() const;
  int checkedRowCount() const;

  // Turns a configuration name into a safe file name component.
  static QString sanitizeFileComponent(const QString& name);

  static QString formatDefaultValue(const ParameterObject *parameter);
  static QString formatSetValue(const ParameterObject *parameter, const ParameterSet& set);
  static QString formatPropertyTreeValue(const ParameterObject *parameter,
                                          const boost::property_tree::ptree& encodedValue);
  static bool parseAndValidateValue(const ParameterObject *parameter, const QString& input,
                                      boost::property_tree::ptree& outValue, QString& errorReason);

signals:
  void configurationRenamed(int presetIndex, const QString& newName);
  void parameterCellEdited(int presetIndex, const QString& paramName);
  void exportSelectionChanged(int checkedCount);

private:
  void pruneCheckedNames();
  void emitExportCheckChanged(int row);

  const ParameterObjects *parameters_ = nullptr;
  ParameterSets *sets_ = nullptr;
  // Checked state is keyed by set name so it survives row insertion/removal.
  bool defaultRowChecked_ = false;
  std::set<std::string> checkedSetNames_;
};

class ParameterTableWidget : public QWidget
{
  Q_OBJECT

public:
  explicit ParameterTableWidget(QWidget *parent = nullptr);

  void setModelData(const ParameterObjects *parameters, ParameterSets *sets);
  void refresh();
  void setCurrentPresetRow(int presetIndex);

  void notifyRowInserted(int presetIndex);
  void notifyRowRemoved(int presetIndex);
  void notifyRowRenamed(int presetIndex);
  void notifyParameterUpdated(int presetIndex, const std::string& paramName);

  ParameterTableModel *tableModel() const { return model_; }
  QTableView *view() const { return tableView_; }

signals:
  void presetSelected(int presetIndex);
  void configurationRenamed(int presetIndex, const QString& newName);
  void parameterCellEdited(int presetIndex, const QString& paramName);
  void addConfigRequested();
  void duplicateConfigRequested(int presetIndex);
  void deleteConfigRequested(int presetIndex);
  void importCsvRequested();
  void exportCsvRequested();
  void batchExportRequested(const std::vector<int>& presetIndices);

private slots:
  void onCurrentRowChanged(const QModelIndex& current, const QModelIndex& previous);
  void onAddConfigClicked();
  void onDuplicateConfigClicked();
  void onDeleteConfigClicked();
  void onImportCsvClicked();
  void onExportCsvClicked();
  void onBatchExportClicked();
  void onHeaderSectionClicked(int section);
  void onExportSelectionChanged(int checkedCount);

private:
  void updateSummary();
  void updateToolbarButtons(int currentRow);
  void resizeColumnsToFit();
  int currentSelectedRow() const;

  ParameterTableModel *model_ = nullptr;
  QHBoxLayout *toolbarLayout_ = nullptr;
  QPushButton *addConfigButton_ = nullptr;
  QPushButton *duplicateConfigButton_ = nullptr;
  QPushButton *deleteConfigButton_ = nullptr;
  QPushButton *importCsvButton_ = nullptr;
  QPushButton *exportCsvButton_ = nullptr;
  QPushButton *batchExportButton_ = nullptr;
  QLabel *summaryLabel_ = nullptr;
  QTableView *tableView_ = nullptr;
  const ParameterObjects *parameters_ = nullptr;
  ParameterSets *sets_ = nullptr;
};
