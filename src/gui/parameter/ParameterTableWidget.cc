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
#include "gui/parameter/ParameterTableWidget.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QBrush>
#include <QColor>
#include <QFont>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QPalette>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <algorithm>
#include <cstddef>
#include <string>

#include "gui/parameter/ParameterCsvCodec.h"
#include "utils/printutils.h"

ParameterTableModel::ParameterTableModel(QObject *parent) : QAbstractTableModel(parent)
{
}

void ParameterTableModel::setSourceData(const ParameterObjects *parameters, ParameterSets *sets)
{
  beginResetModel();
  parameters_ = parameters;
  sets_ = sets;
  pruneCheckedNames();
  endResetModel();
  emit exportSelectionChanged(checkedRowCount());
}

void ParameterTableModel::refresh()
{
  beginResetModel();
  pruneCheckedNames();
  endResetModel();
  emit exportSelectionChanged(checkedRowCount());
}

void ParameterTableModel::notifyRowInserted(int row)
{
  if (row < 0) {
    return;
  }
  beginInsertRows(QModelIndex(), row, row);
  endInsertRows();
}

void ParameterTableModel::notifyRowRemoved(int row)
{
  if (row < 1) {
    return;
  }
  beginRemoveRows(QModelIndex(), row, row);
  endRemoveRows();
  pruneCheckedNames();
  emit exportSelectionChanged(checkedRowCount());
}

void ParameterTableModel::notifyRowRenamed(int row)
{
  if (row < 1 || row >= rowCount()) {
    return;
  }
  const QModelIndex idx = index(row, kConfigurationColumn);
  emit dataChanged(idx, idx, {Qt::DisplayRole, Qt::EditRole, Qt::ToolTipRole});
}

void ParameterTableModel::notifyParameterUpdated(int row, const std::string& paramName)
{
  if (row < 1 || row >= rowCount()) {
    return;
  }
  const int col = columnForParameter(paramName);
  if (col < kFirstParamColumn) {
    return;
  }
  const QModelIndex idx = index(row, col);
  emit dataChanged(idx, idx,
                   {Qt::DisplayRole, Qt::EditRole, Qt::FontRole, Qt::BackgroundRole});
}

int ParameterTableModel::rowCount(const QModelIndex& parent) const
{
  if (parent.isValid()) {
    return 0;
  }
  // Row 0 is always the pinned <design default> row; rows 1..N mirror ParameterSets.
  const int presetCount = sets_ ? static_cast<int>(sets_->size()) : 0;
  return 1 + presetCount;
}

int ParameterTableModel::columnCount(const QModelIndex& parent) const
{
  if (parent.isValid()) {
    return 0;
  }
  const int paramCount = parameters_ ? static_cast<int>(parameters_->size()) : 0;
  return kFirstParamColumn + paramCount;
}

QVariant ParameterTableModel::data(const QModelIndex& index, int role) const
{
  if (!index.isValid() || index.row() < 0 || index.row() >= rowCount() || index.column() < 0 ||
      index.column() >= columnCount()) {
    return {};
  }

  if (index.column() == kExportColumn) {
    if (role == Qt::CheckStateRole) {
      return isRowChecked(index.row()) ? Qt::Checked : Qt::Unchecked;
    }
    if (role == Qt::ToolTipRole) {
      return QString(_("Include this configuration in Batch Export"));
    }
    return {};
  }

  if (index.column() == kConfigurationColumn) {
    if (role == Qt::DisplayRole || role == Qt::EditRole) {
      if (index.row() == 0) {
        return QString(_("<design default>"));
      }
      return QString::fromStdString((*sets_)[static_cast<size_t>(index.row() - 1)].name());
    }
    if (role == Qt::ToolTipRole) {
      if (index.row() == 0) {
        return QString(_("Script default parameter values"));
      }
      return QString::fromStdString((*sets_)[static_cast<size_t>(index.row() - 1)].name());
    }
    if (role == Qt::FontRole && index.row() == 0) {
      QFont font;
      font.setItalic(true);
      return font;
    }
    return {};
  }

  if (!parameters_) {
    return {};
  }

  const size_t paramIndex = static_cast<size_t>(index.column() - kFirstParamColumn);
  const ParameterObject *parameter = (*parameters_)[paramIndex].get();

  if (role == Qt::DisplayRole || role == Qt::EditRole) {
    if (index.row() == 0) {
      return formatDefaultValue(parameter);
    }
    return formatSetValue(parameter, (*sets_)[static_cast<size_t>(index.row() - 1)]);
  }

  if (role == Qt::FontRole && isCellOverridden(index.row(), index.column())) {
    QFont font;
    font.setBold(true);
    return font;
  }

  if (role == Qt::BackgroundRole && isCellOverridden(index.row(), index.column())) {
    QColor tint = QApplication::palette().color(QPalette::Highlight);
    tint.setAlpha(36);
    return QBrush(tint);
  }

  if (role == Qt::ToolTipRole) {
    if (!parameter->description().empty()) {
      return QString::fromStdString(parameter->description());
    }
    return QString::fromStdString(parameter->name());
  }

  return {};
}

