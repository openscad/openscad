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
#include "gui/parameter/ParameterWidget.h"

#include <QAction>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QLayoutItem>
#include <QMenu>
#include <QFile>
#include <QMessageBox>
#include <QString>
#include <QStringList>
#include <QToolButton>
#include <QWidget>
#include <cassert>
#include <cstddef>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "core/customizer/ParameterObject.h"
#include "gui/Preferences.h"
#include "gui/parameter/GroupWidget.h"
#include "gui/parameter/ParameterCheckBox.h"
#include "gui/parameter/ParameterComboBox.h"
#include "gui/parameter/ParameterSlider.h"
#include "gui/parameter/ParameterSpinBox.h"
#include "gui/parameter/ParameterText.h"
#include "gui/parameter/ParameterVector.h"
#include "gui/parameter/ParameterVirtualWidget.h"

namespace {

QString sanitizePresetFileName(const QString& name)
{
  QString sanitized = name;
  sanitized.replace('/', '_');
  sanitized.replace('\\', '_');
  sanitized = sanitized.trimmed();
  return sanitized.isEmpty() ? QStringLiteral("preset") : sanitized;
}

QString formatConflictSummary(const std::vector<std::string>& conflicts)
{
  constexpr size_t MAX_LISTED = 5;
  QStringList names;
  for (size_t i = 0; i < conflicts.size() && i < MAX_LISTED; ++i) {
    names.push_back(QString::fromStdString(conflicts[i]));
  }
  QString summary = names.join(", ");
  if (conflicts.size() > MAX_LISTED) {
    summary += QString(_(" and %1 more")).arg(conflicts.size() - MAX_LISTED);
  }
  return summary;
}

}  // namespace

ParameterWidget::ParameterWidget(QWidget *parent) : QWidget(parent)
{
  setupUi(this);
  scrollAreaWidgetContents->layout()->setAlignment(Qt::AlignTop);

  autoPreviewTimer.setInterval(1000);
  autoPreviewTimer.setSingleShot(true);

  connect(&autoPreviewTimer, &QTimer::timeout, this, &ParameterWidget::emitParametersChanged);
  // connect(comboBoxPreset, &QComboBox::editTextChanged, this, &ParameterWidget::onSetNameChanged);

  auto *customizer_menu = new QMenu(this);
  parameterMenuButton->setMenu(customizer_menu);

  QAction *collapseAction = customizer_menu->addAction(_("Collapse All"));
  connect(collapseAction, &QAction::triggered, this, &ParameterWidget::onCollapseAll);

  QAction *expandAction = customizer_menu->addAction(_("Expand All"));
  connect(expandAction, &QAction::triggered, this, &ParameterWidget::onExpandAll);

  customizer_menu->addSeparator();

  exportPresetAction = customizer_menu->addAction(_("Export Preset..."));
  exportPresetAction->setEnabled(false);
  connect(exportPresetAction, &QAction::triggered, this, &ParameterWidget::onExportPreset);

  QAction *importPresetsAction = customizer_menu->addAction(_("Import Presets..."));
  connect(importPresetsAction, &QAction::triggered, this, &ParameterWidget::onImportPresets);

  QString fontfamily = GlobalPreferences::inst()->getValue("advanced/customizerFontFamily").toString();
  uint fontsize = GlobalPreferences::inst()->getValue("advanced/customizerFontSize").toUInt();
  setFontFamilySize(fontfamily, fontsize);

  connect(GlobalPreferences::inst(), &Preferences::customizerFontChanged, this,
          &ParameterWidget::setFontFamilySize);
}

// Can only be called before the initial setParameters().
void ParameterWidget::readFile(const QString& scadFile)
{
  assert(sets.empty());
  assert(parameters.empty());
  assert(widgets.empty());

  QString jsonFile = getJsonFile(scadFile);
  currentScadDir = QFileInfo(scadFile).absolutePath();
  if (!std::filesystem::exists(jsonFile.toStdString()) || this->sets.readFile(jsonFile.toStdString())) {
    this->invalidJsonFile = QString();
  } else {
    this->invalidJsonFile = jsonFile;
  }

  for (const auto& set : this->sets) {
    comboBoxPreset->addItem(QString::fromStdString(set.name()));
  }
}

