#include "gui/TabManager.h"

#include <QApplication>
#include <QStringBuilder>
#include <string>
#include <tuple>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QKeyCombination>
#include <QStringConverter>
#endif
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>
#include <Qsci/qscicommand.h>
#include <Qsci/qscicommandset.h>

#include <QByteArray>
#include <QClipboard>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QPoint>
#include <QPushButton>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QShortcut>
#include <QStringList>
#include <QTabBar>
#include <QTextStream>
#include <QTimer>
#include <QWidget>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <sstream>
#include <vector>
#include <utility>

#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS) && !defined(Q_OS_WASM)
#include <unistd.h>
#endif

#include "gui/Editor.h"
#include "gui/ImportUtils.h"
#include <boost/algorithm/string/predicate.hpp>
#include "gui/MainWindow.h"
#include "gui/OpenSCADApp.h"
#include "gui/Preferences.h"
#include "gui/QSettingsCached.h"
#include "gui/ScintillaEditor.h"
#include "gui/UnsavedChangesDialog.h"
#include "utils/printutils.h"
#include <genlang/genlang.h>
#ifdef ENABLE_PYTHON
#include "python/python_public.h"
#endif

#include <algorithm>

namespace {
uint64_t sessionDirtyGenerationValue = 0;
bool sessionSaveWarningShown = false;
bool skipSessionSaveOnQuit = false;
bool sessionSavedForShutdown = false;

QString untitledBasenameForLanguage(int language)
{
#ifdef ENABLE_PYTHON
  return (language == LANG_PYTHON) ? QStringLiteral("Untitled.py") : QStringLiteral("Untitled.scad");
#else
  (void)language;
  return QStringLiteral("Untitled.scad");
#endif
}

QString initialPathForSaveDialog(const QString& filepath, int language)
{
  if (!filepath.isEmpty()) {
    return filepath;
  }
  QSettingsCached settings;
  QString dir = settings.value(QStringLiteral("lastOpenDirName")).toString();
  if (dir.isEmpty()) {
    dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
  }
  if (dir.isEmpty()) {
    dir = QDir::homePath();
  }
  return QDir(dir).filePath(untitledBasenameForLanguage(language));
}

/** Synthetic path prefix for session-restore window plumbing; not a filesystem path. */
inline bool isSessionLaunchTokenPath(const QString& path)
{
  return path.startsWith(QStringLiteral(":session:"));
}

/** Path stored in session JSON (never persist internal launch tokens). */
QString normalizedSessionFilepathForJson(const QString& filepath)
{
  if (isSessionLaunchTokenPath(filepath)) {
    return {};
  }
  return filepath;
}

QString exportFormatIdentifier(FileFormat format)
{
#ifdef ENABLE_CGAL
  if (format == FileFormat::PS) return QStringLiteral("ps");
#endif
  return QString::fromStdString(fileformat::info(format).identifier);
}

bool exportFormatFromIdentifier(const QString& id, FileFormat& format)
{
#ifdef ENABLE_CGAL
  if (id == QStringLiteral("ps")) {
    format = FileFormat::PS;
    return true;
  }
#endif
  if (!fileformat::fromIdentifier(id.toStdString(), format)) return false;

  // Ignore formats that are compiled out / not offered by the Export UI in this build.
  switch (format) {
#ifdef ENABLE_LIB3MF
  case FileFormat::_3MF:
#endif
#ifdef ENABLE_CGAL
  case FileFormat::PS:
#endif
  case FileFormat::ASCII_STL:
  case FileFormat::BINARY_STL:
  case FileFormat::OBJ:
  case FileFormat::POV:
  case FileFormat::OFF:
  case FileFormat::WRL:
  case FileFormat::STEP:
  case FileFormat::GCODE:
  case FileFormat::DXF:
  case FileFormat::SVG:
  case FileFormat::CSG:
  case FileFormat::PDF:
  case FileFormat::PNG:        return true;
  default:                     return false;
  }
}

QJsonObject lastExportOptionsToJson(const EditorInterface::LastExport& state)
{
  QJsonObject options;
  if (state.optionsPdf) {
    const auto& o = *state.optionsPdf;
    QJsonObject pdf;
    pdf.insert(QStringLiteral("showScale"), o.showScale);
    pdf.insert(QStringLiteral("showScaleMsg"), o.showScaleMsg);
    pdf.insert(QStringLiteral("showGrid"), o.showGrid);
    pdf.insert(QStringLiteral("gridSize"), o.gridSize);
    pdf.insert(QStringLiteral("showDesignFilename"), o.showDesignFilename);
    pdf.insert(QStringLiteral("orientation"), static_cast<int>(o.orientation));
    pdf.insert(QStringLiteral("paperSize"), static_cast<int>(o.paperSize));
    pdf.insert(QStringLiteral("addMetaData"), o.addMetaData);
    pdf.insert(QStringLiteral("metaDataTitle"), QString::fromStdString(o.metaDataTitle));
    pdf.insert(QStringLiteral("metaDataAuthor"), QString::fromStdString(o.metaDataAuthor));
    pdf.insert(QStringLiteral("metaDataSubject"), QString::fromStdString(o.metaDataSubject));
    pdf.insert(QStringLiteral("metaDataKeywords"), QString::fromStdString(o.metaDataKeywords));
    pdf.insert(QStringLiteral("fill"), o.fill);
    pdf.insert(QStringLiteral("fillColor"), QString::fromStdString(o.fillColor));
    pdf.insert(QStringLiteral("stroke"), o.stroke);
    pdf.insert(QStringLiteral("strokeColor"), QString::fromStdString(o.strokeColor));
    pdf.insert(QStringLiteral("strokeWidth"), o.strokeWidth);
    options.insert(QStringLiteral("pdf"), pdf);
  }
  if (state.options3mf) {
    const auto& o = *state.options3mf;
    QJsonObject mf;
    mf.insert(QStringLiteral("colorMode"), static_cast<int>(o.colorMode));
    mf.insert(QStringLiteral("unit"), static_cast<int>(o.unit));
    mf.insert(QStringLiteral("color"), QString::fromStdString(o.color));
    mf.insert(QStringLiteral("materialType"), static_cast<int>(o.materialType));
    mf.insert(QStringLiteral("decimalPrecision"), o.decimalPrecision);
    mf.insert(QStringLiteral("addMetaData"), o.addMetaData);
    mf.insert(QStringLiteral("metaDataTitle"), QString::fromStdString(o.metaDataTitle));
    mf.insert(QStringLiteral("metaDataDesigner"), QString::fromStdString(o.metaDataDesigner));
    mf.insert(QStringLiteral("metaDataDescription"), QString::fromStdString(o.metaDataDescription));
    mf.insert(QStringLiteral("metaDataCopyright"), QString::fromStdString(o.metaDataCopyright));
    mf.insert(QStringLiteral("metaDataLicenseTerms"), QString::fromStdString(o.metaDataLicenseTerms));
    mf.insert(QStringLiteral("metaDataRating"), QString::fromStdString(o.metaDataRating));
    options.insert(QStringLiteral("3mf"), mf);
  }
  if (state.optionsSvg) {
    const auto& o = *state.optionsSvg;
    QJsonObject svg;
    svg.insert(QStringLiteral("fill"), o.fill);
    svg.insert(QStringLiteral("fillColor"), QString::fromStdString(o.fillColor));
    svg.insert(QStringLiteral("stroke"), o.stroke);
    svg.insert(QStringLiteral("strokeColor"), QString::fromStdString(o.strokeColor));
    svg.insert(QStringLiteral("strokeWidth"), o.strokeWidth);
    options.insert(QStringLiteral("svg"), svg);
  }
  if (state.optionsGcode) {
    const auto& o = *state.optionsGcode;
    QJsonObject gc;
    gc.insert(QStringLiteral("feedrate"), o.feedrate);
    gc.insert(QStringLiteral("laserpower"), o.laserpower);
    gc.insert(QStringLiteral("lasermode"), o.lasermode);
    gc.insert(QStringLiteral("initCode"), QString::fromStdString(o.initCode));
    gc.insert(QStringLiteral("exitCode"), QString::fromStdString(o.exitCode));
    options.insert(QStringLiteral("gcode"), gc);
  }
  return options;
}

QJsonObject lastExportToJson(const EditorInterface::LastExport& state)
{
  QJsonObject obj;
  obj.insert(QStringLiteral("path"), state.path);
  obj.insert(QStringLiteral("format"), exportFormatIdentifier(state.format));
  const QJsonObject options = lastExportOptionsToJson(state);
  if (!options.isEmpty()) {
    obj.insert(QStringLiteral("options"), options);
  }
  return obj;
}

void applyLastExportFromJson(EditorInterface *edt, const QJsonObject& obj)
{
  if (!edt || obj.isEmpty()) return;
  const QString path = obj.value(QStringLiteral("path")).toString();
  const QString formatId = obj.value(QStringLiteral("format")).toString();
  FileFormat format = FileFormat::ASCII_STL;
  if (path.isEmpty() || !exportFormatFromIdentifier(formatId, format)) return;

  EditorInterface::LastExport state;
  state.path = path;
  state.format = format;

  const QJsonObject options = obj.value(QStringLiteral("options")).toObject();
  if (options.contains(QStringLiteral("pdf"))) {
    const QJsonObject pdf = options.value(QStringLiteral("pdf")).toObject();
    auto o = std::make_shared<ExportPdfOptions>(*ExportPdfOptions::fromSettings());
    o->showScale = pdf.value(QStringLiteral("showScale")).toBool(o->showScale);
    o->showScaleMsg = pdf.value(QStringLiteral("showScaleMsg")).toBool(o->showScaleMsg);
    o->showGrid = pdf.value(QStringLiteral("showGrid")).toBool(o->showGrid);
    o->gridSize = pdf.value(QStringLiteral("gridSize")).toDouble(o->gridSize);
    o->showDesignFilename =
      pdf.value(QStringLiteral("showDesignFilename")).toBool(o->showDesignFilename);
    {
      const int orientation =
        pdf.value(QStringLiteral("orientation")).toInt(static_cast<int>(o->orientation));
      if (orientation >= static_cast<int>(ExportPdfPaperOrientation::AUTO) &&
          orientation <= static_cast<int>(ExportPdfPaperOrientation::LANDSCAPE)) {
        o->orientation = static_cast<ExportPdfPaperOrientation>(orientation);
      }
      const int paperSize = pdf.value(QStringLiteral("paperSize")).toInt(static_cast<int>(o->paperSize));
      if (paperSize >= static_cast<int>(ExportPdfPaperSize::A6) &&
          paperSize <= static_cast<int>(ExportPdfPaperSize::TABLOID)) {
        o->paperSize = static_cast<ExportPdfPaperSize>(paperSize);
      }
    }
    o->addMetaData = pdf.value(QStringLiteral("addMetaData")).toBool(o->addMetaData);
    o->metaDataTitle = pdf.value(QStringLiteral("metaDataTitle")).toString().toStdString();
    o->metaDataAuthor = pdf.value(QStringLiteral("metaDataAuthor")).toString().toStdString();
    o->metaDataSubject = pdf.value(QStringLiteral("metaDataSubject")).toString().toStdString();
    o->metaDataKeywords = pdf.value(QStringLiteral("metaDataKeywords")).toString().toStdString();
    o->fill = pdf.value(QStringLiteral("fill")).toBool(o->fill);
    o->fillColor = pdf.value(QStringLiteral("fillColor")).toString().toStdString();
    o->stroke = pdf.value(QStringLiteral("stroke")).toBool(o->stroke);
    o->strokeColor = pdf.value(QStringLiteral("strokeColor")).toString().toStdString();
    o->strokeWidth = pdf.value(QStringLiteral("strokeWidth")).toDouble(o->strokeWidth);
    state.optionsPdf = o;
  }
  if (options.contains(QStringLiteral("3mf"))) {
    const QJsonObject mf = options.value(QStringLiteral("3mf")).toObject();
    auto o = std::make_shared<Export3mfOptions>(*Export3mfOptions::fromSettings());
    {
      const int colorMode = mf.value(QStringLiteral("colorMode")).toInt(static_cast<int>(o->colorMode));
      if (colorMode >= static_cast<int>(Export3mfColorMode::model) &&
          colorMode <= static_cast<int>(Export3mfColorMode::selected_only)) {
        o->colorMode = static_cast<Export3mfColorMode>(colorMode);
      }
      const int unit = mf.value(QStringLiteral("unit")).toInt(static_cast<int>(o->unit));
      if (unit >= static_cast<int>(Export3mfUnit::micron) &&
          unit <= static_cast<int>(Export3mfUnit::foot)) {
        o->unit = static_cast<Export3mfUnit>(unit);
      }
      const int materialType =
        mf.value(QStringLiteral("materialType")).toInt(static_cast<int>(o->materialType));
      if (materialType >= static_cast<int>(Export3mfMaterialType::color) &&
          materialType <= static_cast<int>(Export3mfMaterialType::basematerial)) {
        o->materialType = static_cast<Export3mfMaterialType>(materialType);
      }
    }
    o->color = mf.value(QStringLiteral("color")).toString().toStdString();
    o->decimalPrecision = mf.value(QStringLiteral("decimalPrecision")).toInt(o->decimalPrecision);
    o->addMetaData = mf.value(QStringLiteral("addMetaData")).toBool(o->addMetaData);
    o->metaDataTitle = mf.value(QStringLiteral("metaDataTitle")).toString().toStdString();
    o->metaDataDesigner = mf.value(QStringLiteral("metaDataDesigner")).toString().toStdString();
    o->metaDataDescription = mf.value(QStringLiteral("metaDataDescription")).toString().toStdString();
    o->metaDataCopyright = mf.value(QStringLiteral("metaDataCopyright")).toString().toStdString();
    o->metaDataLicenseTerms = mf.value(QStringLiteral("metaDataLicenseTerms")).toString().toStdString();
    o->metaDataRating = mf.value(QStringLiteral("metaDataRating")).toString().toStdString();
    state.options3mf = o;
  }
  if (options.contains(QStringLiteral("svg"))) {
    const QJsonObject svg = options.value(QStringLiteral("svg")).toObject();
    auto o = std::make_shared<ExportSvgOptions>(*ExportSvgOptions::fromSettings());
    o->fill = svg.value(QStringLiteral("fill")).toBool(o->fill);
    o->fillColor = svg.value(QStringLiteral("fillColor")).toString().toStdString();
    o->stroke = svg.value(QStringLiteral("stroke")).toBool(o->stroke);
    o->strokeColor = svg.value(QStringLiteral("strokeColor")).toString().toStdString();
    o->strokeWidth = svg.value(QStringLiteral("strokeWidth")).toDouble(o->strokeWidth);
    state.optionsSvg = o;
  }
  if (options.contains(QStringLiteral("gcode"))) {
    const QJsonObject gc = options.value(QStringLiteral("gcode")).toObject();
    auto o = std::make_shared<ExportGcodeOptions>();
    o->feedrate = Settings::SettingsExportGcode::exportGcodeFeedRate.value();
    o->laserpower = Settings::SettingsExportGcode::exportGcodeLaserPower.value();
    o->lasermode = Settings::SettingsExportGcode::exportGcodeLaserMode.value();
    o->initCode = Settings::SettingsExportGcode::exportGcodeInitCode.value();
    o->exitCode = Settings::SettingsExportGcode::exportGcodeExitCode.value();
    if (gc.contains(QStringLiteral("feedrate")))
      o->feedrate = gc.value(QStringLiteral("feedrate")).toDouble(o->feedrate);
    if (gc.contains(QStringLiteral("laserpower")))
      o->laserpower = gc.value(QStringLiteral("laserpower")).toDouble(o->laserpower);
    if (gc.contains(QStringLiteral("lasermode")))
      o->lasermode = gc.value(QStringLiteral("lasermode")).toInt(o->lasermode);
    if (gc.contains(QStringLiteral("initCode")))
      o->initCode = gc.value(QStringLiteral("initCode")).toString().toStdString();
    if (gc.contains(QStringLiteral("exitCode")))
      o->exitCode = gc.value(QStringLiteral("exitCode")).toString().toStdString();
    state.optionsGcode = o;
  }

  edt->lastExport = std::move(state);
}

void insertLastExportIntoTabObject(QJsonObject& obj, const EditorInterface *edt)
{
  if (edt && edt->lastExport) {
    obj.insert(QStringLiteral("lastExport"), lastExportToJson(*edt->lastExport));
  }
}

/** Save / Save As / Save a copy: one primary format (matches editor language) plus All files. */
struct DesignSaveFilterSet {
  QString primaryLabel;
  QString allFilesLabel;
  QString defaultSuffixQt;

