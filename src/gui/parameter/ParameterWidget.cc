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
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QLayoutItem>
#include <QMenu>
#include <QMessageBox>
#include <QSignalBlocker>
#include <QString>
#include <QToolButton>
#include <QWidget>
#include <cassert>
#include <cstddef>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "core/SourceFile.h"
#include "core/customizer/CommentParser.h"
#include "core/customizer/ParameterObject.h"
#include "gui/Preferences.h"
#include "gui/QSettingsCached.h"
#include "gui/parameter/GroupWidget.h"
#include "gui/parameter/ParameterCheckBox.h"
#include "gui/parameter/ParameterComboBox.h"
#include "gui/parameter/ParameterCsvCodec.h"
#include "gui/parameter/ParameterRenameDetector.h"
#include "gui/parameter/ParameterSourceRewriter.h"
#include "gui/parameter/ParameterSlider.h"
#include "gui/parameter/ParameterTableWidget.h"
#include "gui/parameter/ParameterSpinBox.h"
#include "gui/parameter/ParameterText.h"
#include "gui/parameter/ParameterVector.h"
#include "gui/parameter/ParameterVirtualWidget.h"
#include "openscad.h"
#include "utils/printutils.h"

namespace {

// Top-level entry of the parameter set file: names of the columns hidden in the table.
const char *const hiddenColumnsKey = "hiddenTableColumns";

// Silences Console output (parser errors while the user is mid-edit) for a scope.
class ScopedQuietOutput
{
public:
  ScopedQuietOutput()
    : handler_(outputhandler), handler2_(get_output_handler2()), data_(outputhandler_data)
  {
    set_output_handler(&ignore, nullptr, nullptr);
  }
  ~ScopedQuietOutput() { set_output_handler(handler_, handler2_, data_); }
  ScopedQuietOutput(const ScopedQuietOutput&) = delete;
  ScopedQuietOutput& operator=(const ScopedQuietOutput&) = delete;

private:
  static void ignore(const Message&, void *) {}
  OutputHandlerFunc *handler_;
  OutputHandlerFunc2 *handler2_;
  void *data_;
};

// What the table and Controls show of a parameter list; a change means the
// widgets must be rebuilt.
std::string parameterSignature(const ParameterObjects& parameters)
{
  std::string signature;
  for (const auto& parameter : parameters) {
    signature += parameter->name() + '' + std::to_string(static_cast<int>(parameter->type())) +
                 '' + ParameterCsvCodec::formatDefaultValue(parameter.get()).toStdString() +
                 '' + parameter->description() + '' + parameter->group() + '';
  }
  return signature;
}

}  // namespace