// Write the json file if the parameter sets are not empty.
// This prevents creating unnecessary json files.
// If there are no parameter sets, remove a json file left over from earlier
// saves, so that deleted parameter sets don't come back on the next load.
// If the existing json file could not be read, ask before overwriting or
// deleting it.
void ParameterWidget::saveFile(const QString& scadFile)
{
  QString jsonFile = getJsonFile(scadFile);
  currentScadDir = QFileInfo(scadFile).absolutePath();
  if (jsonFile == this->invalidJsonFile) {
    if (sets.empty()) {
      QMessageBox deleteBox;
      deleteBox.setWindowTitle(_("Deleting last preset"));
      deleteBox.setText(QString(_("%1 was found, but was unreadable. Do you want to delete %1?"))
                          .arg(this->invalidJsonFile));
      deleteBox.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
      deleteBox.setDefaultButton(QMessageBox::No);
      if (deleteBox.exec() != QMessageBox::Yes) {
        return;
      }
    } else {
      QMessageBox overwriteBox;
      overwriteBox.setWindowTitle(_("Saving presets"));
      overwriteBox.setText(QString(_("%1 was found, but was unreadable. Do you want to overwrite %1?"))
                             .arg(this->invalidJsonFile));
      overwriteBox.setStandardButtons(QMessageBox::Save | QMessageBox::Cancel);
      overwriteBox.setDefaultButton(QMessageBox::Cancel);
      if (overwriteBox.exec() == QMessageBox::Cancel) {
        return;
      }
    }
    // The unreadable file is about to be replaced or removed, don't ask again.
    this->invalidJsonFile.clear();
  }

  if (sets.empty()) {
    ParameterSets::removeFile(jsonFile.toStdString());
    return;
  }

  cleanSets();
  sets.writeFile(jsonFile.toStdString());
}

void ParameterWidget::removeBackupFile(const QString& scadFile)
{
  QFile::remove(getJsonFile(scadFile));
}

void ParameterWidget::saveBackupFile(const QString& scadFile)
{
  if (sets.empty()) {
    return;
  }

  sets.writeFile(getJsonFile(scadFile).toStdString());
}

void ParameterWidget::setParameters(const SourceFile *sourceFile, const std::string& source)
{
  if (this->source == source) {
    return;
  }
  this->source = source;

  this->parameters = ParameterObjects::fromSourceFile(sourceFile);
  rebuildWidgets();
  loadSet(comboBoxPreset->currentIndex());
}

void ParameterWidget::applyParameters(SourceFile *sourceFile)
{
  this->parameters.apply(sourceFile);
}

bool ParameterWidget::childHasFocus()
{
  if (this->hasFocus()) {
    return true;
  }
  auto children = this->findChildren<QWidget *>();
  for (auto child : children) {
    if (child->hasFocus()) {
      return true;
    }
  }
  return false;
}

void ParameterWidget::setModified(bool modified)
{
  if (this->modified != modified) {
    this->modified = modified;
    emit modificationChanged();
  }
}

void ParameterWidget::emitParametersChanged()
{
  for (const auto& kvp : widgets) {
    for (ParameterVirtualWidget *widget : kvp.second) {
      widget->valueApplied();
    }
  }
  emit parametersChanged();
}

void ParameterWidget::autoPreview(bool immediate)
{
  autoPreviewTimer.stop();
  if (checkBoxAutoPreview->isChecked()) {
    if (immediate) {
      emitParametersChanged();
    } else {
      autoPreviewTimer.start();
    }
  }
}

void ParameterWidget::on_checkBoxAutoPreview_toggled(bool)
{
  autoPreview(true);
}

void ParameterWidget::on_comboBoxDetails_currentIndexChanged(int)
{
  rebuildWidgets();
}

void ParameterWidget::on_comboBoxPreset_activated(int index)
{
  loadSet(index);
  autoPreview(true);
}

void ParameterWidget::onSetNameChanged()
{
  assert(static_cast<size_t>(comboBoxPreset->count()) == sets.size() + 1);
  comboBoxPreset->setItemText(comboBoxPreset->currentIndex(), comboBoxPreset->lineEdit()->text());
  sets[comboBoxPreset->currentIndex() - 1].setName(comboBoxPreset->currentText().toStdString());
  setModified();
}