  QString combined() const
  {
    return QStringList{primaryLabel, allFilesLabel}.join(QStringLiteral(";;"));
  }
};

DesignSaveFilterSet makeDesignSaveFilters(int editorLanguage)
{
  DesignSaveFilterSet f;
#ifdef ENABLE_PYTHON
  if (editorLanguage == LANG_PYTHON) {
    f.primaryLabel = QString(_("Python script (*.py)"));
    f.defaultSuffixQt = QStringLiteral("py");
  } else {
    f.primaryLabel = QString(_("OpenSCAD script (*.scad)"));
    f.defaultSuffixQt = QStringLiteral("scad");
  }
#else
  (void)editorLanguage;
  f.primaryLabel = QString(_("OpenSCAD script (*.scad)"));
  f.defaultSuffixQt = QStringLiteral("scad");
#endif
  f.allFilesLabel = QString(_("All files (*)"));
  return f;
}

void appendDesignSaveExtensionIfNeeded(QString& filename, const DesignSaveFilterSet& filters)
{
  if (!QFileInfo(filename).suffix().isEmpty()) return;
  filename.append(QLatin1Char('.'));
  filename.append(filters.defaultSuffixQt);
}

void configureDesignSaveFileDialog(QFileDialog& dialog, const DesignSaveFilterSet& filters)
{
  dialog.setNameFilters(filters.combined().split(QStringLiteral(";;")));
  dialog.selectNameFilter(filters.primaryLabel);
  dialog.setDefaultSuffix(filters.defaultSuffixQt);
}

bool warnOverwriteIfNeeded(QWidget *dialogParent, const QString& filename)
{
  const QFileInfo info(filename);
  if (!info.exists()) return true;
  const auto text = QString(_("%1 already exists.\nDo you want to replace it?")).arg(info.fileName());
  return QMessageBox::warning(dialogParent, dialogParent->windowTitle(), text,
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
}

QJsonArray vec3ToJson(const Eigen::Vector3d& vec)
{
  QJsonArray arr;
  arr.append(vec.x());
  arr.append(vec.y());
  arr.append(vec.z());
  return arr;
}

bool jsonToVec3(const QJsonValue& value, double *x, double *y, double *z)
{
  const QJsonArray arr = value.toArray();
  if (arr.size() != 3 || !x || !y || !z) return false;
  *x = arr[0].toDouble();
  *y = arr[1].toDouble();
  *z = arr[2].toDouble();
  return true;
}

bool isStandardUntitledFilename(const QString& filepath)
{
  const QString fn = QFileInfo(filepath).fileName();
#ifdef ENABLE_PYTHON
  return fn == untitledBasenameForLanguage(LANG_PYTHON) || fn == untitledBasenameForLanguage(LANG_SCAD);
#else
  return fn == untitledBasenameForLanguage(LANG_SCAD);
#endif
}

void warnDesignPathIsDirectory(QWidget *dialogParent, const QString& absPath)
{
  QMessageBox::warning(dialogParent, _("Application"),
                       QString(_("Cannot open design file \"%1\": path is a directory."))
                         .arg(QDir::toNativeSeparators(absPath)));
}

void launchGvimForFile(const QString& filepath)
{
  if (filepath.isEmpty()) return;

  QString escapedFilename = filepath;
  escapedFilename.replace("'", "'\\''");

  const QString editorcmd = "GDK_BACKEND=x11 gvim --servername PYTHONSCAD --remote-tab-silent '" +
                            escapedFilename +
                            "' 2>/dev/null || "
                            "GDK_BACKEND=x11 gvim --servername PYTHONSCAD '" +
                            escapedFilename + "' &";
  const int gvimRc = system(editorcmd.toUtf8().constData());
  (void)gvimRc;
}

void initEmptyUntitledTab(EditorInterface *editor)
{
#ifdef ENABLE_PYTHON
  editor->setPlainText(QStringLiteral("from pythonscad import *\n"));
  editor->setLanguageManually(LANG_PYTHON);
#else
  editor->setPlainText("");
#endif
}

void warnSessionSaveFailure(const QString& path, const QString& error)
{
  if (sessionSaveWarningShown) return;
  sessionSaveWarningShown = true;

  QWidget *parent = nullptr;
  if (scadApp && !scadApp->windowManager.getWindows().isEmpty()) {
    parent = *scadApp->windowManager.getWindows().begin();
  }
  QMessageBox::warning(
    parent, QString(_("Session Save")),
    QString(_("Could not write session file:\n%1\n\n%2\n\nSession changes may be lost."))
      .arg(path, error));
}

bool writeSessionFile(const QJsonObject& root, const QString& path, QString *error)
{
  const QFileInfo pathInfo(path);
  const QDir dir = pathInfo.absoluteDir();
  if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
    if (error) *error = QString(_("Unable to create the session directory."));
    return false;
  }

  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
    if (error) *error = file.errorString();
    return false;
  }

  const QByteArray json = QJsonDocument(root).toJson(QJsonDocument::Compact);
  if (file.write(json) != json.size()) {
    file.cancelWriting();
    if (error) *error = file.errorString();
    return false;
  }

  if (!file.commit()) {
    if (error) *error = file.errorString();
    return false;
  }
  if (!QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
    LOG(message_group::UI_Warning, "Failed to set session file permissions: %1$s",
        path.toLocal8Bit().constData());
  }
  return true;
}

}  // namespace

bool TabManager::isMissingDesignDocumentPath(const QString& path)
{
  if (path.isEmpty() || isSessionLaunchTokenPath(path)) {
    return false;
  }
  const QFileInfo fi(path);
  const QString suffix = Importer::effectiveSuffixForOpen(path);
  if (!Importer::knownFileExtensions.contains(suffix)) {
    return false;
  }
  if (!Importer::knownFileExtensions[suffix].isEmpty()) {
    return false;
  }
  // Permissive: only rule out a plain directory at the path; other non-files (e.g. some symlinks)
  // fall through to existing open/save behavior.
  if (fi.exists() && fi.isDir()) {
    return false;
  }
  return !fi.exists() || !fi.isFile();
}

bool TabManager::confirmCreateMissingDesignFile(QWidget *parent, const QString& absPath)
{
  QMessageBox box(parent);
  box.setIcon(QMessageBox::Question);
  box.setWindowTitle(_("Application"));
  box.setText(QString(_("The file \"%1\" does not exist.\n\nDo you want to create it?"))
                .arg(QDir::toNativeSeparators(absPath)));
  box.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
  box.setDefaultButton(QMessageBox::Yes);
  return box.exec() == QMessageBox::Yes;
}

void TabManager::prepareEditorBufferForNewDesignFile(EditorInterface *edt, const QString& absPath)
{
  const QString suffix = Importer::effectiveSuffixForOpen(absPath);
#ifdef ENABLE_PYTHON
  if (suffix == QStringLiteral("py")) {
    edt->setPlainText(QStringLiteral("from pythonscad import *\n"));
    edt->setLanguageManually(LANG_PYTHON);
    edt->revokeTrust();
  } else
#endif
  {
    edt->setPlainText("");
    edt->setLanguageManually(LANG_SCAD);
  }
  edt->setContentModified(false);
  edt->parameterWidget->setModified(false);
}