bool ParameterTableModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
  if (role == Qt::CheckStateRole && index.isValid() && index.column() == kExportColumn) {
    if (index.row() < 0 || index.row() >= rowCount()) {
      return false;
    }
    setRowChecked(index.row(), value.toInt() == Qt::Checked);
    return true;
  }

  if (role != Qt::EditRole || !index.isValid() || !sets_ || index.row() < 1 ||
      index.row() >= rowCount() || index.column() < 0 || index.column() >= columnCount()) {
    return false;
  }

  const size_t setIndex = static_cast<size_t>(index.row() - 1);

  if (index.column() == kConfigurationColumn) {
    const QString newName = value.toString().trimmed();
    const std::string newNameUtf8 = newName.toStdString();
    if (newName.isEmpty()) {
      LOG(message_group::Warning, "Configuration name cannot be empty");
      return false;
    }
    if (newName == QString(_("<design default>"))) {
      LOG(message_group::Warning, "Configuration name '%1$s' is reserved", newNameUtf8);
      return false;
    }
    if (newNameUtf8 == (*sets_)[setIndex].name()) {
      return false;
    }
    for (size_t i = 0; i < sets_->size(); ++i) {
      if (i != setIndex && (*sets_)[i].name() == newNameUtf8) {
        LOG(message_group::Warning, "Configuration '%1$s' already exists", newNameUtf8);
        return false;
      }
    }

    const bool wasChecked = checkedSetNames_.erase((*sets_)[setIndex].name()) > 0;
    (*sets_)[setIndex].setName(newNameUtf8);
    if (wasChecked) {
      checkedSetNames_.insert((*sets_)[setIndex].name());
    }
    emit dataChanged(index, index, {Qt::DisplayRole, Qt::EditRole, Qt::ToolTipRole});
    emit configurationRenamed(index.row(), QString::fromStdString((*sets_)[setIndex].name()));
    return true;
  }

  if (!parameters_) {
    return false;
  }

  const size_t paramIndex = static_cast<size_t>(index.column() - kFirstParamColumn);
  const ParameterObject *parameter = (*parameters_)[paramIndex].get();
  const QString input = value.toString();

  boost::property_tree::ptree parsedValue;
  QString errorReason;
  if (!parseAndValidateValue(parameter, input, parsedValue, errorReason)) {
    LOG(message_group::Warning, "Invalid value '%1$s' for parameter '%2$s': %3$s",
        input.toStdString(), parameter->name(), errorReason.toStdString());
    return false;
  }

  (*sets_)[setIndex][parameter->name()] = parsedValue;
  emit dataChanged(index, index,
                   {Qt::DisplayRole, Qt::EditRole, Qt::FontRole, Qt::BackgroundRole});
  emit parameterCellEdited(index.row(), QString::fromStdString(parameter->name()));
  return true;
}