void ParameterWidget::on_addButton_clicked()
{
  bool ok = true;
  QString result =
    QInputDialog::getText(this, _("Create new set of parameter"), _("Enter name of the parameter set"),
                          QLineEdit::Normal, "", &ok);

  if (ok) {
    createSet(result.trimmed());
  }
  setModified();
}

void ParameterWidget::on_deleteButton_clicked()
{
  int index = comboBoxPreset->currentIndex();
  assert(index > 0);
  int newIndex;
  if (index + 1 == comboBoxPreset->count()) {
    newIndex = index - 1;
  } else {
    newIndex = index + 1;
  }
  comboBoxPreset->setCurrentIndex(newIndex);
  loadSet(newIndex);

  comboBoxPreset->removeItem(index);
  sets.erase(sets.begin() + (index - 1));
  setModified();
  autoPreview(true);
}

void ParameterWidget::onCollapseAll()
{
  for (GroupWidget *groupWidget : this->findChildren<GroupWidget *>()) {
    groupWidget->setExpanded(false);
  }
}

void ParameterWidget::onExpandAll()
{
  for (GroupWidget *groupWidget : this->findChildren<GroupWidget *>()) {
    groupWidget->setExpanded(true);
  }
}

void ParameterWidget::onExportPreset()
{
  const int index = comboBoxPreset->currentIndex();
  if (index <= 0 || static_cast<size_t>(index) > sets.size()) {
    return;
  }

  const ParameterSet& selected = sets[static_cast<size_t>(index - 1)];
  const QString defaultDir = currentScadDir.isEmpty() ? QDir::currentPath() : currentScadDir;
  const QString defaultPath =
    QDir(defaultDir).filePath(sanitizePresetFileName(QString::fromStdString(selected.name())) + ".json");

  QString filename =
    QFileDialog::getSaveFileName(this, _("Export Preset"), defaultPath, _("JSON Files (*.json)"));
  if (filename.isEmpty()) {
    return;
  }
  if (QFileInfo(filename).suffix().isEmpty()) {
    filename += ".json";
  }

  ParameterSets single;
  single.push_back(selected);
  if (!single.writeFile(filename.toStdString())) {
    QMessageBox::warning(this, _("Export Preset"),
                         QString(_("Could not write preset file '%1'.")).arg(filename));
  }
}

void ParameterWidget::onImportPresets()
{
  const QString defaultDir = currentScadDir.isEmpty() ? QDir::currentPath() : currentScadDir;
  const QString filename =
    QFileDialog::getOpenFileName(this, _("Import Presets"), defaultDir, _("JSON Files (*.json)"));
  if (filename.isEmpty()) {
    return;
  }

  ParameterSets imported;
  if (!imported.readFile(filename.toStdString())) {
    QMessageBox::warning(this, _("Import Presets"),
                         QString(_("Could not import presets from '%1'.")).arg(filename));
    return;
  }
  if (imported.empty()) {
    QMessageBox::information(this, _("Import Presets"),
                             QString(_("No presets were found in '%1'.")).arg(filename));
    return;
  }

  ParameterSetConflictPolicy policy = ParameterSetConflictPolicy::KeepBoth;
  const auto conflicts = sets.findConflictingNames(imported);
  if (!conflicts.empty()) {
    QMessageBox msgBox(this);
    msgBox.setIcon(QMessageBox::Question);
    msgBox.setWindowTitle(_("Import Presets"));
    msgBox.setText(
      QString(_("These preset names already exist: %1.\nHow would you like to import them?"))
        .arg(formatConflictSummary(conflicts)));
    QAbstractButton *replaceBtn = msgBox.addButton(_("Replace All"), QMessageBox::AcceptRole);
    QAbstractButton *keepBothBtn = msgBox.addButton(_("Keep Both"), QMessageBox::ActionRole);
    QAbstractButton *skipBtn = msgBox.addButton(_("Skip All"), QMessageBox::NoRole);
    QAbstractButton *cancelBtn = msgBox.addButton(QMessageBox::Cancel);
    msgBox.setEscapeButton(cancelBtn);
    msgBox.exec();

    QAbstractButton *clicked = msgBox.clickedButton();
    if (clicked == replaceBtn) {
      policy = ParameterSetConflictPolicy::Replace;
    } else if (clicked == keepBothBtn) {
      policy = ParameterSetConflictPolicy::KeepBoth;
    } else if (clicked == skipBtn) {
      policy = ParameterSetConflictPolicy::Skip;
    } else {
      return;
    }
  }

  const int prevIndex = comboBoxPreset->currentIndex();
  const std::optional<size_t> selectedIndex =
    (prevIndex > 0) ? std::optional<size_t>(static_cast<size_t>(prevIndex - 1)) : std::nullopt;
  const auto result = sets.merge(imported, policy, selectedIndex);

  while (static_cast<size_t>(comboBoxPreset->count()) < sets.size() + 1) {
    comboBoxPreset->addItem(QString::fromStdString(sets[comboBoxPreset->count() - 1].name()));
  }
  assert(static_cast<size_t>(comboBoxPreset->count()) == sets.size() + 1);

  if (result.added == 0 && result.replaced == 0) {
    return;
  }

  setModified();
  if (result.selectedReplaced) {
    loadSet(static_cast<size_t>(prevIndex));
    autoPreview(true);
  }
}