TabManager::TabManager(MainWindow *o, const QString& filename)
{
  parent = o;

  tabWidget = new QTabWidget();
  tabWidget->setTabsClosable(true);
  tabWidget->setMovable(true);
  tabWidget->setContextMenuPolicy(Qt::CustomContextMenu);

  connect(tabWidget, &QTabWidget::tabCloseRequested, this, &TabManager::closeTabRequested);
  connect(tabWidget, &QTabWidget::customContextMenuRequested, this,
          &TabManager::showTabHeaderContextMenu);

  connect(tabWidget, &QTabWidget::currentChanged, this, &TabManager::stopAnimation);
  connect(tabWidget, &QTabWidget::currentChanged, this, &TabManager::tabSwitched);

  connect(parent->editActionZoomTextIn, &QAction::triggered, this, &TabManager::zoomIn);
  connect(parent->editActionZoomTextOut, &QAction::triggered, this, &TabManager::zoomOut);

  // Session restore passes a synthetic path like ":session:0:"; QFileInfo treats it as absolute
  // and non-existent, which must never be opened as a file or counted as a missing disk path.
  if (isSessionLaunchTokenPath(filename)) {
    createTab(QString(), false);
  } else {
    createTab(filename);
  }

  // Disable the closing button for the first tabbar
  setTabsCloseButtonVisibility(0, false);
}

QTabBar::ButtonPosition TabManager::getClosingButtonPosition()
{
  auto bar = tabWidget->tabBar();
  return (QTabBar::ButtonPosition)bar->style()->styleHint(QStyle::SH_TabBar_CloseButtonPosition, nullptr,
                                                          bar);
}

void TabManager::setTabsCloseButtonVisibility(int indice, bool isVisible)
{
  // Depending on the system the closing button can be on the right or left side
  // of the tab header.
  auto button = tabWidget->tabBar()->tabButton(indice, getClosingButtonPosition());
  if (button) button->setVisible(isVisible);
}

QWidget *TabManager::getTabContent()
{
  assert(tabWidget != nullptr);
  return tabWidget;
}

void TabManager::tabSwitched(int x)
{
  assert(tabWidget != nullptr);

  editor = (EditorInterface *)tabWidget->widget(x);
  parent->activeEditor = editor;
  parent->refreshFindIndicators();
  parent->parameterDock->setWidget(editor->parameterWidget);

  parent->editActionUndo->setEnabled(editor->canUndo());
  parent->setWindowTitle(tabWidget->tabText(x).replace("&&", "&"));

  if (use_gvim) {
    launchGvimForFile(editor->filepath);
  }
  auto numberOfOpenTabs = tabWidget->count();
  // Hides all the closing button except the one on the currently focused editor
  for (int idx = 0; idx < numberOfOpenTabs; ++idx) {
    bool isVisible = idx == x && numberOfOpenTabs > 1;
    setTabsCloseButtonVisibility(idx, isVisible);
  }

  editor->recomputeLanguageActive();
  parent->onLanguageActiveChanged(editor->language);
  emit currentEditorChanged(editor);
}

bool TabManager::canCloseTabs() const
{
  // While a preview or render is running, the rendered tab's node tree is still in use (a render
  // evaluates it in a worker thread), and closing that tab would free it.
  if (GuiLocker::isLocked()) {
    LOG(message_group::UI_Warning, _("Can't close a tab during a preview or render."));
    return false;
  }
  return true;
}

void TabManager::closeTabRequested(int x)
{
  assert(tabWidget != nullptr);
  // The worker and reentrant parsing code may still use the editor/customizer
  // and preview tree. Request cancellation, but defer destruction until idle.
  if (GuiLocker::isLocked()) {
    auto *closingEditor = qobject_cast<EditorInterface *>(tabWidget->widget(x));
    if (!closingEditor) return;
    parent->cancelRenderForEditor(closingEditor);
    if (!pendingTabCloses.contains(closingEditor)) {
      const bool startTimer = pendingTabCloses.isEmpty();
      pendingTabCloses.append(closingEditor);
      if (startTimer) QTimer::singleShot(50, this, &TabManager::finishPendingTabCloses);
    }
    return;
  }
  {
    // A save dialog runs a nested event loop. Do not let auto-reload start a
    // new render between the idle check above and destruction below.
    const GuiLocker lock;
    if (!maybeSave(x)) return;
  }

  auto *closingEditor = qobject_cast<EditorInterface *>(tabWidget->widget(x));
  assert(closingEditor != nullptr);

  emit editorAboutToClose(closingEditor);

  editorList.remove(closingEditor);
  tabWidget->removeTab(x);
  emit tabCountChanged(editorList.size());

  delete closingEditor->parameterWidget;
  delete closingEditor;
}

void TabManager::finishPendingTabCloses()
{
  if (GuiLocker::isLocked()) {
    QTimer::singleShot(50, this, &TabManager::finishPendingTabCloses);
    return;
  }
  // Resolve indices only now: tabs may have moved or another close may have
  // removed a queued editor in the meantime.
  const auto pending = std::exchange(pendingTabCloses, {});
  for (const auto& editor : pending) {
    if (!editor) continue;
    const int index = tabWidget->indexOf(editor);
    if (index < 0) continue;
    if (tabWidget->count() == 1) {
      closeCurrentTab();
      return;
    }
    closeTabRequested(index);
  }
}

void TabManager::closeCurrentTab()
{
  assert(tabWidget != nullptr);

  /* Close tab or close the current window if only one tab is open. */
  if (tabWidget->count() > 1 || GuiLocker::isLocked())
    this->closeTabRequested(tabWidget->currentIndex());
  else {
    parent->close();
    if (use_gvim) this->closeTabRequested(tabWidget->currentIndex());  // ** MCH **
  }
}

void TabManager::nextTab()
{
  assert(tabWidget != nullptr);
  tabWidget->setCurrentIndex((tabWidget->currentIndex() + 1) % tabWidget->count());
}

void TabManager::prevTab()
{
  assert(tabWidget != nullptr);
  tabWidget->setCurrentIndex((tabWidget->currentIndex() + tabWidget->count() - 1) % tabWidget->count());
}

void TabManager::switchToEditor(EditorInterface *targetEditor)
{
  assert(tabWidget != nullptr);
  int index = tabWidget->indexOf(targetEditor);
  if (index >= 0) {
    tabWidget->setCurrentIndex(index);
  }
}

void TabManager::actionNew()
{
  if (!parent->editorDock->isVisible())
    parent->editorDock->setVisible(true);  // if editor hidden, make it visible
  createTab(QString());
}

void TabManager::open(const QString& filename)
{
  assert(!filename.isEmpty());

  // Note: gvim is intentionally NOT called here.
  // tabSwitched() is triggered by setCurrentWidget() or createTab() below,
  // and handles opening/switching the file in gvim — calling it here too
  // would result in gvim being invoked twice per tab switch.
  for (auto edt : editorList) {
    if (filename == edt->filepath) {
      tabWidget->setCurrentWidget(edt);
      // The tab may come from a restored session (or an earlier open) and hold an older
      // version of the file. An explicit open must show what is on disk now.
      syncExistingTabWithDisk(edt);
      return;
    }
  }

  if (editor->filepath.isEmpty() && !editor->isContentModified() &&
      !editor->parameterWidget->isModified()) {
    // Empty tabs from "New" may be setLanguageManually(LANG_PYTHON); clear that before loading
    // so recomputeLanguageActive() follows the opened file's extension (.scad vs .py).
    editor->resetLanguageDetection();
    openTabFile(filename);
    if (use_gvim) {
      launchGvimForFile(editor->filepath);
    }
    editor->recomputeLanguageActive();
    parent->onLanguageActiveChanged(editor->language);
    updateTabIcon(editor);
    emit editorContentReloaded(editor);
  } else {
    createTab(filename);
  }
}

void TabManager::syncExistingTabWithDisk(EditorInterface *edt)
{
  if (!edt || edt->filepath.isEmpty() || isSessionLaunchTokenPath(edt->filepath)) return;

  QFile file(edt->filepath);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return;
  QTextStream in(&file);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  in.setEncoding(QStringConverter::Utf8);
#else
  in.setCodec("UTF-8");
#endif
  const QString diskText = in.readAll();
  file.close();

  if (diskText == edt->toPlainText()) return;

  if (edt->isContentModified()) {
    QMessageBox box(parent);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(QString(_("Open File")));
    box.setText(QString(_("%1 is already open with unsaved changes that differ from the file on disk."))
                  .arg(plainEditorTitleForMessages(edt)));
    box.setInformativeText(_("Reload the file from disk and discard the unsaved changes?"));
    QPushButton *reloadButton = box.addButton(_("Reload from disk"), QMessageBox::DestructiveRole);
    QPushButton *keepButton = box.addButton(_("Keep my changes"), QMessageBox::RejectRole);
    box.setDefaultButton(keepButton);
    box.exec();
    if (box.clickedButton() != reloadButton) return;
  }

  // refreshDocument() works on the current editor; setCurrentWidget() above made edt current.
  editor = edt;
  if (!refreshDocument()) return;
  editor->setContentModified(false);
  const auto [fname, fpath] = getEditorTabNameWithModifier(editor);
  setEditorTabName(fname, fpath, editor);
  updateTabIcon(editor);
  emit editorContentReloaded(editor);
}

void TabManager::createTab(const QString& filename, bool initializeEmptyEditor)
{
  assert(parent != nullptr);

  auto scintillaEditor = new ScintillaEditor(tabWidget);
  editor = scintillaEditor;
  //  Preferences::create(editor->colorSchemes());   // needs to be done only once, however handled
  this->use_gvim = GlobalPreferences::inst()->getValue("editor/usegvim").toBool();
  editor->parameterWidget = new ParameterWidget(parent->parameterDock);
  connect(editor->parameterWidget, &ParameterWidget::parametersChanged, parent,
          &MainWindow::actionRenderPreview);
  parent->parameterDock->setWidget(editor->parameterWidget);

  // clearing default mapping of keyboard shortcut for font size
  QsciCommandSet *qcmdset = scintillaEditor->qsci->standardCommands();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  QsciCommand *qcmd = qcmdset->boundTo((Qt::ControlModifier | Qt::Key_Plus).toCombined());
  qcmd->setKey(0);
  qcmd = qcmdset->boundTo((Qt::ControlModifier | Qt::Key_Minus).toCombined());
  qcmd->setKey(0);
#else
  QsciCommand *qcmd = qcmdset->boundTo(Qt::ControlModifier | Qt::Key_Plus);
  qcmd->setKey(0);
  qcmd = qcmdset->boundTo(Qt::ControlModifier | Qt::Key_Minus);
  qcmd->setKey(0);
#endif

  connect(scintillaEditor, &ScintillaEditor::uriDropped, parent, &MainWindow::handleFileDrop);
  connect(scintillaEditor, &ScintillaEditor::previewRequest, parent, &MainWindow::actionRenderPreview);
  connect(editor, &EditorInterface::showContextMenuEvent, this, &TabManager::showContextMenuEvent);
  connect(editor, &EditorInterface::focusIn, this, [this]() { parent->setLastFocus(editor); });

  connect(GlobalPreferences::inst(), &Preferences::editorConfigChanged, scintillaEditor,
          &ScintillaEditor::applySettings);
  connect(GlobalPreferences::inst(), &Preferences::autocompleteChanged, scintillaEditor,
          &ScintillaEditor::onAutocompleteChanged);
  connect(GlobalPreferences::inst(), &Preferences::characterThresholdChanged, scintillaEditor,
          &ScintillaEditor::onCharacterThresholdChanged);
  scintillaEditor->applySettings();
  editor->addTemplate();

  connect(editor, &EditorInterface::contentsChanged, this, &TabManager::updateActionUndoState);
  connect(editor, &EditorInterface::contentsChanged, this, &TabManager::setContentRenderState);
  // Bump autosave generation on each edit while dirty. modificationChanged only fires when the
  // modified flag toggles, so typing in an already-dirty tab would otherwise not advance
  // sessionDirtyGeneration() and periodic autosave could skip indefinitely (Copilot PR #415).
  connect(editor, &EditorInterface::contentsChanged, this, [edt = scintillaEditor]() {
    if (edt->isContentModified()) {
      TabManager::bumpSessionDirtyGeneration();
    }
  });
  connect(editor, &EditorInterface::modificationChanged, this, &TabManager::onTabModified);
  connect(editor->parameterWidget, &ParameterWidget::modificationChanged,
          [editor = this->editor, this] { onTabModified(editor); });

  connect(GlobalPreferences::inst(), &Preferences::fontChanged, editor, &EditorInterface::initFont);
  connect(GlobalPreferences::inst(), &Preferences::syntaxHighlightChanged, editor,
          &EditorInterface::setHighlightScheme);
  editor->initFont(GlobalPreferences::inst()->getValue("editor/fontfamily").toString(),
                   GlobalPreferences::inst()->getValue("editor/fontsize").toUInt());
  editor->setHighlightScheme(GlobalPreferences::inst()->getValue("editor/syntaxhighlight").toString());

  connect(scintillaEditor, &ScintillaEditor::hyperlinkIndicatorClicked, this,
          &TabManager::onHyperlinkIndicatorClicked);

  // Fill the editor with the content of the file — do this before exposing the editor as
  // activeEditor so checkAutoReload() never sees a half-initialised tab (wrong language, no trust).
  if (filename.isEmpty()) {
    editor->filepath = "";
    editor->diskBacked = false;
    if (initializeEmptyEditor) {
      initEmptyUntitledTab(editor);
      refreshDocument();
    }
  } else {
    openTabFile(filename);
    // Prime autoReloadId directly so the first auto-reload tick doesn't treat the fresh
    // file as "changed on disk". We can't rely on fileChangedOnDisk() here because
    // activeEditor still points at the previous tab at this point.
    if (!editor->filepath.isEmpty()) {
      editor->autoReloadId = MainWindow::autoReloadIdentityForPath(editor->filepath);
    }
  }
  parent->activeEditor = editor;
  // Connect only after activeEditor is set; editorContentChanged() dereferences it immediately.
  connect(editor, &EditorInterface::contentsChanged, parent, &MainWindow::editorContentChanged);
  editorList.insert(editor);

  // Get the name of the tab in editor
  auto [fname, fpath] = getEditorTabNameWithModifier(editor);
  tabWidget->addTab(editor, fname);
  if (tabWidget->currentWidget() != editor) {
    tabWidget->setCurrentWidget(editor);
  }

  editor->recomputeLanguageActive();
  parent->onLanguageActiveChanged(editor->language);
  updateTabIcon(editor);

  emit tabCountChanged(editorList.size());
}