ParameterWidget::ParameterWidget(QWidget *parent) : QWidget(parent)
{
  setupUi(this);
  scrollAreaWidgetContents->layout()->setAlignment(Qt::AlignTop);

  // Open on the tab (Controls or Table) the user last chose.
  {
    const QSettingsCached settings;
    const int tab = settings.value("customizer/currentTab", 0).toInt();
    if (tab >= 0 && tab < tabWidgetCustomizer->count()) tabWidgetCustomizer->setCurrentIndex(tab);
  }
  connect(tabWidgetCustomizer, &QTabWidget::currentChanged, this, [](int index) {
    QSettingsCached settings;
    settings.setValue("customizer/currentTab", index);
  });

  tableWidget = new ParameterTableWidget(tabTable);
  tableTabLayout->addWidget(tableWidget);
  tableWidget->setModelData(&parameters, &sets);
  connect(tableWidget, &ParameterTableWidget::presetSelected, this,
          &ParameterWidget::onTablePresetSelected);
  connect(tableWidget, &ParameterTableWidget::configurationRenamed, this,
          &ParameterWidget::onTableConfigurationRenamed);
  connect(tableWidget, &ParameterTableWidget::parameterCellEdited, this,
          &ParameterWidget::onTableParameterEdited);
  connect(tableWidget, &ParameterTableWidget::designDefaultEdited, this,
          &ParameterWidget::onTableDesignDefaultEdited);
  connect(tableWidget, &ParameterTableWidget::parameterRenameRequested, this,
          &ParameterWidget::parameterRenameRequested);
  connect(tableWidget, &ParameterTableWidget::parameterAddRequested, this,
          &ParameterWidget::parameterAddRequested);
  connect(tableWidget, &ParameterTableWidget::parameterEditRequested, this,
          &ParameterWidget::parameterEditRequested);
  connect(tableWidget, &ParameterTableWidget::parameterDeleteRequested, this,
          &ParameterWidget::parameterDeleteRequested);
  connect(tableWidget, &ParameterTableWidget::addConfigRequested, this,
          &ParameterWidget::onTableAddConfig);
  connect(tableWidget, &ParameterTableWidget::duplicateConfigRequested, this,
          &ParameterWidget::onTableDuplicateConfig);
  connect(tableWidget, &ParameterTableWidget::deleteConfigRequested, this,
          &ParameterWidget::onTableDeleteConfig);
  connect(tableWidget, &ParameterTableWidget::importCsvRequested, this,
          &ParameterWidget::onTableImportCsv);
  connect(tableWidget, &ParameterTableWidget::exportCsvRequested, this,
          &ParameterWidget::onTableExportCsv);
  connect(tableWidget, &ParameterTableWidget::batchExportRequested, this,
          &ParameterWidget::onTableBatchExport);
  connect(tableWidget, &ParameterTableWidget::hiddenParametersChanged, this,
          &ParameterWidget::onTableHiddenParametersChanged);

  autoPreviewTimer.setInterval(1000);
  autoPreviewTimer.setSingleShot(true);

  sourceSyncTimer.setInterval(500);
  sourceSyncTimer.setSingleShot(true);
  connect(&sourceSyncTimer, &QTimer::timeout, this, &ParameterWidget::syncFromPendingSource);

  connect(&autoPreviewTimer, &QTimer::timeout, this, &ParameterWidget::emitParametersChanged);
  // connect(comboBoxPreset, &QComboBox::editTextChanged, this, &ParameterWidget::onSetNameChanged);

  auto *customizer_menu = new QMenu(this);
  parameterMenuButton->setMenu(customizer_menu);

  QAction *collapseAction = customizer_menu->addAction(_("Collapse All"));
  connect(collapseAction, &QAction::triggered, this, &ParameterWidget::onCollapseAll);

  QAction *expandAction = customizer_menu->addAction(_("Expand All"));
  connect(expandAction, &QAction::triggered, this, &ParameterWidget::onExpandAll);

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

  currentScadFile = scadFile;
  QString jsonFile = getJsonFile(scadFile);
  if (!std::filesystem::exists(jsonFile.toStdString()) || this->sets.readFile(jsonFile.toStdString())) {
    this->invalidJsonFile = QString();
  } else {
    this->invalidJsonFile = jsonFile;
  }

  for (const auto& set : this->sets) {
    comboBoxPreset->addItem(QString::fromStdString(set.name()));
  }

  std::set<std::string> hidden;
  if (const auto entry = sets.extra.get_child_optional(hiddenColumnsKey)) {
    for (const auto& name : *entry) hidden.insert(name.second.data());
  }
  tableWidget->setHiddenParameters(std::move(hidden));

  tableWidget->refresh();
  tableWidget->setCurrentPresetRow(comboBoxPreset->currentIndex());
}