void ParameterWidget::parameterModified(bool immediate)
{
  auto *widget = (ParameterVirtualWidget *)sender();
  ParameterObject *parameter = widget->getParameter();

  // When attempting to modify the design default, create a new set to edit.
  if (comboBoxPreset->currentIndex() == 0) {
    std::set<std::string> setNames;
    for (const auto& set : this->sets) {
      setNames.insert(set.name());
    }

    QString name;
    for (int i = 1;; i++) {
      name = _("New set ") + QString::number(i);
      if (setNames.count(name.toStdString()) == 0) {
        break;
      }
    }
    createSet(name);
  }

  size_t setIndex = comboBoxPreset->currentIndex() - 1;
  assert(setIndex < sets.size());
  sets[setIndex][parameter->name()] = parameter->exportValue();

  assert(widgets.count(parameter) == 1);
  for (ParameterVirtualWidget *otherWidget : widgets[parameter]) {
    if (otherWidget != widget) {
      otherWidget->setValue();
    }
  }

  setModified();
  autoPreview(immediate);
}

void ParameterWidget::loadSet(size_t index)
{
  assert(index <= sets.size());
  if (index == 0) {
    parameters.reset();
  } else {
    parameters.importValues(sets[index - 1]);
  }

  updateSetEditability();

  for (const auto& pair : widgets) {
    for (ParameterVirtualWidget *widget : pair.second) {
      widget->setValue();
    }
  }
}

void ParameterWidget::createSet(const QString& name)
{
  sets.push_back(parameters.exportValues(name.toStdString()));
  comboBoxPreset->addItem(name);
  comboBoxPreset->setCurrentIndex(comboBoxPreset->count() - 1);
  updateSetEditability();
}

void ParameterWidget::updateSetEditability()
{
  if (comboBoxPreset->currentIndex() == 0) {
    comboBoxPreset->setEditable(false);
    deleteButton->setEnabled(false);
    if (exportPresetAction) {
      exportPresetAction->setEnabled(false);
    }
  } else {
    if (!comboBoxPreset->isEditable()) {
      comboBoxPreset->setEditable(true);
      connect(comboBoxPreset->lineEdit(), &QLineEdit::textEdited, this,
              &ParameterWidget::onSetNameChanged);
    }
    deleteButton->setEnabled(true);
    if (exportPresetAction) {
      exportPresetAction->setEnabled(true);
    }
  }
}