size_t TabManager::count()
{
  return tabWidget->count();
}

void TabManager::highlightError(int i)
{
  editor->highlightError(i);
}

void TabManager::unhighlightLastError()
{
  editor->unhighlightLastError();
}

void TabManager::undo()
{
  editor->undo();
}

void TabManager::redo()
{
  editor->redo();
}

void TabManager::cut()
{
  editor->cut();
}

void TabManager::copy()
{
  editor->copy();
}

void TabManager::paste()
{
  editor->paste();
}

void TabManager::indentSelection()
{
  editor->indentSelection();
}

void TabManager::unindentSelection()
{
  editor->unindentSelection();
}

void TabManager::commentSelection()
{
  editor->commentSelection();
}

void TabManager::uncommentSelection()
{
  editor->uncommentSelection();
}

void TabManager::moveLineUp()
{
  editor->moveLineUp();
}

void TabManager::moveLineDown()
{
  editor->moveLineDown();
}

void TabManager::toggleBookmark()
{
  editor->toggleBookmark();
}

void TabManager::nextBookmark()
{
  editor->nextBookmark();
}

void TabManager::prevBookmark()
{
  editor->prevBookmark();
}

void TabManager::jumpToNextError()
{
  editor->jumpToNextError();
}

void TabManager::setFocus()
{
  editor->setFocus();
}

void TabManager::updateActionUndoState()
{
  parent->editActionUndo->setEnabled(editor->canUndo());
}

void TabManager::onHyperlinkIndicatorClicked(int val)
{
  const QString filename = QString::fromStdString(editor->indicatorData[val].path);
  this->open(filename);
}

void TabManager::applyAction(QObject *object, const std::function<void(int, EditorInterface *)>& func)
{
  auto *action = dynamic_cast<QAction *>(object);
  if (action == nullptr) {
    return;
  }
  bool ok;
  int idx = action->data().toInt(&ok);
  if (!ok) {
    return;
  }

  auto *edt = (EditorInterface *)tabWidget->widget(idx);
  if (edt == nullptr) {
    return;
  }

  func(idx, edt);
}

void TabManager::copyFileName()
{
  applyAction(QObject::sender(), [](int, EditorInterface *edt) {
    QClipboard *clipboard = QApplication::clipboard();
    clipboard->setText(QFileInfo(edt->filepath).fileName());
  });
}

void TabManager::copyFilePath()
{
  applyAction(QObject::sender(), [](int, EditorInterface *edt) {
    QClipboard *clipboard = QApplication::clipboard();
    clipboard->setText(edt->filepath);
  });
}

void TabManager::openFolder()
{
  applyAction(QObject::sender(), [](int, EditorInterface *edt) {
    auto dir = QFileInfo(edt->filepath).dir();
    if (dir.exists()) {
      QDesktopServices::openUrl(QUrl::fromLocalFile(dir.absolutePath()));
    }
  });
}

void TabManager::closeTab()
{
  applyAction(QObject::sender(), [this](int idx, EditorInterface *) { closeTabRequested(idx); });
}

void TabManager::closeAllButThisTab()
{
  if (!canCloseTabs()) return;
  applyAction(QObject::sender(), [this](int idx, EditorInterface *) {
    int total = count();
    for (int i = total - 1; i >= 0; i--) {
      if (i != idx) closeTabRequested(i);
    }
  });
}

void TabManager::showContextMenuEvent(const QPoint& pos)
{
  auto menu = editor->createStandardContextMenu();

  menu->addSeparator();
  menu->addAction(parent->editActionFind);
  menu->addAction(parent->editActionFindNext);
  menu->addAction(parent->editActionFindPrevious);
  menu->addSeparator();
  menu->addAction(parent->editActionInsertTemplate);
  menu->addAction(parent->editActionFoldAll);
  menu->exec(editor->mapToGlobal(pos));

  delete menu;
}

void TabManager::showTabHeaderContextMenu(const QPoint& pos)
{
  int idx = tabWidget->tabBar()->tabAt(pos);
  if (idx < 0) return;

  QMenu menu;
  auto *edt = (EditorInterface *)tabWidget->widget(idx);

  auto *copyFileNameAction = new QAction(tabWidget);
  copyFileNameAction->setData(idx);
  copyFileNameAction->setEnabled(!edt->filepath.isEmpty());
  copyFileNameAction->setText(_("Copy file name"));
  connect(copyFileNameAction, &QAction::triggered, this, &TabManager::copyFileName);

  auto *copyFilePathAction = new QAction(tabWidget);
  copyFilePathAction->setData(idx);
  copyFilePathAction->setEnabled(!edt->filepath.isEmpty());
  copyFilePathAction->setText(_("Copy full path"));
  connect(copyFilePathAction, &QAction::triggered, this, &TabManager::copyFilePath);

  auto *openFolderAction = new QAction(tabWidget);
  openFolderAction->setData(idx);
  openFolderAction->setEnabled(!edt->filepath.isEmpty());
  openFolderAction->setText(_("Open Folder"));
  connect(openFolderAction, &QAction::triggered, this, &TabManager::openFolder);

  auto *closeAction = new QAction(tabWidget);
  closeAction->setData(idx);
  closeAction->setText(_("Close Tab"));
  connect(closeAction, &QAction::triggered, this, &TabManager::closeTab);

  auto *closeAllButThisAction = new QAction(tabWidget);
  closeAllButThisAction->setData(idx);
  closeAllButThisAction->setText(_("Close All But This Tab"));
  connect(closeAllButThisAction, &QAction::triggered, this, &TabManager::closeAllButThisTab);

  // Don't allow to close the last tab.
  if (tabWidget->count() <= 1) {
    closeAction->setDisabled(true);
    closeAllButThisAction->setDisabled(true);
  }

  menu.addAction(copyFileNameAction);
  menu.addAction(copyFilePathAction);
  menu.addSeparator();
  menu.addAction(openFolderAction);
  menu.addSeparator();
  menu.addAction(closeAction);
  menu.addAction(closeAllButThisAction);

  QPoint globalCursorPos = QCursor::pos();
  menu.exec(globalCursorPos);
}

void TabManager::setContentRenderState()  // since last render
{
  editor->contentsRendered = false;  // since last render
  editor->parameterWidget->setEnabled(false);
}

void TabManager::stopAnimation()
{
  parent->animateWidget->pauseAnimation();
  parent->animateWidget->e_tval->setText("");
}

void TabManager::onTabModified(EditorInterface *edt)
{
  bumpSessionDirtyGeneration();
  // Get the name of the editor and its filepath with the status modifier
  auto [fname, fpath] = getEditorTabNameWithModifier(edt);

  // and set the tab bar widget.
  setEditorTabName(fname, fpath, edt);
}

void TabManager::openTabFile(const QString& filename)
{
  if (isSessionLaunchTokenPath(filename)) {
    return;
  }
  QFileInfo fileinfo(filename);
  const QString absPath = fileinfo.absoluteFilePath();
  const QString suffix = Importer::effectiveSuffixForOpen(filename);
  if (!Importer::knownFileExtensions.contains(suffix)) {
    editor->setPlainText("");
    editor->diskBacked = false;
    if (!fileinfo.exists() || !fileinfo.isFile()) {
      return;
    }
    editor->filepath = absPath;
    editor->diskBacked = true;
    editor->resetLanguageDetection();
    editor->parameterWidget->resetForNewDocument();
    editor->parameterWidget->readFile(absPath);
    parent->updateRecentFiles(filename);
    refreshDocument();
    editor->recomputeLanguageActive();
    parent->onLanguageActiveChanged(editor->language);
    updateTabIcon(editor);
    auto [fname, fpath] = getEditorTabNameWithModifier(editor);
    setEditorTabName(fname, fpath, editor);
    parent->setWindowTitle(fname);
    emit editorContentReloaded(editor);
    return;
  }

  const auto cmd = Importer::knownFileExtensions[suffix];
  if (!cmd.isEmpty()) {
    editor->filepath.clear();
    editor->diskBacked = false;
    editor->language = LANG_PYTHON;
    editor->languageManuallySet = true;
    editor->setPlainText(cmd.arg(filename));
    refreshDocument();

    auto [fname, fpath] = getEditorTabNameWithModifier(editor);
    setEditorTabName(fname, fpath, editor);
    parent->setWindowTitle(fname);
    emit editorContentReloaded(editor);
    return;
  }

  if (fileinfo.exists() && fileinfo.isDir()) {
    warnDesignPathIsDirectory(parent, absPath);
    editor->diskBacked = false;
    return;
  }

  const bool missingOnDisk = !fileinfo.exists() || !fileinfo.isFile();
  if (missingOnDisk) {
    if (!TabManager::confirmCreateMissingDesignFile(parent, absPath)) {
      editor->diskBacked = false;
      return;
    }
    prepareEditorBufferForNewDesignFile(editor, absPath);
  } else {
    // Content is loaded from disk by refreshDocument() below.
    editor->setPlainText("");
  }

  editor->filepath = absPath;
#ifdef ENABLE_PYTHON
  if (suffix == QStringLiteral("py") && !missingOnDisk) {
    editor->revokeTrust();
  }
#endif
  editor->parameterWidget->resetForNewDocument();
  if (!missingOnDisk) {
    editor->parameterWidget->readFile(absPath);
  }

  if (missingOnDisk) {
    if (!save(editor, absPath)) {
      editor->filepath.clear();
      editor->diskBacked = false;
      return;
    }
    editor->parameterWidget->readFile(absPath);
  } else {
    editor->diskBacked = true;
    parent->updateRecentFiles(filename);
  }

  refreshDocument();

  auto [fname, fpath] = getEditorTabNameWithModifier(editor);
  setEditorTabName(fname, fpath, editor);
  parent->setWindowTitle(fname);
  parent->updateDockTitles();
  editor->clearTemporaryFile();

  emit editorContentReloaded(editor);
}