QVariant ParameterTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
  if (orientation != Qt::Horizontal || section < 0 || section >= columnCount()) {
    return {};
  }

  if (section == kExportColumn) {
    if (role == Qt::DisplayRole) {
      return QString(_("Export"));
    }
    if (role == Qt::ToolTipRole) {
      return QString(_("Include in Batch Export (click header to toggle all)"));
    }
    return {};
  }

  if (section == kConfigurationColumn) {
    if (role == Qt::DisplayRole) {
      return QString(_("Configuration"));
    }
    if (role == Qt::ToolTipRole) {
      return QString(_("Parameter preset name"));
    }
    return {};
  }

  if (!parameters_) {
    return {};
  }

  const ParameterObject *parameter =
    (*parameters_)[static_cast<size_t>(section - kFirstParamColumn)].get();

  if (role == Qt::DisplayRole) {
    return QString::fromStdString(parameter->name());
  }

  if (role == Qt::ToolTipRole) {
    const QString group = QString::fromStdString(parameter->group());
    if (!parameter->description().empty()) {
      return QString("%1\n[%2]").arg(QString::fromStdString(parameter->description()), group);
    }
    return QString("[%1]").arg(group);
  }

  return {};
}

Qt::ItemFlags ParameterTableModel::flags(const QModelIndex& index) const
{
  if (!index.isValid()) {
    return Qt::NoItemFlags;
  }
  Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
  if (index.column() == kExportColumn) {
    return f | Qt::ItemIsUserCheckable;
  }
  if (index.row() >= 1) {
    f |= Qt::ItemIsEditable;
  }
  return f;
}

bool ParameterTableModel::isCellOverridden(int row, int col) const
{
  if (row < 1 || col < kFirstParamColumn || !parameters_ || !sets_) {
    return false;
  }
  const size_t setIndex = static_cast<size_t>(row - 1);
  const size_t paramIndex = static_cast<size_t>(col - kFirstParamColumn);
  if (setIndex >= sets_->size() || paramIndex >= parameters_->size()) {
    return false;
  }

  const ParameterObject *parameter = (*parameters_)[paramIndex].get();
  const ParameterSet& set = (*sets_)[setIndex];
  if (set.find(parameter->name()) == set.end()) {
    return false;
  }
  return formatSetValue(parameter, set) != formatDefaultValue(parameter);
}

int ParameterTableModel::columnForParameter(const std::string& paramName) const
{
  if (!parameters_) {
    return -1;
  }
  for (size_t i = 0; i < parameters_->size(); ++i) {
    if ((*parameters_)[i]->name() == paramName) {
      return kFirstParamColumn + static_cast<int>(i);
    }
  }
  return -1;
}

bool ParameterTableModel::isRowChecked(int row) const
{
  if (row == 0) {
    return defaultRowChecked_;
  }
  if (row < 1 || !sets_ || row > static_cast<int>(sets_->size())) {
    return false;
  }
  return checkedSetNames_.count((*sets_)[static_cast<size_t>(row - 1)].name()) > 0;
}

void ParameterTableModel::setRowChecked(int row, bool checked)
{
  if (row < 0 || row >= rowCount() || isRowChecked(row) == checked) {
    return;
  }
  if (row == 0) {
    defaultRowChecked_ = checked;
  } else {
    const std::string& name = (*sets_)[static_cast<size_t>(row - 1)].name();
    if (checked) {
      checkedSetNames_.insert(name);
    } else {
      checkedSetNames_.erase(name);
    }
  }
  emitExportCheckChanged(row);
  emit exportSelectionChanged(checkedRowCount());
}

void ParameterTableModel::setAllRowsChecked(bool checked)
{
  defaultRowChecked_ = checked;
  checkedSetNames_.clear();
  if (checked && sets_) {
    for (const auto& set : *sets_) {
      checkedSetNames_.insert(set.name());
    }
  }
  const int rows = rowCount();
  if (rows > 0) {
    emit dataChanged(index(0, kExportColumn), index(rows - 1, kExportColumn), {Qt::CheckStateRole});
  }
  emit exportSelectionChanged(checkedRowCount());
}