// Write the json file if the parameter sets are not empty.
// This prevents creating unnecessary json files.
// If there are no parameter sets, remove a json file left over from earlier
// saves, so that deleted parameter sets don't come back on the next load.
// If the existing json file could not be read, ask before overwriting or
// deleting it.
void ParameterWidget::saveFile(const QString& scadFile)
{
  currentScadFile = scadFile;
  QString jsonFile = getJsonFile(scadFile);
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

  // No configurations and nothing else to keep (e.g. a saved viewport): no file.
  if (sets.empty() && sets.extra.empty()) {
    ParameterSets::removeFile(jsonFile.toStdString());
    return;
  }

  cleanSets();
  tableWidget->refresh();
  tableWidget->setCurrentPresetRow(comboBoxPreset->currentIndex());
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

  ParameterObjects newParameters = ParameterObjects::fromSourceFile(sourceFile);
  // Keep saved configurations attached to a parameter renamed in the source.
  const auto renames = ParameterRenameDetector::detect(this->parameters, newParameters);
  if (!renames.empty()) {
    const int moved = ParameterRenameDetector::applyToSets(sets, renames);
    for (const auto& rename : renames) {
      LOG("Parameter '%1$s' renamed to '%2$s'.", rename.from, rename.to);
    }
    if (moved > 0) {
      LOG("Moved %1$d saved configuration value(s) to the renamed parameter(s).", moved);
      setModified(true);
    }
    // A hidden column stays hidden under its new name.
    std::set<std::string> hidden = tableWidget->hiddenParameters();
    bool hiddenRenamed = false;
    for (const auto& rename : renames) {
      if (hidden.erase(rename.from) > 0) {
        hidden.insert(rename.to);
        hiddenRenamed = true;
      }
    }
    if (hiddenRenamed) {
      tableWidget->setHiddenParameters(std::move(hidden));
      onTableHiddenParametersChanged();
    }
    // A rename typed in the editor only changed the definition; its uses follow.
    for (const auto& rename : renames) {
      std::string origin = rename.from;
      for (auto it = typedRenames.begin(); it != typedRenames.end(); ++it) {
        if (it->second == rename.from) {
          origin = it->first;
          typedRenames.erase(it);
          break;
        }
      }
      if (origin != rename.to) typedRenames[origin] = rename.to;
    }
    typedRenameNeedsPreview = typedRenameNeedsPreview || !inSourceSync;
    emit typedRenameDetected();
  }
  this->parameters = std::move(newParameters);
  rebuildWidgets();
  loadSet(comboBoxPreset->currentIndex());
  tableWidget->refresh();
  tableWidget->setCurrentPresetRow(comboBoxPreset->currentIndex());
  revealPendingParameter();
}

void ParameterWidget::revealParameterWhenParsed(const std::string& name)
{
  pendingRevealName = name;
  QTimer::singleShot(3000, this, [this, name]() {
    if (pendingRevealName != name) return;  // already shown
    pendingRevealName.clear();
    LOG(message_group::Warning,
        "Parameter '%1$s' was added to the source, but the Customizer hasn't picked it up. "
        "Press F5 to preview; if it's still missing, check the line in the editor.",
        name);
  });
}

void ParameterWidget::revealPendingParameter()
{
  if (pendingRevealName.empty()) return;
  const int column = tableWidget->revealParameter(pendingRevealName);
  if (column < 0) return;  // not in this parse; the timer reports it if it never appears
  LOG("Parameter '%1$s' is now column %2$d of %3$d in the Table tab.", pendingRevealName,
      column - ParameterTableModel::kFirstParamColumn + 1, static_cast<int>(parameters.size()));
  pendingRevealName.clear();
}

void ParameterWidget::scheduleSourceSync(const QString& text, const QString& filename)
{
  pendingSourceText = text.toStdString();
  pendingSourceName = filename.toStdString();
  sourceSyncTimer.start();
}

void ParameterWidget::syncFromPendingSource()
{
  // Any edit disables the Customizer until its controls match the code again
  // (TabManager::setContentRenderState); a successful sync means they do.
  if (pendingSourceText == source) {
    setEnabled(true);
    return;
  }
  if (pendingSourceName.size() >= 3 &&
      pendingSourceName.compare(pendingSourceName.size() - 3, 3, ".py") == 0) {
    return;  // Python designs are only parsed by a preview.
  }

  SourceFile *parsed = nullptr;
  {
    const ScopedQuietOutput quiet;
    if (!parse(parsed, pendingSourceText, pendingSourceName, pendingSourceName, false)) {
      parsed = nullptr;
    }
  }
  if (!parsed) return;  // mid-edit syntax error; try again after the next change
  const std::unique_ptr<SourceFile> file(parsed);
  CommentParser::collectParameters(pendingSourceText, file.get());

  // Only rebuild when something the Customizer shows changed; the next preview
  // re-parses anyway.
  if (parameterSignature(ParameterObjects::fromSourceFile(file.get())) ==
      parameterSignature(parameters)) {
    setEnabled(true);
    return;
  }
  inSourceSync = true;
  setParameters(file.get(), pendingSourceText);
  inSourceSync = false;
  setEnabled(true);
}