std::tuple<QString, QString> TabManager::getEditorTabName(EditorInterface *edt)
{
  QString fname = edt->filepath;
  QString fpath = edt->filepath;
  QFileInfo fileinfo(edt->filepath);
  if (!edt->filepath.isEmpty()) {
    fname = fileinfo.fileName().replace("&", "&&");
    fpath = fileinfo.filePath();
  } else {
#ifdef ENABLE_PYTHON
    const bool isPython = (edt->language == LANG_PYTHON);
#else
    const bool isPython = false;
#endif
    fname = isPython ? "Untitled.py" : "Untitled.scad";
    fpath = fname;
  }
  return {fname, fpath};
}

std::tuple<QString, QString> TabManager::getEditorTabNameWithModifier(EditorInterface *edt)
{
  auto [fname, fpath] = getEditorTabName(edt);

  // Add the "modification" star if it was changed.
  bool isDirty = edt->isContentModified() || edt->parameterWidget->isModified();

  if (isDirty) fname += "*";

  return {fname, fpath};
}

void TabManager::setEditorTabName(const QString& tabName, const QString& tabToolTip,
                                  EditorInterface *edt)
{
  int index = tabWidget->indexOf(edt);
  tabWidget->setTabText(index, QString(tabName).replace("&", "&&"));
  tabWidget->setTabToolTip(index, tabToolTip);
}

void TabManager::updateTabIcon(EditorInterface *edt)
{
  if (!edt) return;

  int index = tabWidget->indexOf(edt);
  if (index < 0) return;

  QIcon icon;
  switch (edt->language) {
  case LANG_PYTHON: icon = QIcon(":/icons/filetype-python.svg"); break;
  case LANG_SCAD:
  default:          icon = QIcon(":/icons/filetype-openscad.svg"); break;
  }

  tabWidget->setTabIcon(index, icon);
}

bool TabManager::refreshDocument()
{
  bool file_opened = false;
  if (!editor->filepath.isEmpty()) {
    QFile file(editor->filepath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
      if (!boost::algorithm::ends_with(editor->filepath, "Untitled.py")) {
        LOG("Failed to open file %1$s: %2$s", editor->filepath.toLocal8Bit().constData(),
            file.errorString().toLocal8Bit().constData());
      }
    } else {
      QTextStream reader(&file);
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
      reader.setCodec("UTF-8");
#endif
      auto text = reader.readAll();
      LOG("Loaded design '%1$s'.", editor->filepath.toStdString());
      const bool contentChanged = editor->toPlainText() != text;
      if (contentChanged) {
        editor->setPlainText(text);
        setContentRenderState();  // since last render
        editor->recomputeLanguageActive();
      }
#ifdef ENABLE_PYTHON
      // Run trust check unconditionally — text may match (session restore) but trusted
      // is still at its default (false) and needs to be resolved from the hash store.
      if (editor->language == LANG_PYTHON) {
        if (editor->trusted && contentChanged && !python_trusted &&
            !Settings::SettingsPython::globalTrustPython.value() && editor->hasPythonTrustHash()) {
          // File changed externally while per-file trusted (e.g. external editor workflow).
          // Re-trust and update the stored hash so future opens also auto-trust.
          // Only when a per-file hash already exists — if trust came from global/CLI trust
          // (no hash entry), fall through to trust_python_file() so the file becomes
          // untrusted until explicitly trusted again.
          editor->trustCurrent();
        } else {
          // Fresh open, previously untrusted, content unchanged, or trust came from
          // global/CLI — run hash check eagerly so the trust bar appears immediately.
          // If content changed under global/CLI trust, clear trusted first so the hash
          // check is not short-circuited if global trust is later disabled.
          if (contentChanged &&
              (python_trusted || Settings::SettingsPython::globalTrustPython.value())) {
            editor->revokeTrust();
          }
          editor->trust_python_file();
        }
      } else {
        editor->revokeTrust();
      }
#endif
      editor->diskBacked = true;
      file_opened = true;
    }
  }
  if (file_opened) {
    this->parent->fileChangedOnDisk();
  }
  return file_opened;
}

QString TabManager::plainEditorTitleForMessages(EditorInterface *edt) const
{
  if (!edt->filepath.isEmpty()) {
    return QFileInfo(edt->filepath).fileName();
  }
#ifdef ENABLE_PYTHON
  return (edt->language == LANG_PYTHON) ? QStringLiteral("Untitled.py")
                                        : QStringLiteral("Untitled.scad");
#else
  return QStringLiteral("Untitled.scad");
#endif
}

bool TabManager::maybeSave(int x)
{
  auto *edt = (EditorInterface *)tabWidget->widget(x);
  if (edt->isContentModified() || edt->parameterWidget->isModified()) {
    const QString fname = plainEditorTitleForMessages(edt);
    QMessageBox box(parent);
    box.setText(QString(_("Do you want to save the changes you made to %1?")).arg(fname));
    box.setInformativeText(_("Your changes will be lost if you don't save them."));
    box.setStandardButtons(QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    box.setDefaultButton(QMessageBox::Save);
    box.setIcon(QMessageBox::Warning);
    box.setWindowModality(Qt::ApplicationModal);
    box.button(QMessageBox::Discard)->setText(_("Don't save"));
#ifdef Q_OS_MACOS
    // Cmd-D is the standard shortcut for this button on Mac
    box.button(QMessageBox::Discard)->setShortcut(QKeySequence("Ctrl+D"));
    box.button(QMessageBox::Discard)->setShortcutEnabled(true);
#endif
    auto ret = (QMessageBox::StandardButton)box.exec();

    if (ret == QMessageBox::Save) {
      return save(edt);
    } else if (ret == QMessageBox::Cancel) {
      return false;
    }
  }
  return true;
}

/*!
 * Called for whole window close, returning false will abort the close
 * operation.
 */
bool TabManager::shouldClose()
{
  bool hasUnsavedChanges = false;
  foreach (EditorInterface *edt, editorList) {
    if (edt->isContentModified() || edt->parameterWidget->isModified()) {
      hasUnsavedChanges = true;
      break;
    }
  }

  if (!hasUnsavedChanges) {
    return true;
  }

  UnsavedChangesDialog dialog(this, parent, parent);
  dialog.exec();

  switch (dialog.unsavedResult()) {
  case UnsavedChangesDialog::AllSaved:   return true;
  case UnsavedChangesDialog::DiscardAll: return true;
  case UnsavedChangesDialog::Cancel:
  default:                               return false;
  }
}

namespace {

#if QT_VERSION >= QT_VERSION_CHECK(5, 8, 0)
QString sessionDirUnderRuntime()
{
  const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
  if (runtime.isEmpty()) {
    return {};
  }
  return QDir(runtime).filePath(QStringLiteral("PythonSCAD"));
}
#endif

QString sessionDirUnderTempOrHomeFallback()
{
  QString base = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
  if (!base.isEmpty()) {
    QString leaf = QStringLiteral("PythonSCAD");
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS) && !defined(Q_OS_WASM)
    // Avoid a shared machine-wide directory such as /tmp/PythonSCAD on multi-user hosts.
    leaf = QStringLiteral("PythonSCAD-%1").arg(static_cast<qulonglong>(getuid()));
#endif
    return QDir(base).filePath(leaf);
  }
  base = QDir::homePath();
  if (base.isEmpty()) {
    return {};
  }
  return QDir(base).filePath(QStringLiteral(".local/share/PythonSCAD"));
}

QString sessionConfigDir()
{
  QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
  if (!dir.isEmpty()) {
    return dir;
  }
  dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
  if (!dir.isEmpty()) {
    return dir;
  }
#if QT_VERSION >= QT_VERSION_CHECK(5, 8, 0)
  dir = sessionDirUnderRuntime();
  if (!dir.isEmpty()) {
    return dir;
  }
#endif
  return sessionDirUnderTempOrHomeFallback();
}

}  // namespace

QString TabManager::getSessionFilePath()
{
  // QStandardPaths::AppConfigLocation returns a real filesystem directory on
  // all platforms.  QSettings::fileName() cannot be used here because on
  // Windows the default NativeFormat stores settings in the registry, so
  // fileName() returns a registry path (e.g. "\\HKEY_CURRENT_USER\\Software\\…")
  // instead of a filesystem path.
  const QString configDir = sessionConfigDir();
  return QDir(configDir).filePath(QStringLiteral("session.json"));
}

QString TabManager::getAutosaveFilePath()
{
  const QString sessionPath = getSessionFilePath();
  return QDir(QFileInfo(sessionPath).absolutePath()).filePath(QStringLiteral("session.autosave.json"));
}

bool TabManager::hasDirtyTabs()
{
  for (auto *mainWin : scadApp->windowManager.getWindows()) {
    auto *tm = mainWin->tabManager;
    for (auto *edt : tm->editorList) {
      if (edt->isContentModified() || edt->parameterWidget->isModified() || edt->sessionMetadataModified)
        return true;
    }
  }
  return false;
}

void TabManager::bumpSessionDirtyGeneration()
{
  ++sessionDirtyGenerationValue;
}

uint64_t TabManager::sessionDirtyGeneration()
{
  return sessionDirtyGenerationValue;
}

void TabManager::setSkipSessionSave(bool skip)
{
  skipSessionSaveOnQuit = skip;
}

bool TabManager::shouldSkipSessionSave()
{
  return skipSessionSaveOnQuit;
}

void TabManager::markSessionSavedForShutdown()
{
  sessionSavedForShutdown = true;
}

bool TabManager::wasSessionSavedForShutdown()
{
  return sessionSavedForShutdown;
}

void TabManager::setTabSessionData(EditorInterface *edt, const QString& filepath, const QString& content,
                                   bool contentModified, bool parameterModified,
                                   const QByteArray& customizerState, std::optional<int> sessionLanguage,
                                   bool diskBackedValue)
{
  {
    const QSignalBlocker blockEditor(edt);
    const QSignalBlocker blockParameters(edt->parameterWidget);
    edt->filepath = filepath;
    edt->diskBacked = diskBackedValue;
    edt->setPlainText(content);
    edt->setContentModified(contentModified);
    edt->parameterWidget->setModified(parameterModified);
    if (!customizerState.isEmpty()) {
      edt->parameterWidget->setSessionState(customizerState);
    }
#ifdef ENABLE_PYTHON
    if (sessionLanguage.has_value()) {
      const int lang = *sessionLanguage;
      if (lang == LANG_PYTHON || lang == LANG_SCAD) {
        edt->setLanguageManually(lang);
      } else {
        edt->resetLanguageDetection();
        edt->recomputeLanguageActive();
      }
    } else {
      edt->resetLanguageDetection();
      edt->recomputeLanguageActive();
      // Old session files had no language field; untitled Python tabs use an empty path.
      if (filepath.isEmpty() && edt->language == LANG_SCAD) {
        const QString trimmed = content.trimmed();
        if (trimmed.startsWith(QStringLiteral("from openscad import")) ||
            trimmed.startsWith(QStringLiteral("from pythonscad import")) ||
            trimmed.startsWith(QStringLiteral("from _openscad import"))) {
          edt->setLanguageManually(LANG_PYTHON);
        }
      }
    }
#else
    (void)sessionLanguage;
    edt->resetLanguageDetection();
    edt->recomputeLanguageActive();
#endif
    parent->onLanguageActiveChanged(edt->language);
    auto [fname, fpath] = getEditorTabNameWithModifier(edt);
    setEditorTabName(fname, fpath, edt);
    updateTabIcon(edt);
  }  // QSignalBlockers released here
#ifdef ENABLE_PYTHON
  // Eagerly initialize trust state outside the signal-blocking scope so
  // trustStateChanged() is delivered and the trust bar updates immediately.
  if (edt->language == LANG_PYTHON && !filepath.isEmpty()) {
    edt->trust_python_file();
  }
#endif
}

