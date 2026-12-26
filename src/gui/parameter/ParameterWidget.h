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

#include <QString>
#include <QTimer>
#include <QWidget>
#include <cstddef>
#include <map>
#include <string>
#include <vector>

#include "core/customizer/ParameterObject.h"
#include "core/customizer/ParameterSet.h"
#include "gui/parameter/ParameterTableWidget.h"
#include "gui/parameter/ParameterVirtualWidget.h"
#include "gui/qtgettext.h"  // IWYU pragma: keep
#include "ui_ParameterWidget.h"

class ParameterWidget : public QWidget, public Ui::ParameterWidget
{
  Q_OBJECT
private:
  ParameterSets sets;
  std::string source;
  ParameterObjects parameters;
  std::map<ParameterObject *, std::vector<ParameterVirtualWidget *>> widgets;

  QString invalidJsonFile;  // set if a json file was read that could not be parsed
  QString currentScadFile;
  QTimer autoPreviewTimer;
  bool modified = false;
  ParameterTableWidget *tableWidget = nullptr;
  ParameterSet pendingDesignDefaults;
  // Live sync: the editor text is re-parsed quietly shortly after typing stops,
  // so renamed/added/removed parameters show in the table without a preview.
  QTimer sourceSyncTimer;
  std::string pendingSourceText;
  std::string pendingSourceName;
  bool inSourceSync = false;
  // Renames typed in the editor whose uses still need renaming: original name -> new name.
  // Keyed by the original name so a rename typed in steps (a -> ab -> abc) is followed.
  std::map<std::string, std::string> typedRenames;
  bool typedRenameNeedsPreview = false;
  std::string pendingRevealName;  // see revealParameterWhenParsed()
  void revealPendingParameter();

public:
  ParameterWidget(QWidget *parent = nullptr);
  // Copies of the parameter sets for the given preset rows; row 0 yields an
  // empty set named "default", which applies the script defaults.
  std::vector<ParameterSet> configurationsForPresets(const std::vector<int>& presetIndices) const;
  // Script default values changed in the table or imported from CSV, waiting to be
  // written into the .scad source. Returns an empty set if there are none.
  ParameterSet takePendingDesignDefaults();
  void readFile(const QString& scadFile);
  void saveFile(const QString& scadFile);
  void saveBackupFile(const QString& scadFile);
  void removeBackupFile(const QString& scadFile);
  void setParameters(const SourceFile *sourceFile, const std::string& source);
  void applyParameters(SourceFile *sourceFile);
  // Called on every editor change; parses after a short pause.
  void scheduleSourceSync(const QString& text, const QString& filename);
  // Renames the remaining uses of parameters renamed by typing in the editor.
  // Returns `text` unchanged if there is nothing to do; `log` gets one line per
  // rename applied, `preview` is set if a preview already ran on the old text.
  QString finishTypedRenames(const QString& text, std::vector<std::string>& log, bool& preview);
  // After a parameter was added to the source: once the source is re-parsed, scroll the
  // table to its column. Logs a warning if it hasn't shown up a few seconds later.
  void revealParameterWhenParsed(const std::string& name);
  bool childHasFocus();
  bool isModified() const { return modified; }
  // The viewport saved with the model in its .json ("viewport" entry), if any.
  boost::optional<const boost::property_tree::ptree&> savedViewport() const
  {
    return sets.extra.get_child_optional("viewport");
  }
  // Written to the .json on the next saveFile().
  void setSavedViewport(const boost::property_tree::ptree& viewport)
  {
    sets.extra.put_child("viewport", viewport);
  }

public slots:
  void setModified(bool modified = true);
  void setFontFamilySize(const QString& fontfamily, uint fontsize);

protected slots:
  void autoPreview(bool immediate = false);
  void emitParametersChanged();
  void syncFromPendingSource();
  void on_comboBoxPreset_activated(int index);
  void onSetNameChanged();
  void on_addButton_clicked();
  void on_deleteButton_clicked();
  void onCollapseAll();
  void onExpandAll();
  void parameterModified(bool immediate);
  void loadSet(size_t index);
  void createSet(const QString& name);
  void updateSetEditability();
  void rebuildWidgets();
  void on_checkBoxAutoPreview_toggled(bool);
  void on_comboBoxDetails_currentIndexChanged(int);
  void onTablePresetSelected(int presetIndex);
  void onTableConfigurationRenamed(int presetIndex, const QString& newName);
  void onTableParameterEdited(int presetIndex, const QString& paramName);
  void onTableDesignDefaultEdited(const QString& paramName, const QString& value);
  void onTableAddConfig();
  void onTableDuplicateConfig(int presetIndex);
  void onTableDeleteConfig(int presetIndex);
  void onTableImportCsv();
  void onTableExportCsv();
  void onTableBatchExport(const std::vector<int>& presetIndices);
  void onTableHiddenParametersChanged();

signals:
  // emitted when the effective values of the parameters have changed,
  // and the model view can be updated
  void parametersChanged();
  // emitted when the sets that would be saved to the json file have changed,
  // and the parameter sets should be saved before closing
  void modificationChanged();
  // emitted when the user asks to render and export several configurations.
  // Each index is a preset row: 0 = script defaults, i = sets[i - 1].
  void batchExportRequested(const std::vector<int>& presetIndices);
  // emitted when script defaults were changed from the table, either by editing a
  // `<design default>` cell or by a CSV import with that row; the owner of the editor
  // should call takePendingDesignDefaults() and rewrite the script defaults.
  void designDefaultsChanged();
  // emitted when the user renames a parameter from the table; the owner of the editor
  // should rename the variable in the .scad source.
  void parameterRenameRequested(const QString& oldName, const QString& newName);
  // emitted when the user adds, edits or deletes a parameter from the table; the owner
  // of the editor should rewrite the .scad source.
  void parameterAddRequested();
  void parameterEditRequested(const QString& name);
  void parameterDeleteRequested(const QString& name);
  // emitted (queued) when a parameter was renamed by typing in the editor; the owner
  // should call finishTypedRenames() with the current editor text.
  void typedRenameDetected();

protected:
  struct ParameterGroup {
    QString name;
    std::vector<ParameterObject *> parameters;
  };
  std::vector<ParameterGroup> getParameterGroups();
  ParameterVirtualWidget *createParameterWidget(ParameterObject *parameter,
                                                DescriptionStyle descriptionStyle);
  QString getJsonFile(const QString& scadFile);
  void cleanSets();
  void deleteSetAt(int index);
  QString makeUniqueSetName(const QString& prefix, bool alwaysNumber = false) const;
};