std::vector<int> ParameterTableModel::checkedRows() const
{
  std::vector<int> rows;
  const int count = rowCount();
  for (int row = 0; row < count; ++row) {
    if (isRowChecked(row)) {
      rows.push_back(row);
    }
  }
  return rows;
}

int ParameterTableModel::checkedRowCount() const
{
  return static_cast<int>(checkedRows().size());
}

void ParameterTableModel::pruneCheckedNames()
{
  if (!sets_) {
    checkedSetNames_.clear();
    return;
  }
  std::set<std::string> present;
  for (const auto& set : *sets_) {
    if (checkedSetNames_.count(set.name()) > 0) {
      present.insert(set.name());
    }
  }
  checkedSetNames_.swap(present);
}

void ParameterTableModel::emitExportCheckChanged(int row)
{
  const QModelIndex idx = index(row, kExportColumn);
  emit dataChanged(idx, idx, {Qt::CheckStateRole});
}

QString ParameterTableModel::sanitizeFileComponent(const QString& name)
{
  // Keep (Unicode) letters, digits, '-', '_' and '.'; collapse everything else to '_'.
  static const QRegularExpression unsafe(QStringLiteral(R"([^\p{L}\p{N}._-]+)"));
  QString result = name.trimmed();
  result.replace(unsafe, QStringLiteral("_"));
  // Avoid hidden files / relative path tricks and trailing dots (invalid on Windows).
  while (result.startsWith('.') || result.startsWith('_')) {
    result.remove(0, 1);
  }
  while (result.endsWith('.') || result.endsWith('_')) {
    result.chop(1);
  }
  if (result.isEmpty()) {
    result = QStringLiteral("config");
  }
  return result;
}

QString ParameterTableModel::formatDefaultValue(const ParameterObject *parameter)
{
  return ParameterCsvCodec::formatDefaultValue(parameter);
}

QString ParameterTableModel::formatSetValue(const ParameterObject *parameter,
                                            const ParameterSet& set)
{
  return ParameterCsvCodec::formatSetValue(parameter, set);
}

QString ParameterTableModel::formatPropertyTreeValue(
  const ParameterObject *parameter, const boost::property_tree::ptree& encodedValue)
{
  return ParameterCsvCodec::formatPropertyTreeValue(parameter, encodedValue);
}

bool ParameterTableModel::parseAndValidateValue(const ParameterObject *parameter,
                                                const QString& input,
                                                boost::property_tree::ptree& outValue,
                                                QString& errorReason)
{
  return ParameterCsvCodec::parseAndValidateValue(parameter, input, outValue, errorReason);
}