void TabManager::saveSession(const QString& path)
{
  QJsonArray tabs;
  for (int i = 0; i < tabWidget->count(); ++i) {
    auto *edt = static_cast<EditorInterface *>(tabWidget->widget(i));
    QJsonObject obj;
    const QString sessionPath = normalizedSessionFilepathForJson(edt->filepath);
    obj.insert(QStringLiteral("filepath"), sessionPath);
    obj.insert(QStringLiteral("content"), edt->toPlainText());
    obj.insert(QStringLiteral("contentModified"), edt->isContentModified());
    obj.insert(QStringLiteral("parameterModified"), edt->parameterWidget->isModified());
    obj.insert(QStringLiteral("diskBacked"), edt->diskBacked);
    obj.insert(QStringLiteral("language"), edt->language);
    int cursorLine = 0;
    int cursorColumn = 0;
    edt->getCursorPosition(&cursorLine, &cursorColumn);
    obj.insert(QStringLiteral("cursorLine"), cursorLine);
    obj.insert(QStringLiteral("cursorColumn"), cursorColumn);
    obj.insert(QStringLiteral("firstVisibleLine"), edt->firstVisibleLine());
    const QByteArray customizerState = edt->parameterWidget->getSessionState();
    if (!customizerState.isEmpty()) {
      obj.insert(QStringLiteral("customizerState"), QString::fromUtf8(customizerState));
    }
    if (!sessionPath.isEmpty()) {
      obj.insert(QStringLiteral("diskIdentity"),
                 QString::fromStdString(MainWindow::autoReloadIdentityForPath(sessionPath)));
      // Persist the watched fingerprint as-is (including empty = companion was absent).
      obj.insert(QStringLiteral("jsonDiskIdentity"),
                 QString::fromStdString(edt->parameterWidget->getJsonAutoReloadId()));
    }
    insertLastExportIntoTabObject(obj, edt);
    tabs.append(obj);
  }
  QJsonObject win;
  win.insert(QStringLiteral("tabs"), tabs);
  win.insert(QStringLiteral("currentIndex"), tabWidget->currentIndex());
  if (parent && parent->qglview) {
    QJsonObject view;
    view.insert(QStringLiteral("vpt"), vec3ToJson(parent->qglview->cam.getVpt()));
    view.insert(QStringLiteral("vpr"), vec3ToJson(parent->qglview->cam.getVpr()));
    view.insert(QStringLiteral("vpd"), parent->qglview->cam.zoomValue());
    view.insert(QStringLiteral("vpf"), parent->qglview->cam.fovValue());
    view.insert(QStringLiteral("projection"), parent->qglview->orthoMode()
                                                ? QStringLiteral("orthogonal")
                                                : QStringLiteral("perspective"));
    win.insert(QStringLiteral("viewState"), view);
  }
  if (parent) {
    QJsonObject findPanel;
    findPanel.insert(QStringLiteral("state"), parent->findState);
    findPanel.insert(QStringLiteral("text"), parent->findInputField->text());
    findPanel.insert(QStringLiteral("replaceText"), parent->replaceInputField->text());
    win.insert(QStringLiteral("findPanel"), findPanel);
    const QByteArray windowGeometry = parent->saveGeometry();
    if (!windowGeometry.isEmpty()) {
      win.insert(QStringLiteral("windowGeometry"), QString::fromLatin1(windowGeometry.toBase64()));
    }
  }

  QJsonArray windows;
  windows.append(win);

  QJsonObject root;
  root.insert(QStringLiteral("version"), SESSION_VERSION);
  root.insert(QStringLiteral("windows"), windows);
  QString error;
  if (!writeSessionFile(root, path, &error)) {
    warnSessionSaveFailure(path, error);
  }
}

/*!
 * Save session state from ALL open windows into a single session file.
 * Called by the "Quit" action so every window is persisted.
 */
bool TabManager::saveGlobalSession(const QString& path, QString *error, bool showWarning)
{
  QJsonArray windows;
  std::vector<MainWindow *> windowOrder;
  windowOrder.reserve(static_cast<size_t>(scadApp->windowManager.getWindows().size()));
  for (auto *mainWin : scadApp->windowManager.getWindows()) {
    windowOrder.push_back(mainWin);
  }
  std::sort(windowOrder.begin(), windowOrder.end(), [](const MainWindow *a, const MainWindow *b) {
    return reinterpret_cast<std::uintptr_t>(a) < reinterpret_cast<std::uintptr_t>(b);
  });

  MainWindow *const lastActive = scadApp->windowManager.getLastActive();
  int activeWindowIndex = 0;
  int windowSerial = 0;
  for (MainWindow *mainWin : windowOrder) {
    if (mainWin == lastActive) {
      activeWindowIndex = windowSerial;
    }
    ++windowSerial;
    auto *tm = mainWin->tabManager;
    QJsonArray tabs;
    for (int i = 0; i < tm->tabWidget->count(); ++i) {
      auto *edt = static_cast<EditorInterface *>(tm->tabWidget->widget(i));
      QJsonObject obj;
      const QString sessionPath = normalizedSessionFilepathForJson(edt->filepath);
      obj.insert(QStringLiteral("filepath"), sessionPath);
      obj.insert(QStringLiteral("content"), edt->toPlainText());
      obj.insert(QStringLiteral("contentModified"), edt->isContentModified());
      obj.insert(QStringLiteral("parameterModified"), edt->parameterWidget->isModified());
      obj.insert(QStringLiteral("diskBacked"), edt->diskBacked);
      obj.insert(QStringLiteral("language"), edt->language);
      int cursorLine = 0;
      int cursorColumn = 0;
      edt->getCursorPosition(&cursorLine, &cursorColumn);
      obj.insert(QStringLiteral("cursorLine"), cursorLine);
      obj.insert(QStringLiteral("cursorColumn"), cursorColumn);
      obj.insert(QStringLiteral("firstVisibleLine"), edt->firstVisibleLine());
      const QByteArray customizerState = edt->parameterWidget->getSessionState();
      if (!customizerState.isEmpty()) {
        obj.insert(QStringLiteral("customizerState"), QString::fromUtf8(customizerState));
      }
      if (!sessionPath.isEmpty()) {
        obj.insert(QStringLiteral("diskIdentity"),
                   QString::fromStdString(MainWindow::autoReloadIdentityForPath(sessionPath)));
        obj.insert(QStringLiteral("jsonDiskIdentity"),
                   QString::fromStdString(edt->parameterWidget->getJsonAutoReloadId()));
      }
      insertLastExportIntoTabObject(obj, edt);
      tabs.append(obj);
    }
    QJsonObject win;
    win.insert(QStringLiteral("tabs"), tabs);
    win.insert(QStringLiteral("currentIndex"), tm->tabWidget->currentIndex());
    if (mainWin && mainWin->qglview) {
      QJsonObject view;
      view.insert(QStringLiteral("vpt"), vec3ToJson(mainWin->qglview->cam.getVpt()));
      view.insert(QStringLiteral("vpr"), vec3ToJson(mainWin->qglview->cam.getVpr()));
      view.insert(QStringLiteral("vpd"), mainWin->qglview->cam.zoomValue());
      view.insert(QStringLiteral("vpf"), mainWin->qglview->cam.fovValue());
      view.insert(QStringLiteral("projection"), mainWin->qglview->orthoMode()
                                                  ? QStringLiteral("orthogonal")
                                                  : QStringLiteral("perspective"));
      win.insert(QStringLiteral("viewState"), view);
    }
    if (mainWin) {
      QJsonObject findPanel;
      findPanel.insert(QStringLiteral("state"), mainWin->findState);
      findPanel.insert(QStringLiteral("text"), mainWin->findInputField->text());
      findPanel.insert(QStringLiteral("replaceText"), mainWin->replaceInputField->text());
      win.insert(QStringLiteral("findPanel"), findPanel);
      const QByteArray windowGeometry = mainWin->saveGeometry();
      if (!windowGeometry.isEmpty()) {
        win.insert(QStringLiteral("windowGeometry"), QString::fromLatin1(windowGeometry.toBase64()));
      }
    }
    windows.append(win);
  }

  QJsonObject root;
  root.insert(QStringLiteral("version"), SESSION_VERSION);
  root.insert(QStringLiteral("windows"), windows);
  root.insert(QStringLiteral("activeWindowIndex"), activeWindowIndex);

  QString localError;
  QString *targetError = error ? error : &localError;
  const bool ok = writeSessionFile(root, path, targetError);
  if (!ok && showWarning) {
    warnSessionSaveFailure(path, *targetError);
  }
  if (ok && QFileInfo(path).absoluteFilePath() == QFileInfo(getSessionFilePath()).absoluteFilePath()) {
    for (MainWindow *mainWin : windowOrder) {
      for (auto *edt : mainWin->tabManager->editorList) {
        edt->sessionMetadataModified = false;
      }
    }
  }
  return ok;
}

/*!
 * Migrate a session JSON object from \a fromVersion to SESSION_VERSION.
 * Add a case for each version transition when the schema changes.
 * Returns true on success, false if migration is not possible.
 */
bool TabManager::migrateSession(QJsonObject& root, int fromVersion)
{
  // Apply migrations sequentially: v1->v2, v2->v3, etc.
  for (int v = fromVersion; v < SESSION_VERSION; ++v) {
    switch (v) {
    case 1: {
      // Migrate v1 -> v2: wrap flat tabs/currentIndex into a "windows" array.
      QJsonArray windows;
      QJsonObject win;
      win.insert(QStringLiteral("tabs"), root.value(QStringLiteral("tabs")));
      win.insert(QStringLiteral("currentIndex"), root.value(QStringLiteral("currentIndex")));
      windows.append(win);
      root.remove(QStringLiteral("tabs"));
      root.remove(QStringLiteral("currentIndex"));
      root.insert(QStringLiteral("windows"), windows);
      break;
    }
    case 2: {
      // v2 -> v3: optional root-level activeWindowIndex (default 0 when absent).
      break;
    }
    case 3: {
      // v3 -> v4: optional per-tab diskIdentity (mtime+size at session save).
      break;
    }
    case 4: {
      // v4 -> v5: optional per-tab diskBacked (loaded from disk or saved at least once).
      break;
    }
    case 5: {
      // v5 -> v6: optional per-window windowGeometry (saveGeometry() base64 payload).
      break;
    }
    case 6: {
      // v6 -> v7: optional per-tab jsonDiskIdentity (companion customizer .json mtime+size).
      break;
    }
    default:
      // No known migration path from this version
      return false;
    }
  }
  root.insert(QStringLiteral("version"), SESSION_VERSION);
  return true;
}

TabManager::SessionFileReadStatus TabManager::readSessionFileRoot(const QString& path,
                                                                  QJsonObject *outRoot,
                                                                  QString *openError, int *tooNewVersion,
                                                                  int *migrateFailedAtVersion)
{
  if (!outRoot) {
    return SessionFileReadStatus::InvalidJson;
  }
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
    if (openError) {
      *openError = file.errorString();
    }
    return SessionFileReadStatus::OpenFailed;
  }
  const QByteArray rawData = file.readAll();
  file.close();

  const QJsonDocument doc = QJsonDocument::fromJson(rawData);
  if (!doc.isObject()) {
    return SessionFileReadStatus::InvalidJson;
  }

  QJsonObject root = doc.object();
  const int fileVersion = root.value(QStringLiteral("version")).toInt(1);

  if (fileVersion > SESSION_VERSION) {
    if (tooNewVersion) {
      *tooNewVersion = fileVersion;
    }
    return SessionFileReadStatus::TooNew;
  }

  if (fileVersion < SESSION_VERSION) {
    if (!migrateSession(root, fileVersion)) {
      if (migrateFailedAtVersion) {
        *migrateFailedAtVersion = fileVersion;
      }
      return SessionFileReadStatus::MigrateFailed;
    }
  }

  *outRoot = std::move(root);
  return SessionFileReadStatus::Ok;
}

TabManager::TooNewSessionChoice TabManager::promptTooNewSession(const QString& path, int fileVersion,
                                                                QWidget *parent)
{
  QMessageBox box(parent);
  box.setIcon(QMessageBox::Warning);
  box.setWindowTitle(_("Session Restore"));
  box.setText(QString(_("The session file was created by a newer version of PythonSCAD "
                        "(session version %1, but this build only supports up to version %2)."))
                .arg(fileVersion)
                .arg(SESSION_VERSION));
  box.setInformativeText(
    QString(_("Exit to keep the session file for use with a newer PythonSCAD, or discard it to "
              "start fresh here.\n\nSession file:\n%1"))
      .arg(path));
  auto *exitButton = box.addButton(_("Exit"), QMessageBox::RejectRole);
  auto *discardButton = box.addButton(_("Discard session"), QMessageBox::DestructiveRole);
  box.setDefaultButton(exitButton);
  box.exec();

  if (box.clickedButton() == discardButton) {
    return TooNewSessionChoice::DiscardAndContinue;
  }
  return TooNewSessionChoice::ExitKeepSession;
}