void ParameterWidget::rebuildWidgets()
{
  std::map<QString, bool> expandedGroups;
  for (GroupWidget *groupWidget : this->findChildren<GroupWidget *>()) {
    expandedGroups.emplace(groupWidget->title(), groupWidget->isExpanded());
  }

  widgets.clear();
  QLayout *layout = this->scrollAreaWidgetContents->layout();
  while (layout->count() > 0) {
    QLayoutItem *child = layout->takeAt(0);
    delete child->widget();
    delete child;
  }

  auto descriptionStyle = static_cast<DescriptionStyle>(comboBoxDetails->currentIndex());
  std::vector<ParameterGroup> parameterGroups = getParameterGroups();
  for (const auto& group : parameterGroups) {
    auto *groupWidget = new GroupWidget(group.name);
    for (ParameterObject *parameter : group.parameters) {
      ParameterVirtualWidget *parameterWidget = createParameterWidget(parameter, descriptionStyle);
      connect(parameterWidget, &ParameterVirtualWidget::changed, this,
              &ParameterWidget::parameterModified);
      if (!widgets.count(parameter)) {
        widgets[parameter] = {};
      }
      widgets[parameter].push_back(parameterWidget);
      groupWidget->addWidget(parameterWidget);
    }
    auto it = expandedGroups.find(group.name);
    groupWidget->setExpanded(it == expandedGroups.end() || it->second);
    layout->addWidget(groupWidget);
  }
}

std::vector<ParameterWidget::ParameterGroup> ParameterWidget::getParameterGroups()
{
  std::vector<ParameterWidget::ParameterGroup> output;
  std::map<std::string, size_t> groupIndices;
  std::vector<ParameterObject *> globalParameters;

  for (const std::unique_ptr<ParameterObject>& parameter : parameters) {
    std::string group = parameter->group();
    if (group == "Global") {
      globalParameters.push_back(parameter.get());
    } else if (group == "Hidden") {
      continue;
    } else {
      if (!groupIndices.count(group)) {
        groupIndices[group] = output.size();
        output.push_back({QString::fromStdString(group)});
      }
      output[groupIndices[group]].parameters.push_back(parameter.get());
    }
  }

  if (output.size() == 0 && globalParameters.size() > 0) {
    ParameterGroup global;
    global.name = "Global";
    global.parameters = std::move(globalParameters);
    output.push_back(std::move(global));
  } else {
    for (auto& group : output) {
      group.parameters.insert(group.parameters.end(), globalParameters.begin(), globalParameters.end());
    }
  }

  return output;
}

ParameterVirtualWidget *ParameterWidget::createParameterWidget(ParameterObject *parameter,
                                                               DescriptionStyle descriptionStyle)
{
  if (parameter->type() == ParameterObject::ParameterType::Bool) {
    return new ParameterCheckBox(this, static_cast<BoolParameter *>(parameter), descriptionStyle);
  } else if (parameter->type() == ParameterObject::ParameterType::String) {
    return new ParameterText(this, static_cast<StringParameter *>(parameter), descriptionStyle);
  } else if (parameter->type() == ParameterObject::ParameterType::Number) {
    auto *numberParameter = static_cast<NumberParameter *>(parameter);
    if (numberParameter->minimum && numberParameter->maximum) {
      return new ParameterSlider(this, numberParameter, descriptionStyle);
    } else {
      return new ParameterSpinBox(this, numberParameter, descriptionStyle);
    }
  } else if (parameter->type() == ParameterObject::ParameterType::Vector) {
    return new ParameterVector(this, static_cast<VectorParameter *>(parameter), descriptionStyle);
  } else if (parameter->type() == ParameterObject::ParameterType::Enum) {
    return new ParameterComboBox(this, static_cast<EnumParameter *>(parameter), descriptionStyle);
  } else {
    assert(false);
    throw std::runtime_error("Unsupported parameter widget type");
  }
}

QString ParameterWidget::getJsonFile(const QString& scadFile)
{
  std::filesystem::path p = scadFile.toStdString();
  return QString::fromStdString(p.replace_extension(".json").string());
}

// Remove set values that do not correspond to a parameter,
// or that cannot be parsed as such.
void ParameterWidget::cleanSets()
{
  std::map<std::string, ParameterObject *> namedParameters;
  for (const auto& parameter : parameters) {
    namedParameters[parameter->name()] = parameter.get();
  }

  for (ParameterSet& set : sets) {
    for (auto it = set.begin(); it != set.end();) {
      if (!namedParameters.count(it->first)) {
        it = set.erase(it);
      } else {
        if (namedParameters[it->first]->importValue(it->second, false)) {
          ++it;
        } else {
          it = set.erase(it);
        }
      }
    }
  }
}

void ParameterWidget::setFontFamilySize(const QString& fontFamily, uint fontSize)
{
  scrollArea->setFont(QFont(fontFamily, fontSize));
}