ParameterTableWidget::ParameterTableWidget(QWidget *parent) : QWidget(parent)
{
  model_ = new ParameterTableModel(this);

  auto *mainLayout = new QVBoxLayout(this);
  mainLayout->setContentsMargins(0, 4, 0, 0);
  mainLayout->setSpacing(4);

  toolbarLayout_ = new QHBoxLayout();
  toolbarLayout_->setContentsMargins(4, 0, 4, 0);
  toolbarLayout_->setSpacing(4);

  addConfigButton_ = new QPushButton(QString(_("+ Add Config")), this);
  addConfigButton_->setToolTip(QString(_("Create a new parameter configuration")));
  toolbarLayout_->addWidget(addConfigButton_);

  duplicateConfigButton_ = new QPushButton(QString(_("Duplicate")), this);
  duplicateConfigButton_->setToolTip(QString(_("Duplicate the selected configuration")));
  toolbarLayout_->addWidget(duplicateConfigButton_);

  deleteConfigButton_ = new QPushButton(QString(_("Delete")), this);
  deleteConfigButton_->setToolTip(QString(_("Delete the selected configuration")));
  deleteConfigButton_->setEnabled(false);
  toolbarLayout_->addWidget(deleteConfigButton_);

  importCsvButton_ = new QPushButton(QString(_("Import CSV...")), this);
  importCsvButton_->setToolTip(QString(_("Import parameter configurations from a CSV file")));
  toolbarLayout_->addWidget(importCsvButton_);

  exportCsvButton_ = new QPushButton(QString(_("Export CSV...")), this);
  exportCsvButton_->setToolTip(QString(_("Export parameter configurations to a CSV file")));
  toolbarLayout_->addWidget(exportCsvButton_);

  batchExportButton_ = new QPushButton(QString(_("Batch Export...")), this);
  batchExportButton_->setToolTip(
    QString(_("Render every checked configuration and export it to a mesh file")));
  batchExportButton_->setEnabled(false);
  toolbarLayout_->addWidget(batchExportButton_);

  summaryLabel_ = new QLabel(this);
  toolbarLayout_->addStretch(1);
  toolbarLayout_->addWidget(summaryLabel_);
  mainLayout->addLayout(toolbarLayout_);

  tableView_ = new QTableView(this);
  tableView_->setModel(model_);
  tableView_->setSelectionBehavior(QAbstractItemView::SelectRows);
  tableView_->setSelectionMode(QAbstractItemView::SingleSelection);
  tableView_->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed |
                              QAbstractItemView::AnyKeyPressed);
  tableView_->setAlternatingRowColors(true);
  tableView_->setWordWrap(false);
  tableView_->verticalHeader()->hide();
  tableView_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
  tableView_->horizontalHeader()->setStretchLastSection(false);
  mainLayout->addWidget(tableView_);

  connect(model_, &ParameterTableModel::configurationRenamed, this,
          &ParameterTableWidget::configurationRenamed);
  connect(model_, &ParameterTableModel::parameterCellEdited, this,
          &ParameterTableWidget::parameterCellEdited);
  connect(tableView_->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
          &ParameterTableWidget::onCurrentRowChanged);
  connect(addConfigButton_, &QPushButton::clicked, this, &ParameterTableWidget::onAddConfigClicked);
  connect(duplicateConfigButton_, &QPushButton::clicked, this,
          &ParameterTableWidget::onDuplicateConfigClicked);
  connect(deleteConfigButton_, &QPushButton::clicked, this,
          &ParameterTableWidget::onDeleteConfigClicked);
  connect(importCsvButton_, &QPushButton::clicked, this,
          &ParameterTableWidget::onImportCsvClicked);
  connect(exportCsvButton_, &QPushButton::clicked, this,
          &ParameterTableWidget::onExportCsvClicked);
  connect(batchExportButton_, &QPushButton::clicked, this,
          &ParameterTableWidget::onBatchExportClicked);
  connect(model_, &ParameterTableModel::exportSelectionChanged, this,
          &ParameterTableWidget::onExportSelectionChanged);
  connect(tableView_->horizontalHeader(), &QHeaderView::sectionClicked, this,
          &ParameterTableWidget::onHeaderSectionClicked);

  updateSummary();
  updateToolbarButtons(0);
}

void ParameterTableWidget::setModelData(const ParameterObjects *parameters, ParameterSets *sets)
{
  parameters_ = parameters;
  sets_ = sets;
  model_->setSourceData(parameters, sets);
  updateSummary();
  resizeColumnsToFit();
  updateToolbarButtons(currentSelectedRow());
}

void ParameterTableWidget::refresh()
{
  const int prevRow = currentSelectedRow();

  model_->refresh();
  updateSummary();
  resizeColumnsToFit();

  if (prevRow >= 0 && prevRow < model_->rowCount()) {
    setCurrentPresetRow(prevRow);
  } else {
    updateToolbarButtons(-1);
  }
}