bool TabManager::restoreSession(const QString& path, int windowIndex)
{
  QJsonObject root;
  QString openErr;
  int tooNewVer = 0;
  int migrateFailVer = 0;
  const auto readSt = readSessionFileRoot(path, &root, &openErr, &tooNewVer, &migrateFailVer);
  switch (readSt) {
  case SessionFileReadStatus::OpenFailed:
    QMessageBox::warning(parent, QString(_("Session Restore")),
                         QString(_("Could not open the session file for reading:\n%1\n\n%2\n\n"
                                   "Starting with a fresh session."))
                           .arg(path)
                           .arg(openErr));
    return false;
  case SessionFileReadStatus::InvalidJson:
    QMessageBox::warning(parent, QString(_("Session Restore")),
                         QString(_("The session file is corrupt or unreadable:\n%1\n\n"
                                   "The file has not been deleted — you may inspect it manually.\n"
                                   "Starting with a fresh session."))
                           .arg(path));
    return false;
  case SessionFileReadStatus::TooNew:
    switch (promptTooNewSession(path, tooNewVer, parent)) {
    case TooNewSessionChoice::ExitKeepSession:
      setSkipSessionSave(true);
      QTimer::singleShot(0, QCoreApplication::instance(), []() {
        if (scadApp) {
          for (auto *win : scadApp->windowManager.getWindows()) {
            win->markSessionQuitting();
          }
          scadApp->quit();
        } else {
          QCoreApplication::quit();
        }
      });
      return false;
    case TooNewSessionChoice::DiscardAndContinue:
      removeSessionFile();
      QFile::remove(getAutosaveFilePath());
      return false;
    }
  case SessionFileReadStatus::MigrateFailed:
    QMessageBox::warning(
      parent, QString(_("Session Restore")),
      QString(_("The session file uses an old format (version %1) that cannot be "
                "migrated to the current format (version %2). Starting with a fresh session."))
        .arg(migrateFailVer)
        .arg(SESSION_VERSION));
    return false;
  case SessionFileReadStatus::Ok: break;
  }

  const QJsonArray windows = root.value(QStringLiteral("windows")).toArray();
  if (windowIndex < 0 || windowIndex >= windows.size()) return false;

  const QJsonObject win = windows[windowIndex].toObject();
  const QJsonObject viewState = win.value(QStringLiteral("viewState")).toObject();
  const QJsonObject findPanel = win.value(QStringLiteral("findPanel")).toObject();
  const QByteArray windowGeometry =
    QByteArray::fromBase64(win.value(QStringLiteral("windowGeometry")).toString().toLatin1());
  const QJsonArray tabs = win.value(QStringLiteral("tabs")).toArray();
  if (tabs.isEmpty()) return false;
  const int savedCurrentIndex = win.value(QStringLiteral("currentIndex")).toInt(0);
  int firstMissingIndex = -1;
  int missingCount = 0;

  // Block signals during restore to prevent tab-switch signals from triggering
  // compile/preview (which calls initPython) before the constructor is finished.
  const bool oldBlocked = tabWidget->blockSignals(true);

  // resetForNewDocument() drains deleteLater via processEvents(). Pause auto-reload and
  // hold GuiLocker so a nested timer cannot compile an intermediate tab (wrong 3D preview
  // while the restored active tab is something else).
  const bool autoReloadWasActive = parent->autoReloadTimer && parent->autoReloadTimer->isActive();
  if (parent->autoReloadTimer) {
    parent->autoReloadTimer->stop();
  }

  QVector<QString> diskIdentityAtSave;
  diskIdentityAtSave.reserve(tabs.size());
  int currentIndex = 0;

  {
    const GuiLocker restoreLock;

    for (int i = 0; i < tabs.size(); ++i) {
      const QJsonObject obj = tabs[i].toObject();
      QString filepath = obj.value(QStringLiteral("filepath")).toString().trimmed();
      QString content = obj.value(QStringLiteral("content")).toString();
      const bool contentModified = obj.value(QStringLiteral("contentModified")).toBool();
      const bool parameterModified = obj.value(QStringLiteral("parameterModified")).toBool();
      const int cursorLine = obj.value(QStringLiteral("cursorLine")).toInt(-1);
      const int cursorColumn = obj.value(QStringLiteral("cursorColumn")).toInt(-1);
      const int firstVisibleLine = obj.value(QStringLiteral("firstVisibleLine")).toInt(-1);
      const QByteArray customizerState =
        obj.value(QStringLiteral("customizerState")).toString().toUtf8();
      std::optional<int> sessionLanguage;
      if (obj.contains(QStringLiteral("language"))) {
        sessionLanguage = obj.value(QStringLiteral("language")).toInt();
      }

      const QFileInfo fileInfo(filepath);
      bool tabDiskBacked = false;
      if (obj.contains(QStringLiteral("diskBacked"))) {
        tabDiskBacked = obj.value(QStringLiteral("diskBacked")).toBool();
      } else {
        const bool onDiskNow = fileInfo.exists() && fileInfo.isFile();
        const QString savedDiskId = obj.value(QStringLiteral("diskIdentity")).toString();
        const bool hadDiskSnapshot = !savedDiskId.isEmpty();
        if (onDiskNow) {
          tabDiskBacked = true;
        } else if (hadDiskSnapshot) {
          // v4 session: file existed when saved (mtime+size recorded) — treat as disk-backed even if
          // contentModified was true (unsaved edits) or the file was deleted before restore.
          tabDiskBacked = true;
        } else {
          // Pre-v5 session: infer disk backing for stale-file warning (see diskBacked in Editor).
          tabDiskBacked = !filepath.isEmpty() && !isSessionLaunchTokenPath(filepath) &&
                          fileInfo.isAbsolute() && !isStandardUntitledFilename(filepath) &&
                          !contentModified;
        }
      }

      const bool countsAsMissing = !filepath.isEmpty() && !isSessionLaunchTokenPath(filepath) &&
                                   fileInfo.isAbsolute() && tabDiskBacked && !fileInfo.exists();
      if (countsAsMissing) {
        if (firstMissingIndex < 0) {
          firstMissingIndex = i;
        }
        ++missingCount;
      }

      // If tab had no unsaved changes, reload from disk (match behavior when app is running).
      if (!filepath.isEmpty() && !contentModified) {
        QFile diskFile(filepath);
        if (diskFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
          QTextStream in(&diskFile);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
          in.setEncoding(QStringConverter::Utf8);
#else
          in.setCodec("UTF-8");
#endif
          content = in.readAll();
          diskFile.close();
        }
      }

      EditorInterface *edt;
      if (i == 0) {
        edt = static_cast<EditorInterface *>(tabWidget->widget(0));
      } else {
        createTab(QString(), false);
        edt = editor;
      }
      setTabSessionData(edt, filepath, content, contentModified, parameterModified, customizerState,
                        sessionLanguage, tabDiskBacked);
      if (!filepath.isEmpty() && !isSessionLaunchTokenPath(filepath) && tabDiskBacked) {
        if (!parameterModified) {
          // Clean customizer: disk companion JSON is source of truth (mirrors clean design
          // content reload). Embedded setsJson may be empty/stale from older sessions.
          // customizerState only carries currentIndex + setsJson (see getSessionState);
          // group expand/scroll are not session-persisted, so resetting the widget is fine.
          const QString selectedName =
            ParameterWidget::selectedPresetNameFromSessionState(customizerState);
          edt->parameterWidget->resetForNewDocument();
          edt->parameterWidget->readFile(filepath);
          edt->parameterWidget->selectPresetByName(selectedName);
          edt->parameterWidget->setModified(false);
        } else {
          // Dirty customizer: keep session state; if companion JSON changed since save,
          // seed the fingerprint with the saved id so the next poll prompts to reload.
          // Distinguish a missing field (legacy session) from a present empty fingerprint
          // (companion was absent when the session was saved).
          const std::string currentJsonId =
            MainWindow::autoReloadIdentityForPath(ParameterWidget::companionJsonPath(filepath));
          if (obj.contains(QStringLiteral("jsonDiskIdentity"))) {
            const std::string savedJsonId =
              obj.value(QStringLiteral("jsonDiskIdentity")).toString().toStdString();
            if (MainWindow::autoReloadIdentityMatches(savedJsonId, currentJsonId)) {
              edt->parameterWidget->setJsonAutoReloadId(currentJsonId);
            } else {
              // Genuine change (or empty saved id): keep saved fingerprint so the next poll prompts.
              edt->parameterWidget->setJsonAutoReloadId(savedJsonId);
            }
          } else {
            edt->parameterWidget->primeJsonAutoReloadId(filepath);
          }
        }
      }
      if (obj.contains(QStringLiteral("lastExport"))) {
        applyLastExportFromJson(edt, obj.value(QStringLiteral("lastExport")).toObject());
      }
      if (cursorLine >= 0 && cursorColumn >= 0) {
        edt->setCursorPosition(cursorLine, cursorColumn);
      }
      if (firstVisibleLine >= 0) {
        edt->setFirstVisibleLine(firstVisibleLine);
      }

      diskIdentityAtSave.append(obj.value(QStringLiteral("diskIdentity")).toString());
    }
    // Prime autoReloadId so auto-reload does not treat an empty id as "file changed" and reload
    // over an unsaved buffer. For dirty tabs, if the on-disk file changed since the session was
    // saved (diskIdentity in JSON != current stat), keep the saved fingerprint so the next
    // fileChangedOnDisk() still reports a change and the usual reload dialog appears.
    for (int ti = 0; ti < tabWidget->count(); ++ti) {
      auto *syncEdt = static_cast<EditorInterface *>(tabWidget->widget(ti));
      if (syncEdt->filepath.isEmpty()) {
        continue;
      }
      const std::string currentId = MainWindow::autoReloadIdentityForPath(syncEdt->filepath);
      if (currentId.empty()) {
        continue;
      }
      if (!syncEdt->isContentModified()) {
        syncEdt->autoReloadId = currentId;
        continue;
      }
      const QString savedId = ti < diskIdentityAtSave.size() ? diskIdentityAtSave[ti] : QString();
      if (!savedId.isEmpty()) {
        const std::string savedStd = savedId.toStdString();
        // Legacy sessions used second-precision mtimes; match those against msec identities
        // so an untouched file does not false-trigger the external-change dialog.
        if (!MainWindow::autoReloadIdentityMatches(savedStd, currentId)) {
          syncEdt->autoReloadId = savedStd;
          continue;
        }
      }
      syncEdt->autoReloadId = currentId;
    }
    currentIndex = std::max(0, std::min(savedCurrentIndex, tabWidget->count() - 1));
    tabWidget->setCurrentIndex(currentIndex);
  }  // GuiLocker: unlock before tabSwitched so the active tab can preview normally

  tabWidget->blockSignals(oldBlocked);

  // Manually trigger the tab-switched handler now that construction is far enough along.
  tabSwitched(currentIndex);

  if (autoReloadWasActive && parent->autoReloadTimer) {
    parent->autoReloadTimer->start();
  }

  if (!findPanel.isEmpty()) {
    const QSignalBlocker findBlocker(parent->findInputField);
    const QSignalBlocker replaceBlocker(parent->replaceInputField);
    parent->findInputField->setText(findPanel.value(QStringLiteral("text")).toString());
    parent->replaceInputField->setText(findPanel.value(QStringLiteral("replaceText")).toString());
  }

  // Older sessions kept visibility on each tab; migrate the active tab only.
  const int legacyState =
    tabs[currentIndex].toObject().value(QStringLiteral("findState")).toInt(TabManager::FIND_HIDDEN);
  parent->setFindState(findPanel.value(QStringLiteral("state")).toInt(legacyState));

  if (!viewState.isEmpty() && parent && parent->qglview) {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    if (jsonToVec3(viewState.value(QStringLiteral("vpt")), &x, &y, &z)) {
      parent->qglview->cam.setVpt(x, y, z);
    }
    if (jsonToVec3(viewState.value(QStringLiteral("vpr")), &x, &y, &z)) {
      parent->qglview->cam.setVpr(x, y, z);
    }
    const double vpd = viewState.value(QStringLiteral("vpd")).toDouble(-1.0);
    if (vpd > 0.0) parent->qglview->cam.setVpd(vpd);
    const double vpf = viewState.value(QStringLiteral("vpf")).toDouble(-1.0);
    if (vpf > 0.0) parent->qglview->cam.setVpf(vpf);
    const QString projection = viewState.value(QStringLiteral("projection")).toString();
    const bool isOrthogonal = projection == QStringLiteral("orthogonal");
    parent->qglview->setOrthoMode(isOrthogonal);
    parent->viewActionOrthogonal->setChecked(isOrthogonal);
    parent->viewActionPerspective->setChecked(!isOrthogonal);
    parent->qglview->update();
    parent->viewportControlWidget->cameraChanged();
  }

  if (!windowGeometry.isEmpty() && parent) {
    parent->applySessionWindowGeometry(windowGeometry);
  }

  if (missingCount > 0) {
    QMessageBox box(parent);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(QString(_("Session Restore")));
    box.setText(QString(_("%1 file(s) could not be found on disk.")).arg(missingCount));
    box.setInformativeText(
      QString(_("The session contents were restored, but the file paths are stale.\n"
                "Use Save As to pick a new location.")));
    auto *saveAsButton = box.addButton(QString(_("Save As...")), QMessageBox::AcceptRole);
    box.addButton(QString(_("Dismiss")), QMessageBox::RejectRole);
    box.setDefaultButton(saveAsButton);
    box.exec();
    if (box.clickedButton() == saveAsButton && firstMissingIndex >= 0) {
      tabWidget->setCurrentIndex(firstMissingIndex);
      QMetaObject::invokeMethod(parent, "on_fileActionSaveAs_triggered", Qt::QueuedConnection);
    }
  }

  parent->setWindowTitle(tabWidget->tabText(tabWidget->currentIndex()).replace("&&", "&"));
  parent->updateRecentFileActions();
  return true;
}