QString ParameterWidget::finishTypedRenames(const QString& text, std::vector<std::string>& log,
                                            bool& preview)
{
  preview = false;
  std::string rewritten = text.toStdString();
  for (auto it = typedRenames.begin(); it != typedRenames.end();) {
    const auto result =
      ParameterSourceRewriter::renameRemainingUses(rewritten, it->first, it->second);
    if (!result.ok) {
      // Mid-edit (e.g. the old name is still defined, or the new name is not yet):
      // keep it for the next re-parse.
      ++it;
      continue;
    }
    if (result.replacements > 0) {
      rewritten = result.text;
      log.push_back("Renamed " + std::to_string(result.replacements) + " remaining use(s) of '" +
                    it->first + "' to '" + it->second + "'.");
    }
    it = typedRenames.erase(it);
  }
  if (!log.empty()) {
    preview = typedRenameNeedsPreview;
    typedRenameNeedsPreview = false;
  }
  return QString::fromStdString(rewritten);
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
  const int index = comboBoxPreset->currentIndex();
  comboBoxPreset->setItemText(index, comboBoxPreset->lineEdit()->text());
  sets[index - 1].setName(comboBoxPreset->currentText().toStdString());
  tableWidget->notifyRowRenamed(index);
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
    setModified();
  }
}