void ParameterTableWidget::setCurrentPresetRow(int presetIndex)
{
  if (!tableView_->selectionModel()) {
    return;
  }
  const QSignalBlocker blocker(tableView_->selectionModel());
  if (presetIndex < 0 || presetIndex >= model_->rowCount()) {
    tableView_->clearSelection();
    updateToolbarButtons(-1);
    return;
  }
  const QModelIndex idx = model_->index(presetIndex, ParameterTableModel::kConfigurationColumn);
  tableView_->selectionModel()->setCurrentIndex(
    idx, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
  updateToolbarButtons(presetIndex);
}

void ParameterTableWidget::notifyRowInserted(int presetIndex)
{
  model_->notifyRowInserted(presetIndex);
  updateSummary();
  setCurrentPresetRow(presetIndex);
}

void ParameterTableWidget::notifyRowRemoved(int presetIndex)
{
  model_->notifyRowRemoved(presetIndex);
  updateSummary();
  updateToolbarButtons(currentSelectedRow());
}

void ParameterTableWidget::notifyRowRenamed(int presetIndex)
{
  model_->notifyRowRenamed(presetIndex);
}

void ParameterTableWidget::notifyParameterUpdated(int presetIndex, const std::string& paramName)
{
  model_->notifyParameterUpdated(presetIndex, paramName);
}

void ParameterTableWidget::onCurrentRowChanged(const QModelIndex& current,
                                               const QModelIndex& previous)
{
  if (!current.isValid()) {
    updateToolbarButtons(-1);
    return;
  }
  const int row = current.row();
  updateToolbarButtons(row);
  if (row != previous.row()) {
    emit presetSelected(row);
  }
}

void ParameterTableWidget::onAddConfigClicked()
{
  emit addConfigRequested();
}

void ParameterTableWidget::onDuplicateConfigClicked()
{
  const int row = currentSelectedRow();
  emit duplicateConfigRequested(row >= 0 ? row : 0);
}

void ParameterTableWidget::onDeleteConfigClicked()
{
  const int row = currentSelectedRow();
  if (row >= 1) {
    emit deleteConfigRequested(row);
  }
}

void ParameterTableWidget::onImportCsvClicked()
{
  emit importCsvRequested();
}

void ParameterTableWidget::onExportCsvClicked()
{
  emit exportCsvRequested();
}

void ParameterTableWidget::onBatchExportClicked()
{
  const std::vector<int> rows = model_->checkedRows();
  if (!rows.empty()) {
    emit batchExportRequested(rows);
  }
}

void ParameterTableWidget::onHeaderSectionClicked(int section)
{
  if (section != ParameterTableModel::kExportColumn) {
    return;
  }
  // Toggle all: check everything unless everything is already checked.
  model_->setAllRowsChecked(model_->checkedRowCount() < model_->rowCount());
}

void ParameterTableWidget::onExportSelectionChanged(int checkedCount)
{
  if (batchExportButton_) {
    batchExportButton_->setEnabled(checkedCount > 0);
  }
}

int ParameterTableWidget::currentSelectedRow() const
{
  const QItemSelectionModel *sel = tableView_->selectionModel();
  if (!sel || !sel->currentIndex().isValid()) {
    return -1;
  }
  return sel->currentIndex().row();
}

void ParameterTableWidget::updateSummary()
{
  const int presetCount = sets_ ? static_cast<int>(sets_->size()) : 0;
  const int paramCount = parameters_ ? static_cast<int>(parameters_->size()) : 0;
  summaryLabel_->setText(QString(_("%1 configs, %2 params")).arg(presetCount).arg(paramCount));
}

void ParameterTableWidget::updateToolbarButtons(int currentRow)
{
  if (duplicateConfigButton_) {
    duplicateConfigButton_->setEnabled(currentRow >= 0 && currentRow < model_->rowCount());
  }
  if (deleteConfigButton_) {
    deleteConfigButton_->setEnabled(currentRow >= 1 && currentRow < model_->rowCount());
  }
}

void ParameterTableWidget::resizeColumnsToFit()
{
  tableView_->resizeColumnsToContents();
  constexpr int kMinColWidth = 80;
  constexpr int kMaxColWidth = 260;
  const int cols = model_->columnCount();
  for (int col = 0; col < cols; ++col) {
    const int current = tableView_->columnWidth(col);
    tableView_->setColumnWidth(col, std::clamp(current + 12, kMinColWidth, kMaxColWidth));
  }
}