/*!
 * Returns the number of windows stored in the session file, or 0 on error.
 * Performs lightweight parsing + optional migration without creating any GUI.
 */
int TabManager::sessionWindowCount(const QString& path)
{
  QJsonObject root;
  if (readSessionFileRoot(path, &root) != SessionFileReadStatus::Ok) return 0;
  return root.value(QStringLiteral("windows")).toArray().size();
}

int TabManager::sessionActiveWindowIndex(const QString& path)
{
  QJsonObject root;
  if (readSessionFileRoot(path, &root) != SessionFileReadStatus::Ok) return 0;

  const QJsonArray windowArray = root.value(QStringLiteral("windows")).toArray();
  const int winCount = windowArray.size();
  if (winCount <= 0) return 0;

  int idx = root.value(QStringLiteral("activeWindowIndex")).toInt(0);
  idx = std::max(0, std::min(idx, winCount - 1));
  return idx;
}

bool TabManager::sessionHasOnlyEmptyTab(const QString& path)
{
  QJsonObject root;
  if (readSessionFileRoot(path, &root) != SessionFileReadStatus::Ok) return false;

  const QJsonArray windows = root.value(QStringLiteral("windows")).toArray();
  if (windows.size() != 1) return false;

  const QJsonObject win = windows[0].toObject();
  const QJsonArray tabs = win.value(QStringLiteral("tabs")).toArray();
  if (tabs.size() != 1) return false;

  const QJsonObject tab = tabs[0].toObject();
  const QString filepath = tab.value(QStringLiteral("filepath")).toString().trimmed();
  const bool contentModified = tab.value(QStringLiteral("contentModified")).toBool();

  // Trivial session: one window, one tab, nothing saved to a path, editor not dirty.
  // Content length and customizer state are ignored — template/placeholder text and
  // preset UI alone should not force auto-restore on startup.
  return filepath.isEmpty() && !contentModified;
}

/*!
 * Remove the session file so the next launch starts with a fresh session.
 * Called when the user explicitly closes all windows (as opposed to Quit).
 */
void TabManager::removeSessionFile()
{
  const QString path = getSessionFilePath();
  QFile::remove(path);
}

void TabManager::saveError(const QIODevice& file, const std::string& msg, const QString& filepath)
{
  const std::string fileName = filepath.toStdString();
  LOG("%1$s %2$s (%3$s)", msg.c_str(), fileName, file.errorString().toStdString());

  const std::string dialogFormatStr = msg + "\n\"%1\"\n(%2)";
  const QString dialogFormat(dialogFormatStr.c_str());
  QMessageBox::warning(parent, parent->windowTitle(),
                       dialogFormat.arg(filepath).arg(file.errorString()));
}

/*!
 * Save current document.
 * Should _always_ write to disk, since this is called by SaveAs - i.e. don't
 * try to be smart and check for document modification here.
 */
bool TabManager::save(EditorInterface *edt)
{
  assert(edt != nullptr);
  if (edt->filepath.endsWith("Untitled.py")) edt->filepath = "";
  if (edt->filepath.isEmpty()) {
    return saveAs(edt);
  } else {
    return save(edt, edt->filepath);
  }
}

bool TabManager::save(EditorInterface *edt, const QString& path)
{
  // If available (>= Qt 5.1), use QSaveFile to ensure the file is not
  // destroyed if the device is full. Unfortunately this is not working
  // as advertised (at least in Qt 5.3) as it does not detect the device
  // full properly and happily commits a 0 byte file.
  // Checking the QTextStream status flag after flush() seems to catch
  // this condition.
  // FIXME jeff hayes - i have recently seen a better way to handle this, when i have found that note
  // again i will revist this
#ifdef ENABLE_PYTHON
  const bool wasUntitled = !edt->diskBacked || edt->filepath.isEmpty();
#endif
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
    saveError(file, _("Failed to open file for writing"), path);
    return false;
  }

  QTextStream writer(&file);
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
  writer.setCodec("UTF-8");
#endif
  writer << edt->toPlainText();
  writer.flush();
  bool saveOk = writer.status() == QTextStream::Ok;
  if (saveOk) {
    saveOk = file.commit();
  } else {
    file.cancelWriting();
  }
  if (saveOk) {
    LOG("Saved design '%1$s'.", path.toStdString());
    edt->parameterWidget->saveFile(path);
    edt->setContentModified(false);
    edt->parameterWidget->setModified(false);
    parent->updateRecentFiles(path);
    edt->filepath = path;
    edt->diskBacked = true;
    QSettingsCached settings;
    settings.setValue(QStringLiteral("lastOpenDirName"), QFileInfo(path).absolutePath());
#ifdef ENABLE_PYTHON
    if (edt->language == LANG_PYTHON && !python_trusted &&
        !Settings::SettingsPython::globalTrustPython.value()) {
      // First save of a user-authored buffer: the design was trusted as untitled
      // (filepath was empty) but has no per-file hash yet. Trust it immediately so
      // Preview/Render remain enabled and a persistent hash entry is written.
      // For subsequent saves of already-trusted designs, update the hash to match
      // the new on-disk content so trust persists across restarts.
      if (wasUntitled || edt->trusted) {
        edt->trustCurrent();
      }
    }
#endif
  } else {
    saveError(file, _("Error saving design"), path);
  }
  return saveOk;
}

bool TabManager::saveAs(EditorInterface *edt)
{
  assert(edt != nullptr);

  const QString initialPath = initialPathForSaveDialog(edt->filepath, edt->language);
  const auto filters = makeDesignSaveFilters(edt->language);
  QString selectedFilter = filters.primaryLabel;
  auto filename = QFileDialog::getSaveFileName(parent, _("Save File"), initialPath, filters.combined(),
                                               &selectedFilter);
  if (filename.isEmpty()) {
    return false;
  }

  auto guard = parent->scopedSetCurrentOutput();

  if (QFileInfo(filename).suffix().isEmpty()) {
    appendDesignSaveExtensionIfNeeded(filename, filters);

    // We append the suffix after getSaveFileName returns, so the path Qt validated may
    // differ from the final path; prompt if that final file already exists.
    if (!warnOverwriteIfNeeded(parent, filename)) {
      return false;
    }
  }

  return saveAs(edt, filename);
}

bool TabManager::saveAs(EditorInterface *edt, const QString& filepath)
{
  bool saveOk = save(edt, filepath);
  if (saveOk) {
    edt->resetLanguageDetection();
    parent->onLanguageActiveChanged(edt->language);
    updateTabIcon(edt);
    auto [fname, fpath] = getEditorTabNameWithModifier(edt);
    setEditorTabName(fname, fpath, edt);
    parent->setWindowTitle(fname);
    parent->updateDockTitles();
    edt->clearTemporaryFile();
  }
  return saveOk;
}

/*
 If the editor content has not yet been saved it will be saved
 to Untitled.scad in the application root directory.
 Otherwise append  "_copy" to the base file name.
 The name of the editor tab should NOT be changed
 */
bool TabManager::saveACopy(EditorInterface *edt)
{
  assert(edt != nullptr);

  const QString path = edt->filepath;

#ifdef ENABLE_PYTHON
  const QString copyExt =
    (edt->language == LANG_PYTHON) ? QStringLiteral(".py") : QStringLiteral(".scad");
#else
  const QString copyExt = QStringLiteral(".scad");
#endif

  QString suggestedBasename = untitledBasenameForLanguage(edt->language);
  if (!path.isEmpty()) {
    const QFileInfo info(path);
    suggestedBasename = info.baseName() + QStringLiteral("_copy") + copyExt;
  }

  QSettingsCached settings;
  QString startDir = settings.value(QStringLiteral("lastOpenDirName")).toString();
  if (startDir.isEmpty()) {
    startDir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
  }
  if (startDir.isEmpty()) {
    startDir = QDir::homePath();
  }
  if (!path.isEmpty()) {
    const QFileInfo info(path);
    startDir = info.absolutePath();
  }

  const auto filters = makeDesignSaveFilters(edt->language);

  QFileDialog saveCopyDialog;
  saveCopyDialog.setAcceptMode(QFileDialog::AcceptSave);
  saveCopyDialog.setWindowTitle(_("Save A Copy"));
  configureDesignSaveFileDialog(saveCopyDialog, filters);
  saveCopyDialog.setViewMode(QFileDialog::List);
  saveCopyDialog.setDirectory(startDir);
  saveCopyDialog.selectFile(suggestedBasename);

  if (saveCopyDialog.exec() != QDialog::Accepted) return false;

  auto guard = parent->scopedSetCurrentOutput();

  QStringList selectedFiles = saveCopyDialog.selectedFiles();
  if (selectedFiles.isEmpty()) return false;

  QString savefile = selectedFiles.first();

  if (savefile.isEmpty()) return false;

  if (QFileInfo(savefile).suffix().isEmpty()) {
    appendDesignSaveExtensionIfNeeded(savefile, filters);
  }

  QSaveFile file(savefile);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
    saveError(file, _("Failed to open file for writing"), savefile);
    return false;
  }
  QTextStream writer(&file);
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
  writer.setCodec("UTF-8");
#endif
  writer << edt->toPlainText();
  writer.flush();

  bool saveOk = writer.status() == QTextStream::Ok;
  if (!saveOk) file.cancelWriting();
  else {
    saveOk = file.commit();
    if (!saveOk) saveError(file, _("Error saving design"), savefile);
    else LOG("Saved design '%1$s'.", savefile.toLocal8Bit().constData());
  }
  return saveOk;
}

bool TabManager::saveAll()
{
  foreach (EditorInterface *edt, editorList) {
    if (edt->isContentModified() || edt->parameterWidget->isModified()) {
      if (!save(edt)) {
        return false;
      }
    }
  }
  return true;
}

void TabManager::zoomIn()
{
  if (editor) {
    editor->zoomIn();
  }
}

void TabManager::zoomOut()
{
  if (editor) {
    editor->zoomOut();
  }
}