void ParameterWidget::on_deleteButton_clicked()
{
  deleteSetAt(comboBoxPreset->currentIndex());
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

void ParameterWidget::parameterModified(bool immediate)
{
  auto *widget = (ParameterVirtualWidget *)sender();
  ParameterObject *parameter = widget->getParameter();

  // When attempting to modify the design default, create a new set to edit.
  if (comboBoxPreset->currentIndex() == 0) {
    createSet(makeUniqueSetName(_("New set "), true));
  }

  size_t setIndex = comboBoxPreset->currentIndex() - 1;
  assert(setIndex < sets.size());
  sets[setIndex][parameter->name()] = parameter->exportValue();
  tableWidget->notifyParameterUpdated(comboBoxPreset->currentIndex(), parameter->name());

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
  tableWidget->setCurrentPresetRow(static_cast<int>(index));
}

void ParameterWidget::createSet(const QString& name)
{
  sets.push_back(parameters.exportValues(name.toStdString()));
  comboBoxPreset->addItem(name);
  comboBoxPreset->setCurrentIndex(comboBoxPreset->count() - 1);
  updateSetEditability();
  tableWidget->notifyRowInserted(comboBoxPreset->currentIndex());
}

void ParameterWidget::updateSetEditability()
{
  if (comboBoxPreset->currentIndex() == 0) {
    comboBoxPreset->setEditable(false);
    deleteButton->setEnabled(false);
  } else {
    if (!comboBoxPreset->isEditable()) {
      comboBoxPreset->setEditable(true);
      connect(comboBoxPreset->lineEdit(), &QLineEdit::textEdited, this,
              &ParameterWidget::onSetNameChanged);
    }
    deleteButton->setEnabled(true);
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
  const QFont font(fontFamily, fontSize);
  scrollArea->setFont(font);
  if (tableWidget) {
    tableWidget->setFont(font);
  }
}

void ParameterWidget::onTablePresetSelected(int presetIndex)
{
  if (presetIndex < 0 || presetIndex >= comboBoxPreset->count()) {
    return;
  }
  if (comboBoxPreset->currentIndex() != presetIndex) {
    comboBoxPreset->setCurrentIndex(presetIndex);
    loadSet(static_cast<size_t>(presetIndex));
    autoPreview(true);
  }
}

void ParameterWidget::onTableConfigurationRenamed(int presetIndex, const QString& newName)
{
  if (presetIndex <= 0 || presetIndex >= comboBoxPreset->count()) {
    return;
  }
  comboBoxPreset->setItemText(presetIndex, newName);
  setModified();
}

void ParameterWidget::onTableParameterEdited(int presetIndex, const QString& paramName)
{
  if (presetIndex <= 0 || static_cast<size_t>(presetIndex) > sets.size()) {
    return;
  }
  if (comboBoxPreset->currentIndex() != presetIndex) {
    comboBoxPreset->setCurrentIndex(presetIndex);
    loadSet(static_cast<size_t>(presetIndex));
  } else {
    const std::string key = paramName.toStdString();
    const ParameterSet& set = sets[static_cast<size_t>(presetIndex - 1)];
    const auto it = set.find(key);
    if (it != set.end()) {
      for (const auto& paramPtr : parameters) {
        if (paramPtr->name() == key) {
          paramPtr->importValue(it->second, true);
          if (widgets.count(paramPtr.get()) == 1) {
            for (ParameterVirtualWidget *widget : widgets[paramPtr.get()]) {
              widget->setValue();
            }
          }
          break;
        }
      }
    }
  }
  setModified();
  autoPreview(true);
}

void ParameterWidget::onTableAddConfig()
{
  bool ok = false;
  const QString suggestion = makeUniqueSetName(_("Config "), true);
  const QString result =
    QInputDialog::getText(this, _("Add configuration"), _("Enter configuration name:"),
                          QLineEdit::Normal, suggestion, &ok);
  if (!ok) {
    return;
  }

  const QString name = result.trimmed();
  const std::string nameUtf8 = name.toStdString();
  if (name.isEmpty() || name == QString(_("<design default>"))) {
    LOG(message_group::Warning, "Configuration name cannot be empty or reserved");
    return;
  }
  for (const auto& set : sets) {
    if (set.name() == nameUtf8) {
      LOG(message_group::Warning, "Configuration '%1$s' already exists", nameUtf8);
      return;
    }
  }

  parameters.reset();
  createSet(name);
  loadSet(static_cast<size_t>(comboBoxPreset->currentIndex()));
  setModified();
  autoPreview(true);
}

void ParameterWidget::onTableDuplicateConfig(int presetIndex)
{
  if (presetIndex < 0 || static_cast<size_t>(presetIndex) > sets.size()) {
    return;
  }

  if (presetIndex == 0) {
    const QString newName = makeUniqueSetName(QStringLiteral("Default_copy"));
    parameters.reset();
    createSet(newName);
  } else {
    ParameterSet copy = sets[static_cast<size_t>(presetIndex - 1)];
    const QString base = QString::fromStdString(copy.name()) + QStringLiteral("_copy");
    const QString newName = makeUniqueSetName(base);
    copy.setName(newName.toStdString());
    sets.push_back(std::move(copy));
    comboBoxPreset->addItem(newName);
    comboBoxPreset->setCurrentIndex(comboBoxPreset->count() - 1);
    updateSetEditability();
    tableWidget->notifyRowInserted(comboBoxPreset->currentIndex());
  }

  loadSet(static_cast<size_t>(comboBoxPreset->currentIndex()));
  setModified();
  autoPreview(true);
}

void ParameterWidget::onTableDeleteConfig(int presetIndex)
{
  if (presetIndex <= 0 || static_cast<size_t>(presetIndex) > sets.size()) {
    return;
  }
  deleteSetAt(presetIndex);
}

void ParameterWidget::onTableImportCsv()
{
  const QString defaultDir =
    currentScadFile.isEmpty() ? QString() : QFileInfo(currentScadFile).absolutePath();
  const QString filePath = QFileDialog::getOpenFileName(
    this, _("Import Configurations from CSV"), defaultDir, _("CSV Files (*.csv);;All Files (*)"));
  if (filePath.isEmpty()) {
    return;
  }

  const ParameterCsvCodec::ImportResult result =
    ParameterCsvCodec::importFromFile(filePath, parameters, sets);
  if (!result.ok) {
    LOG(message_group::Warning, "CSV import failed for '%1$s': %2$s", filePath.toStdString(),
        result.errorMessage.toStdString());
    QMessageBox::warning(this, _("Import CSV Failed"), result.errorMessage);
    return;
  }

  const QString previousSelection = comboBoxPreset->currentText();
  {
    const QSignalBlocker blocker(comboBoxPreset);
    comboBoxPreset->clear();
    comboBoxPreset->addItem(QString(_("<design default>")));
    for (const auto& set : sets) {
      comboBoxPreset->addItem(QString::fromStdString(set.name()));
    }
    int newIndex = comboBoxPreset->findText(previousSelection);
    if (newIndex < 0) {
      newIndex = sets.empty() ? 0 : 1;
    }
    comboBoxPreset->setCurrentIndex(newIndex);
  }

  loadSet(static_cast<size_t>(comboBoxPreset->currentIndex()));
  tableWidget->refresh();
  tableWidget->setCurrentPresetRow(comboBoxPreset->currentIndex());

  if (!currentScadFile.isEmpty()) {
    saveFile(currentScadFile);
    setModified(false);
  } else {
    setModified(true);
  }
  autoPreview(true);

  LOG("Imported CSV '%1$s': %2$d added, %3$d updated, %4$d skipped.", filePath.toStdString(),
      result.rowsAdded, result.rowsUpdated, result.rowsSkipped);

  if (result.hasDesignDefaults) {
    pendingDesignDefaults = result.designDefaults;
    emit designDefaultsChanged();
  }
}

void ParameterWidget::onTableDesignDefaultEdited(const QString& paramName, const QString& value)
{
  const std::string name = paramName.toStdString();
  for (const auto& parameter : parameters) {
    if (parameter->name() != name) continue;
    boost::property_tree::ptree encoded;
    QString errorReason;
    if (!ParameterTableModel::parseAndValidateValue(parameter.get(), value, encoded, errorReason)) {
      return;
    }
    pendingDesignDefaults[name] = encoded;
    emit designDefaultsChanged();
    return;
  }
}

ParameterSet ParameterWidget::takePendingDesignDefaults()
{
  ParameterSet defaults;
  std::swap(defaults, pendingDesignDefaults);
  return defaults;
}

void ParameterWidget::onTableExportCsv()
{
  QString defaultPath = QStringLiteral("configurations.csv");
  if (!currentScadFile.isEmpty()) {
    const QFileInfo fi(currentScadFile);
    defaultPath = fi.absolutePath() + QLatin1Char('/') + fi.completeBaseName() +
                  QStringLiteral(".csv");
  }

  const QString filePath = QFileDialog::getSaveFileName(
    this, _("Export Configurations to CSV"), defaultPath, _("CSV Files (*.csv);;All Files (*)"));
  if (filePath.isEmpty()) {
    return;
  }

  QString errorMessage;
  if (!ParameterCsvCodec::exportToFile(filePath, parameters, sets, errorMessage)) {
    LOG(message_group::Warning, "CSV export failed for '%1$s': %2$s", filePath.toStdString(),
        errorMessage.toStdString());
    QMessageBox::warning(this, _("Export CSV Failed"), errorMessage);
    return;
  }

  LOG("Exported %1$d configuration(s) to '%2$s'.", static_cast<int>(sets.size()),
      filePath.toStdString());
}

void ParameterWidget::onTableBatchExport(const std::vector<int>& presetIndices)
{
  if (!presetIndices.empty()) {
    emit batchExportRequested(presetIndices);
  }
}

void ParameterWidget::onTableHiddenParametersChanged()
{
  // Saved with the presets, so each model keeps its own table layout.
  boost::property_tree::ptree names;
  for (const auto& name : tableWidget->hiddenParameters()) {
    names.push_back({"", boost::property_tree::ptree(name)});
  }
  if (names.empty()) {
    sets.extra.erase(hiddenColumnsKey);
  } else {
    sets.extra.put_child(hiddenColumnsKey, names);
  }
  setModified();
}

std::vector<ParameterSet> ParameterWidget::configurationsForPresets(
  const std::vector<int>& presetIndices) const
{
  std::vector<ParameterSet> configurations;
  configurations.reserve(presetIndices.size());
  for (const int presetIndex : presetIndices) {
    if (presetIndex == 0) {
      // <design default>: an empty set makes every parameter fall back to its script default.
      ParameterSet defaults;
      defaults.setName("default");
      configurations.push_back(std::move(defaults));
    } else if (presetIndex > 0 && static_cast<size_t>(presetIndex) <= sets.size()) {
      configurations.push_back(sets[static_cast<size_t>(presetIndex - 1)]);
    }
  }
  return configurations;
}

void ParameterWidget::deleteSetAt(int index)
{
  assert(index > 0 && static_cast<size_t>(index) <= sets.size());
  int newIndex;
  if (index + 1 == comboBoxPreset->count()) {
    newIndex = index - 1;
  } else {
    newIndex = index + 1;
  }
  comboBoxPreset->setCurrentIndex(newIndex);
  loadSet(static_cast<size_t>(newIndex));

  comboBoxPreset->removeItem(index);
  sets.erase(sets.begin() + (index - 1));
  tableWidget->notifyRowRemoved(index);
  tableWidget->setCurrentPresetRow(comboBoxPreset->currentIndex());
  setModified();
  autoPreview(true);
}

QString ParameterWidget::makeUniqueSetName(const QString& prefix, bool alwaysNumber) const
{
  std::set<std::string> setNames;
  for (const auto& set : sets) {
    setNames.insert(set.name());
  }

  if (!alwaysNumber && setNames.count(prefix.toStdString()) == 0) {
    return prefix;
  }
  for (int i = alwaysNumber ? 1 : 2;; ++i) {
    const QString candidate = prefix + QString::number(i);
    if (setNames.count(candidate.toStdString()) == 0) {
      return candidate;
    }
  }
}
