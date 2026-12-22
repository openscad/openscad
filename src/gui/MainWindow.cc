/*
 *  OpenSCAD (www.openscad.org)
 *  Copyright (C) 2009-2011 Clifford Wolf <clifford@clifford.at> and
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
#ifdef _WIN32
#include "winsock2.h"
#endif
#include "gui/MainWindow.h"

#include "gui/CSGWorker.h"
#include "gui/LoadShareDesignDialog.h"
#include "gui/ShareDesignDialog.h"
#include <QToolTip>
#include <curl/curl.h>
#include <fcntl.h>
#include "gui/ExportGcodeDialog.h"
#include "genlang/genlang.h"
#include <QApplication>
#include <QByteArray>
#include <QClipboard>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QDockWidget>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QImageWriter>
#include <QKeySequence>
#include <QLabel>
#include <QList>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMetaObject>
#include <QMimeData>
#include <QMutexLocker>
#include <QPoint>
#include <QEventLoop>
#include <QProcess>
#include <QProgressDialog>
#include <QScreen>
#include <QSettings>  //Include QSettings for direct operations on settings arrays
#include <QSignalMapper>
#include <QSignalBlocker>
#include <QSoundEffect>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStringList>
#include <QTemporaryFile>
#include <QTextEdit>
#include <QTextStream>
#include <QTime>
#include <QTimer>
#include <QToolBar>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>
#include <QByteArray>
#include <QDataStream>
#include <QDebug>
#include <QString>
#include <algorithm>
#include <boost/range/adaptor/reversed.hpp>
#include <boost/version.hpp>
#include <cassert>
#include <cctype>
#include <cstring>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <cstdint>
#include <memory>
#include <iomanip>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "openscad_gui.h"
#include "core/AST.h"
#include "core/BuiltinContext.h"
#include "core/Builtins.h"
#include "core/CSGNode.h"
#include "core/Context.h"
#include "core/EvaluationSession.h"
#include "core/Expression.h"
#include "core/RenderVariables.h"
#include "core/ScopeContext.h"
#include "core/Settings.h"
#include "core/SourceFileCache.h"
#include "core/customizer/CommentParser.h"
#include "core/node.h"
#include "core/DragPatch.h"
#include "core/parsersettings.h"
#include "core/progress.h"
#include "geometry/Geometry.h"
#include "geometry/GeometryCache.h"
#include "geometry/GeometryEvaluator.h"
#include "glview/PolySetRenderer.h"
#include "glview/RenderSettings.h"
#if not defined(USE_POLYSET_FOR_CGAL)
#include "glview/cgal/CGALRenderer.h"
#endif
#include "glview/preview/CSGTreeNormalizer.h"
#include "glview/preview/ThrownTogetherRenderer.h"
#include "gui/AboutDialog.h"
#include "gui/GeometryWorker.h"
#include "gui/ColorList.h"
#include "gui/Dock.h"
#include "gui/ai/AIDock.h"
#include "gui/Editor.h"
#include "gui/Export3mfDialog.h"
#include "gui/ExportPdfDialog.h"
#include "gui/ExportSvgDialog.h"
#include "gui/ExternalToolInterface.h"
#include "gui/ImportUtils.h"
#include "gui/LaunchingScreen.h"
#include "gui/LibraryInfoDialog.h"
#include "gui/Measurement.h"
#include "gui/OpenSCADApp.h"
#include "gui/Preferences.h"
#include "Feature.h"
#include "gui/PrintInitDialog.h"
#include "gui/ProgressWidget.h"
#include "gui/QGLView.h"
#include "gui/QSettingsCached.h"
#include "gui/QWordSearchField.h"
#include "gui/ScintillaEditor.h"
#include "gui/SettingsWriter.h"
#include "gui/TabManager.h"
#include "gui/UIUtils.h"
#include "gui/input/InputDriverEvent.h"
#include "gui/input/InputDriverManager.h"
#include "io/dxfdim.h"
#include "io/export.h"
#include "io/fileutils.h"
#include "openscad.h"
#include "platform/PlatformUtils.h"
#include "utils/exceptions.h"
#include "utils/printutils.h"
#include "version.h"

#ifdef ENABLE_CGAL
#include "geometry/cgal/CGALCache.h"
#include "geometry/cgal/CGALNefGeometry.h"
#include "geometry/cgal/cgal.h"
#endif  // ENABLE_CGAL
#ifdef ENABLE_MANIFOLD
#include "geometry/manifold/ManifoldGeometry.h"
#include "geometry/manifold/manifoldutils.h"
#endif  // ENABLE_MANIFOLD
#ifdef ENABLE_OPENCSG
#include <opencsg.h>

#include "core/CSGTreeEvaluator.h"
#include "glview/preview/OpenCSGRenderer.h"
#endif
#ifdef OPENSCAD_UPDATER
#include "gui/AutoUpdater.h"
#endif

#ifdef ENABLE_PYTHON
#include "nettle/base64.h"
#include "nettle/sha2.h"
#include "nettle/version.h"
#include "python/python_public.h"
static size_t curl_download_write(void *ptr, size_t size, size_t nmemb, void *stream)
{
  QFile *fh = (QFile *)stream;
  qint64 written = fh->write(QByteArray((const char *)ptr, size * nmemb));
  if (written < 0) return 0;
  return (size_t)written;
}

int curl_download(const std::string& url, const std::string& path, std::string *errmsg)
{
  const std::string useragent =
    std::string("PythonSCAD/") + std::string(openscad_versionnumber) + " libcurl/" LIBCURL_VERSION;
  CURLcode status = CURLE_FAILED_INIT;
  QFile fh((path).c_str());
  if (!fh.open(QIODevice::WriteOnly)) {
    LOG(message_group::Error, "Cannot open file %1$s", path.c_str());
    if (errmsg) *errmsg = std::string("cannot open destination file: ") + path;
    return -1;
  }
  LOG(message_group::Warning, "Downloading to %1$s", path.c_str());
  char errbuf[CURL_ERROR_SIZE] = {0};
  CURL *curl = curl_easy_init();
  if (curl) {
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &fh);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curl_download_write);
    curl_easy_setopt(curl, CURLOPT_FORBID_REUSE, 1L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 10L);
#if CURL_AT_LEAST_VERSION(7, 85, 0)
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
#else
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS, CURLPROTO_HTTP | CURLPROTO_HTTPS);
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, CURLPROTO_HTTP | CURLPROTO_HTTPS);
#endif
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, useragent.c_str());
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 300L);
#if defined(_WIN32) && defined(CURLSSLOPT_NATIVE_CA)
    // Use the Windows certificate store for HTTPS verification. Without
    // this, libcurl builds linked against OpenSSL/wolfSSL on Windows
    // have no CA bundle and every HTTPS request fails with
    // CURLE_PEER_FAILED_VERIFICATION. Harmless on Schannel builds where
    // it is already the default behavior.
    curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, (long)CURLSSLOPT_NATIVE_CA);
#endif

    status = curl_easy_perform(curl);
    curl_easy_cleanup(curl);
  }
  fh.close();
  if (status != CURLE_OK) {
    const char *detail = (errbuf[0] != '\0') ? errbuf : curl_easy_strerror(status);
    LOG(message_group::Error, "Could not download %1$s: %2$s", url.c_str(), detail);
    if (errmsg) *errmsg = detail;
    QFile::remove(path.c_str());
    return -1;
  }
  return 0;
}
// Functions for the pyqt connector

std::string editorGetCallArgs(int pos)
{
  if (mainwindow_global == nullptr) return "";
  MainWindow *mw = (MainWindow *)mainwindow_global;
  ScintillaEditor *si = dynamic_cast<ScintillaEditor *>(mw->activeEditor);
  if (si == nullptr) return "";

  long closePos = si->qsci->SendScintilla(QsciScintillaBase::SCI_BRACEMATCH, (long)(pos - 1), (long)0);
  if (closePos < 0 || closePos <= pos) {
    return "";  // No matching ")": this is a new, incomplete call.
  }

  const auto length = closePos - pos;
  QByteArray argsText((int)length + 1, '\0');
  si->qsci->SendScintilla(QsciScintillaBase::SCI_GETTEXTRANGE, (long)pos, closePos, argsText.data());
  return std::string(argsText.constData(), (size_t)length);
}

void editorReplaceCallArgs(int pos, const char *newText)
{
  if (mainwindow_global == nullptr) return;
  MainWindow *mw = (MainWindow *)mainwindow_global;
  if (mw->activeEditor == nullptr) return;
  ScintillaEditor *si = dynamic_cast<ScintillaEditor *>(mw->activeEditor);
  if (si == nullptr) return;

  int lineOpen, colOpen;
  si->qsci->lineIndexFromPosition(pos, &lineOpen, &colOpen);

  long closePos = si->qsci->SendScintilla(QsciScintillaBase::SCI_BRACEMATCH, (long)(pos - 1), (long)0);
  QString qtext = QString::fromUtf8(newText);
  QString finalText;

  if (closePos >= pos) {
    int lineClose, colClose;
    si->qsci->lineIndexFromPosition((int)closePos, &lineClose, &colClose);
    si->qsci->setSelection(lineOpen, colOpen, lineClose, colClose);
    si->qsci->replaceSelectedText(qtext);
    finalText = qtext;
  } else {
    long cursorPos = si->qsci->SendScintilla(QsciScintillaBase::SCI_GETCURRENTPOS);
    if (cursorPos < pos) cursorPos = pos;
    int lineCursor, colCursor;
    si->qsci->lineIndexFromPosition((int)cursorPos, &lineCursor, &colCursor);
    si->qsci->setSelection(lineOpen, colOpen, lineCursor, colCursor);
    finalText = qtext + ")";
    si->qsci->replaceSelectedText(finalText);
  }

  int newLines = finalText.count('\n');
  if (newLines == 0) {
    si->qsci->setCursorPosition(lineOpen, colOpen + finalText.length());
  } else {
    int lastLineLen = finalText.section('\n', -1).length();
    si->qsci->setCursorPosition(lineOpen + newLines, lastLineLen);
  }
}

#endif  // ifdef ENABLE_PYTHON

// Global application state
unsigned int GuiLocker::guiLocked = 0;

bool MainWindow::undockMode = false;
bool MainWindow::reorderMode = false;
const int MainWindow::tabStopWidth = 15;
QElapsedTimer *MainWindow::progressThrottle = new QElapsedTimer();

namespace {

const int autoReloadPollingPeriodMS = 200;
const char copyrighttext[] =
  "<p>Copyright (C) 2009-2026 The OpenSCAD Developers</p>"
  "<p>Copyright (C) 2024-2026 The PythonSCAD Developers</p>"
  "<p>This program is free software; you can redistribute it and/or modify "
  "it under the terms of the GNU General Public License as published by "
  "the Free Software Foundation; either version 2 of the License, or "
  "(at your option) any later version.<p>";

struct DockFocus {
  Dock *widget;
  std::function<void(MainWindow *)> focus;
};

size_t findLastAddParameterEvaluationEnd(const std::string& source)
{
  const std::string needle = "add_parameter";
  const size_t pos = source.rfind(needle);
  if (pos == std::string::npos) {
    return std::string::npos;
  }

  size_t i = pos + needle.size();
  while (i < source.size() && std::isspace(static_cast<unsigned char>(source[i]))) {
    ++i;
  }

  // Keep legacy behavior for malformed/non-call matches.
  if (i >= source.size() || source[i] != '(') {
    const size_t lineEnd = source.find('\n', pos);
    return lineEnd == std::string::npos ? source.size() : lineEnd;
  }

  enum class StringState { None, Single, Double, TripleSingle, TripleDouble };
  StringState stringState = StringState::None;
  int parenDepth = 0;
  bool escaped = false;

  for (; i < source.size(); ++i) {
    const char c = source[i];

    if (stringState == StringState::Single || stringState == StringState::Double) {
      if (escaped) {
        escaped = false;
        continue;
      }
      if (c == '\\') {
        escaped = true;
        continue;
      }
      if ((stringState == StringState::Single && c == '\'') ||
          (stringState == StringState::Double && c == '"')) {
        stringState = StringState::None;
      }
      continue;
    }

    if (stringState == StringState::TripleSingle) {
      if (escaped) {
        escaped = false;
        continue;
      }
      if (c == '\\') {
        escaped = true;
        continue;
      }
      if (i + 2 < source.size() && source[i] == '\'' && source[i + 1] == '\'' && source[i + 2] == '\'') {
        stringState = StringState::None;
        i += 2;
      }
      continue;
    }

    if (stringState == StringState::TripleDouble) {
      if (escaped) {
        escaped = false;
        continue;
      }
      if (c == '\\') {
        escaped = true;
        continue;
      }
      if (i + 2 < source.size() && source[i] == '"' && source[i + 1] == '"' && source[i + 2] == '"') {
        stringState = StringState::None;
        i += 2;
      }
      continue;
    }

    if (c == '#') {
      const size_t nextLine = source.find('\n', i);
      if (nextLine == std::string::npos) {
        break;
      }
      i = nextLine;
      continue;
    }

    if (c == '\'') {
      if (i + 2 < source.size() && source[i + 1] == '\'' && source[i + 2] == '\'') {
        stringState = StringState::TripleSingle;
        i += 2;
      } else {
        stringState = StringState::Single;
      }
      continue;
    }

    if (c == '"') {
      if (i + 2 < source.size() && source[i + 1] == '"' && source[i + 2] == '"') {
        stringState = StringState::TripleDouble;
        i += 2;
      } else {
        stringState = StringState::Double;
      }
      continue;
    }

    if (c == '(') {
      ++parenDepth;
      continue;
    }

    if (c == ')') {
      --parenDepth;
      if (parenDepth == 0) {
        const size_t lineEnd = source.find('\n', i);
        return lineEnd == std::string::npos ? source.size() : lineEnd;
      }
    }
  }

  // Fall back to file end if call appears unterminated.
  return source.size();
}

QAction *findAction(const QList<QAction *>& actions, const std::string& name)
{
  for (const auto action : actions) {
    if (action->objectName().toStdString() == name) {
      return action;
    }
    if (action->menu()) {
      auto foundAction = findAction(action->menu()->actions(), name);
      if (foundAction) return foundAction;
    }
  }
  return nullptr;
}

void fileExportedMessage(const QString& format, const QString& filename)
{
  LOG("%1$s export finished: %2$s", format.toUtf8().constData(), filename.toUtf8().constData());
}

void removeExportActions(QToolBar *toolbar, QAction *action)
{
  int idx = toolbar->actions().indexOf(action);
  while (idx > 0) {
    QAction *a = toolbar->actions().at(idx - 1);
    if (a->objectName().isEmpty())  // separator
      break;
    toolbar->removeAction(a);
    idx--;
  }
}

std::unique_ptr<ExternalToolInterface> createExternalToolService(print_service_t serviceType,
                                                                 const QString& serviceName,
                                                                 FileFormat fileFormat)
{
  switch (serviceType) {
  case print_service_t::NONE:
    // TODO: Print warning
    return nullptr;
    break;
  case print_service_t::PRINT_SERVICE: {
    if (const auto printService = PrintService::getPrintService(serviceName.toStdString())) {
      return createExternalPrintService(printService, fileFormat);
    }
    LOG("Unknown print service \"%1$s\"", serviceName.toStdString());
    return nullptr;
    break;
  }
  case print_service_t::OCTOPRINT:         return createOctoPrintService(fileFormat); break;
  case print_service_t::LOCAL_APPLICATION: return createLocalProgramService(fileFormat); break;
  }
  return {};
}

}  // namespace

void MainWindow::addMenuItemCB(QString callback)
{
#ifdef ENABLE_PYTHON
  const auto cb_err = evaluatePython(callback.toStdString());
  if (!cb_err.empty()) std::cerr << cb_err << std::flush;
#endif
}

#ifdef ENABLE_PYTHON
void MainWindow::addMenuItem(const char *menuname, const char *itemname, const char *callback)
{
  // Find or create menu
  QMenu *menu_found = nullptr;
  foreach (QAction *menu, menubar->actions()) {
    if (menu->menu()) {
      const char *menutext = qUtf8Printable(menu->text());
      if (strstr(menutext, menuname) != nullptr) menu_found = menu->menu();
    }
  }

  if (menu_found == nullptr) {
    menu_found = new QMenu(menubar);
    menu_found->setObjectName(QString(menuname));
    menu_found->setTitle(q_(menuname, nullptr));
    menu_found->show();
    menubar->addAction(menu_found->menuAction());
  }

  // Create Menu Item
  QAction *my_menu_item = new QAction(this);
  my_menu_item->setObjectName(itemname);
  my_menu_item->setText(q_(itemname, nullptr));
  connect(my_menu_item, SIGNAL(triggered()), addmenu_mapper, SLOT(map()));
  addmenu_mapper->setMapping(my_menu_item, callback);
  menu_found->addAction(my_menu_item);

  //  menubar->show();
}

MainWindow *addmenuitem_this = nullptr;
void add_menuitem_trampoline(const char *menuname, const char *itemname, const char *callback)
{
  if (addmenuitem_this == nullptr) return;
  addmenuitem_this->addMenuItem(menuname, itemname, callback);
}

std::string MainWindow::loadInitFile(void)
{
  std::string path = lookup_file(".pythonscadrc", PlatformUtils::pythonUserConfigPath());
  if (path.size() == 0) return "";
  std::ifstream fh(path);

  // confirm file opening
  if (!fh.is_open()) return "";
  std::string line, content;
  while (getline(fh, line)) {
    content += line;
    content += "\n";
  }
  return content;
}

void MainWindow::customSetup(void)
{
  // check if .pythonscadrc is available and readable
  //
  std::string content = loadInitFile();
  if (content == "") return;

  this->addmenu_mapper = new QSignalMapper(this);
  connect(this->addmenu_mapper, &QSignalMapper::mappedString, this, &MainWindow::addMenuItemCB);
  const auto& venv = venvBinDirFromSettings();
  const auto& binDir = venv.empty() ? PlatformUtils::applicationPath() : venv;
  initPython(binDir, "", nullptr);
  auto init_err = evaluatePython(content);
  if (!init_err.empty()) std::cerr << init_err << std::flush;
  addmenuitem_this = this;
  mainwindow_global = this;
  auto setup_err = evaluatePython("setup()");
  if (!setup_err.empty()) std::cerr << setup_err << std::flush;
  addmenuitem_this = nullptr;
  snapshotPythonInventory();
  finishPython();
}

#endif

MainWindow::MainWindow(const QStringList& filenames) : rubberBandManager(this)
{
  setupWindow();
  setupMenusAndActions();

  // Workers, timers etc.
  // Set up early as some reactions to GUI state changes may trigger
  setupCoreSubsystems();

  // Docks
  setupConsole();
  auto guard = scopedSetCurrentOutput();

  setupStatusBar();
  setupAnimate();

  setupEditor(filenames);
  setupCustomizer();
  setupErrorLog();
  setupFontList();
  setupColorList();
  setupAIDock();
  setupDocks();

  setup3DView();
  setupViewportControl();
  updateStatusBar(nullptr);
  updateLanguageLabel();
  setupInput();
  setupPreferences();
#ifdef ENABLE_PYTHON
  customSetup();
#endif

  restoreWindowState();

  this->hideFind();
  show();
  openRemainingFiles(filenames);
}

void MainWindow::setAllMouseViewActions()
{
  // Set the mouse actions to those held in the settings.
  this->qglview->setMouseActions(MouseConfig::MouseAction::LEFT_CLICK,
                                 MouseConfig::viewActionArrays.at(static_cast<MouseConfig::ViewAction>(
                                   Settings::Settings::inputMouseLeftClick.value())));
  this->qglview->setMouseActions(MouseConfig::MouseAction::MIDDLE_CLICK,
                                 MouseConfig::viewActionArrays.at(static_cast<MouseConfig::ViewAction>(
                                   Settings::Settings::inputMouseMiddleClick.value())));
  this->qglview->setMouseActions(MouseConfig::MouseAction::RIGHT_CLICK,
                                 MouseConfig::viewActionArrays.at(static_cast<MouseConfig::ViewAction>(
                                   Settings::Settings::inputMouseRightClick.value())));
  this->qglview->setMouseActions(MouseConfig::MouseAction::SHIFT_LEFT_CLICK,
                                 MouseConfig::viewActionArrays.at(static_cast<MouseConfig::ViewAction>(
                                   Settings::Settings::inputMouseShiftLeftClick.value())));
  this->qglview->setMouseActions(MouseConfig::MouseAction::SHIFT_MIDDLE_CLICK,
                                 MouseConfig::viewActionArrays.at(static_cast<MouseConfig::ViewAction>(
                                   Settings::Settings::inputMouseShiftMiddleClick.value())));
  this->qglview->setMouseActions(MouseConfig::MouseAction::SHIFT_RIGHT_CLICK,
                                 MouseConfig::viewActionArrays.at(static_cast<MouseConfig::ViewAction>(
                                   Settings::Settings::inputMouseShiftRightClick.value())));
  this->qglview->setMouseActions(MouseConfig::MouseAction::CTRL_LEFT_CLICK,
                                 MouseConfig::viewActionArrays.at(static_cast<MouseConfig::ViewAction>(
                                   Settings::Settings::inputMouseCtrlLeftClick.value())));
  this->qglview->setMouseActions(MouseConfig::MouseAction::CTRL_MIDDLE_CLICK,
                                 MouseConfig::viewActionArrays.at(static_cast<MouseConfig::ViewAction>(
                                   Settings::Settings::inputMouseCtrlMiddleClick.value())));
  this->qglview->setMouseActions(MouseConfig::MouseAction::CTRL_RIGHT_CLICK,
                                 MouseConfig::viewActionArrays.at(static_cast<MouseConfig::ViewAction>(
                                   Settings::Settings::inputMouseCtrlRightClick.value())));
  this->qglview->setMouseActions(MouseConfig::MouseAction::CTRL_SHIFT_LEFT_CLICK,
                                 MouseConfig::viewActionArrays.at(static_cast<MouseConfig::ViewAction>(
                                   Settings::Settings::inputMouseCtrlShiftLeftClick.value())));
  this->qglview->setMouseActions(MouseConfig::MouseAction::CTRL_SHIFT_MIDDLE_CLICK,
                                 MouseConfig::viewActionArrays.at(static_cast<MouseConfig::ViewAction>(
                                   Settings::Settings::inputMouseCtrlShiftMiddleClick.value())));
  this->qglview->setMouseActions(MouseConfig::MouseAction::CTRL_SHIFT_RIGHT_CLICK,
                                 MouseConfig::viewActionArrays.at(static_cast<MouseConfig::ViewAction>(
                                   Settings::Settings::inputMouseCtrlShiftRightClick.value())));
}

void MainWindow::onNavigationOpenContextMenu()
{
  navigationMenu->exec(QCursor::pos());
}

void MainWindow::onNavigationCloseContextMenu()
{
  rubberBandManager.hide();
}

void MainWindow::onNavigationTriggerContextMenuEntry()
{
  auto *action = qobject_cast<QAction *>(sender());
  if (!action || !action->property("id").isValid()) return;

  Dock *dock = action->property("id").value<Dock *>();
  assert(dock != nullptr);

  dock->show();
  dock->raise();
  dock->setFocus();

  // Forward the focus on the content of the tabmanager
  if (dock == editorDock) {
    tabManager->setFocus();
  }
}

void MainWindow::onNavigationHoveredContextMenuEntry()
{
  auto *action = qobject_cast<QAction *>(sender());
  if (!action || !action->property("id").isValid()) return;

  Dock *dock = action->property("id").value<Dock *>();
  assert(dock != nullptr);

  // Hover signal is emitted at each mouse move, to avoid excessive
  // load we only raise/emphasize if it is not yet done.
  if (rubberBandManager.isEmphasized(dock)) return;

  dock->raise();
  rubberBandManager.emphasize(dock);
}

void MainWindow::addExportActions(QToolBar *toolbar, QAction *action) const
{
  // Toolbar Export 3D == File > Export... / Export to …
  toolbar->insertAction(action, this->fileActionExport);
  // Toolbar Export 2D == Export as… (distinct from remembered Export)
  toolbar->insertAction(action, this->fileActionExportAs);
}

void MainWindow::updateExportActions()
{
  removeExportActions(editortoolbar, this->designAction3DPrint);
  addExportActions(editortoolbar, this->designAction3DPrint);

  // handle the hide/show of export action in view toolbar according to the visibility of editor dock
  removeExportActions(viewerToolBar, this->viewActionViewAll);
  if (!editorDock->isVisible()) {
    addExportActions(viewerToolBar, this->viewActionViewAll);
  }
  updateExportToolbarIcon();
}

void MainWindow::openFileFromPath(const QString& path, int line)
{
  if (editorDock->isVisible()) {
    auto guard = scopedSetCurrentOutput();
    activeEditor->setFocus();
    if (!path.isEmpty()) tabManager->open(path);
    activeEditor->setFocus();
    activeEditor->setCursorPosition(line, 0);
  }
}

void MainWindow::toolTipShow(QPoint pt, QString msg)
{
  QPoint pos = QCursor::pos();
  QToolTip::showText(pos, msg, this);
}

void MainWindow::dragPoint(Vector3d pt, Vector3d newpt, Vector3d dir)
{
  if (this->rootNode == nullptr) return;
  if (!dragActive) {
    // Start of a new gesture: wait for a running compile/render to finish
    // before touching the node tree (the worker thread may still read it).
    dragActive = true;
    dragKeepView = true;
    dragBeginPending = true;
    dragEndRequested = false;
    dragResult = DragResult();
  }
  dragPendingPt = pt;
  dragPendingNewPt = newpt;
  dragPendingDir = dir;
  dragPending = true;
  // Coalesce mouse events: at most one re-evaluation per timer period, always
  // with the newest position. Events are no longer dropped while the GUI is locked.
  if (!dragTimer->isActive()) dragTimer->start(20);
}

void MainWindow::dragPointEnd(Vector3d /*pt*/)
{
  if (!dragActive) return;
  dragEndRequested = true;
  if (!dragTimer->isActive()) dragTimer->start(0);
}

void MainWindow::dragProcess()
{
  if (!dragActive) return;
  if (GuiLocker::isLocked()) {  // previous compile/render still running
    dragTimer->start(20);
    return;
  }
  if (this->rootNode == nullptr) {
    dragActive = false;
    return;
  }
  if (dragBeginPending) {
    this->rootNode->dragBegin();
    dragBeginPending = false;
  }
  if (dragPending) {
    dragPending = false;
    dragResult.anchor[0] = NAN;
    this->rootNode->dragPoint(dragPendingPt, dragPendingNewPt, dragPendingDir, dragResult);
    if (!dragEndRequested) {
      if (!std::isnan(dragResult.anchor[0])) {
        SelectedObject obj = {
          .type = SelectionType::SELECTION_POINT,
        };
        obj.pt.push_back(dragResult.anchor);
        qglview->drag_obj = std::make_shared<SelectedObject>(obj);
        qglview->update();
      }
      GuiLocker::lock();
      compileDone(true);
      return;
    }
  }
  if (dragEndRequested) dragFinish();
}

void MainWindow::dragFinish()
{
  dragActive = false;
  dragEndRequested = false;
  qglview->drag_obj = nullptr;
  qglview->update();

  const std::string sourcecode = std::string(this->lastCompiledDoc.toUtf8().constData());
  std::string patched;
  if (applyDragResult(sourcecode, dragResult, patched)) {
    int line = 0, col = 0;
    activeEditor->getCursorPosition(&line, &col);
    const int firstLine = activeEditor->firstVisibleLine();
    activeEditor->setText(QString::fromUtf8(patched.c_str()));
    activeEditor->setCursorPosition(line, col);
    activeEditor->setFirstVisibleLine(firstLine);
  } else if (!dragResult.mods.empty()) {
    LOG(message_group::UI_Warning,
        "Drag: could not find the dragged value in the source (mark it as string, e.g. \"10\").");
  }
  dragResult = DragResult();

  // Re-evaluate the script so the node tree matches the source again. This also
  // makes the next drag work without pressing F5/F6 manually.
  if (dragLastWasRender) on_designActionRender_triggered();
  else actionRenderPreview();
}

void MainWindow::addKeyboardShortCut(const QList<QAction *>& actions)
{
  for (auto& action : actions) {
    // prevent adding shortcut twice if action is added to multiple toolbars
    if (action->toolTip().contains("&nbsp;")) {
      continue;
    }

    const QString shortCut(action->shortcut().toString(QKeySequence::NativeText));
    if (shortCut.isEmpty()) {
      continue;
    }

    const QString toolTip(
      "%1 &nbsp;<span style=\"color: gray; font-size: small; font-style: italic\">%2</span>");
    action->setToolTip(toolTip.arg(action->toolTip(), shortCut));
  }
}

void MainWindow::onAxisChanged(InputEventAxisChanged *)
{
}

void MainWindow::onButtonChanged(InputEventButtonChanged *)
{
}

void MainWindow::onTranslateEvent(InputEventTranslate *event)
{
  const double zoomFactor = 0.001 * qglview->cam.zoomValue();

  if (event->viewPortRelative) {
    qglview->translate(event->x, event->y, event->z, event->relative, true);
  } else {
    qglview->translate(zoomFactor * event->x, event->y, zoomFactor * event->z, event->relative, false);
  }
}

void MainWindow::onRotateEvent(InputEventRotate *event)
{
  qglview->rotate(event->x, event->y, event->z, event->relative);
}

void MainWindow::onRotate2Event(InputEventRotate2 *event)
{
  qglview->rotate2(event->x, event->y, event->z);
}

void MainWindow::onActionEvent(InputEventAction *event)
{
  const std::string actionName = event->action;
  if (actionName.find("::") == std::string::npos) {
    QAction *action = findAction(this->menuBar()->actions(), actionName);
    if (action) {
      action->trigger();
    } else if ("viewActionTogglePerspective" == actionName) {
      viewTogglePerspective();
    }
  } else {
    const std::string target = actionName.substr(0, actionName.find("::"));
    if (target == "animate") {
      this->animateWidget->onActionEvent(event);
    } else {
      std::cout << "unknown onActionEvent target: " << actionName << std::endl;
    }
  }
}

void MainWindow::onZoomEvent(InputEventZoom *event)
{
  qglview->zoom(event->zoom, event->relative);
}

void MainWindow::loadViewSettings()
{
  const QSettingsCached settings;

  if (settings.value("view/showEdges").toBool()) {
    viewActionShowEdges->setChecked(true);
  }
  if (settings.value("view/showAxes", true).toBool()) {
    viewActionShowAxes->setChecked(true);
  }
  if (settings.value("view/showCrosshairs").toBool()) {
    viewActionShowCrosshairs->setChecked(true);
  }
  if (settings.value("view/showScaleProportional", true).toBool()) {
    viewActionShowScaleProportional->setChecked(true);
  }
  viewTogglePerspective();

  updateUndockMode(GlobalPreferences::inst()->getValue("advanced/undockableWindows").toBool());
  updateReorderMode(GlobalPreferences::inst()->getValue("advanced/reorderWindows").toBool());
}

void MainWindow::loadDesignSettings()
{
  const QSettingsCached settings;
  if (settings.value("design/autoReload", false).toBool()) {
    designActionAutoReload->setChecked(true);
  }
  auto polySetCacheSizeMB = GlobalPreferences::inst()->getValue("advanced/polysetCacheSizeMB").toUInt();
  GeometryCache::instance()->setMaxSizeMB(polySetCacheSizeMB);
  auto cgalCacheSizeMB = GlobalPreferences::inst()->getValue("advanced/cgalCacheSizeMB").toUInt();
  CGALCache::instance()->setMaxSizeMB(cgalCacheSizeMB);
  scadApp->setRenderBackend3D(
    renderBackend3DFromString(
      GlobalPreferences::inst()->getValue("advanced/renderBackend3D").toString().toStdString())
      .value_or(DEFAULT_RENDERING_BACKEND_3D));
}

void MainWindow::updateUndockMode(bool undockMode)
{
  MainWindow::undockMode = undockMode;
  if (undockMode) {
    editorDock->setFeatures(editorDock->features() | QDockWidget::DockWidgetFloatable);
    consoleDock->setFeatures(consoleDock->features() | QDockWidget::DockWidgetFloatable);
    parameterDock->setFeatures(parameterDock->features() | QDockWidget::DockWidgetFloatable);
    errorLogDock->setFeatures(errorLogDock->features() | QDockWidget::DockWidgetFloatable);
    animateDock->setFeatures(animateDock->features() | QDockWidget::DockWidgetFloatable);
    fontListDock->setFeatures(fontListDock->features() | QDockWidget::DockWidgetFloatable);
    colorListDock->setFeatures(colorListDock->features() | QDockWidget::DockWidgetFloatable);
    viewportControlDock->setFeatures(viewportControlDock->features() | QDockWidget::DockWidgetFloatable);
    aiDock->setFeatures(aiDock->features() | QDockWidget::DockWidgetFloatable);
  } else {
    if (editorDock->isFloating()) {
      editorDock->setFloating(false);
    }
    editorDock->setFeatures(editorDock->features() & ~QDockWidget::DockWidgetFloatable);

    if (consoleDock->isFloating()) {
      consoleDock->setFloating(false);
    }
    consoleDock->setFeatures(consoleDock->features() & ~QDockWidget::DockWidgetFloatable);

    if (parameterDock->isFloating()) {
      parameterDock->setFloating(false);
    }
    parameterDock->setFeatures(parameterDock->features() & ~QDockWidget::DockWidgetFloatable);

    if (errorLogDock->isFloating()) {
      errorLogDock->setFloating(false);
    }
    errorLogDock->setFeatures(errorLogDock->features() & ~QDockWidget::DockWidgetFloatable);

    if (animateDock->isFloating()) {
      animateDock->setFloating(false);
    }
    animateDock->setFeatures(animateDock->features() & ~QDockWidget::DockWidgetFloatable);

    if (fontListDock->isFloating()) {
      fontListDock->setFloating(false);
    }
    fontListDock->setFeatures(fontListDock->features() & ~QDockWidget::DockWidgetFloatable);

    if (colorListDock->isFloating()) {
      colorListDock->setFloating(false);
    }
    colorListDock->setFeatures(colorListDock->features() & ~QDockWidget::DockWidgetFloatable);

    if (viewportControlDock->isFloating()) {
      viewportControlDock->setFloating(false);
    }
    viewportControlDock->setFeatures(viewportControlDock->features() &
                                     ~QDockWidget::DockWidgetFloatable);

    if (aiDock->isFloating()) {
      aiDock->setFloating(false);
    }
    aiDock->setFeatures(aiDock->features() & ~QDockWidget::DockWidgetFloatable);
  }
}

void MainWindow::updateReorderMode(bool reorderMode)
{
  MainWindow::reorderMode = reorderMode;
  for (auto& [dock, name] : docks) {
    dock->setTitleBarVisibility(reorderMode);
  }
}

MainWindow::~MainWindow()
{
  // Mark that we're being destroyed so eventFilter won't access freed members
  isBeingDestroyed = true;

  delete this->geometryWorker;
}

void MainWindow::showProgress()
{
  updateStatusBar(qobject_cast<ProgressWidget *>(sender()));
}

void MainWindow::report_func(const std::shared_ptr<const AbstractNode>&, void *vp, int mark)
{
  auto thisp = static_cast<MainWindow *>(vp);
  if (thisp->renderCancelRequested.load()) throw ProgressCancelException();
  // limit to progress bar update calls to 5 per second
  static const qint64 MIN_TIMEOUT = 200;
  if (progressThrottle->hasExpired(MIN_TIMEOUT)) {
    progressThrottle->start();

    auto v = static_cast<int>((mark * 1000.0) / progress_report_count);
    auto permille = v < 1000 ? v : 999;
    if (permille > thisp->progresswidget->value()) {
      QMetaObject::invokeMethod(thisp->progresswidget, "setValue", Qt::QueuedConnection,
                                Q_ARG(int, permille));
      QApplication::processEvents();
    }

    // FIXME: Check if cancel was requested by e.g. Application quit
    if (thisp->progresswidget->wasCanceled()) throw ProgressCancelException();
  }
}

bool MainWindow::network_progress_func(const double permille)
{
  QMetaObject::invokeMethod(this->progresswidget, "setValue", Qt::QueuedConnection,
                            Q_ARG(int, (int)permille));
  return (progresswidget && progresswidget->wasCanceled());
}

void MainWindow::updateRecentFiles(const QString& FileSavedOrOpened)
{
  // Check that the canonical file path exists - only update recent files
  // if it does. Should prevent empty list items on initial open etc.
  QSettingsCached settings;  // already set up properly via main.cpp
  auto files = settings.value("recentFileList").toStringList();
  files.removeAll(FileSavedOrOpened);
  files.prepend(FileSavedOrOpened);
  while (files.size() > UIUtils::maxRecentFiles) files.removeLast();
  settings.setValue("recentFileList", files);

  for (auto& widget : QApplication::topLevelWidgets()) {
    auto mainWin = qobject_cast<MainWindow *>(widget);
    if (mainWin) {
      mainWin->updateRecentFileActions();
    }
  }
}

/*!
   compiles the design. Calls compileDone() if anything was compiled
 */
void MainWindow::compile(bool reload, bool forcedone)
{
  OpenSCAD::hardwarnings = GlobalPreferences::inst()->getValue("advanced/enableHardwarnings").toBool();
  OpenSCAD::traceDepth = GlobalPreferences::inst()->getValue("advanced/traceDepth").toUInt();
  OpenSCAD::traceUsermoduleParameters =
    GlobalPreferences::inst()->getValue("advanced/enableTraceUsermoduleParameters").toBool();
  OpenSCAD::parameterCheck =
    GlobalPreferences::inst()->getValue("advanced/enableParameterCheck").toBool();
  OpenSCAD::rangeCheck =
    GlobalPreferences::inst()->getValue("advanced/enableParameterRangeCheck").toBool();

  try {
    bool shouldcompiletoplevel = false;
    bool didcompile = false;

    resetCompileMessageCounts();

    this->renderStatistic.start();

    // Reload checks the timestamp of the toplevel file and refreshes if necessary,
    if (reload) {
      // Refresh files if it has changed on disk
      if (fileChangedOnDisk() && checkEditorModified()) {
        shouldcompiletoplevel =
          tabManager->refreshDocument();  // don't compile if we couldn't open the file
        if (shouldcompiletoplevel &&
            GlobalPreferences::inst()->getValue("advanced/autoReloadRaise").toBool()) {
          // reloading the 'same' document brings the 'old' one to front.
          this->raise();
        }
      }
      // If the file has some content and there is no currently compiled content,
      // then we force the top level compilation.
      else {
        auto current_doc = activeEditor->toPlainText();
        if (current_doc.size() && lastCompiledDoc.size() == 0) {
          shouldcompiletoplevel = true;
        }
      }
      // Companion customizer JSON is independent of the design text; refresh when it changes.
      // Force a recompile so widget values from a JSON-only change reach the preview
      // (autoPreview is blocked while GuiLocker is held on this path).
      if (maybeReloadCompanionJson()) {
        shouldcompiletoplevel = true;
      }
    } else {
      shouldcompiletoplevel = true;
    }

    if (this->parsedFile) {
      auto mtime = this->parsedFile->includesChanged();
      if (mtime > this->includesMTime) {
        this->includesMTime = mtime;
        shouldcompiletoplevel = true;
      }
    }

    // Parsing and dependency handling must run to completion even with stop on errors to prevent auto
    // reload picking up where it left off, thwarting the stop, so we turn off exceptions in PRINT.
    no_exceptions_for_warnings();
    if (shouldcompiletoplevel) {
      initialize_rng();
      this->errorLogWidget->clearModel();
      if (GlobalPreferences::inst()->getValue("advanced/consoleAutoClear").toBool()) {
        this->console->clear();
      }
      if (activeEditor->isContentModified()) saveBackup();
      parseTopLevelDocument();
      didcompile = true;
    }

    if (didcompile && parser_error_pos != lastParserErrorPos) {
      if (lastParserErrorPos >= 0) emit unhighlightLastError();
      if (parser_error_pos >= 0) emit highlightError(parser_error_pos);
      lastParserErrorPos = parser_error_pos;
    }

    if (this->rootFile) {
      auto mtime = this->rootFile->handleDependencies();
      if (mtime > this->depsMTime) {
        this->depsMTime = mtime;
        LOG("Used file cache size: %1$d files", SourceFileCache::instance()->size());
        didcompile = true;
      }
    }

    // Had any errors in the parse that would have caused exceptions via PRINT.
    if (would_have_thrown()) throw HardWarningException("");
    // If we're auto-reloading, listen for a cascade of changes by starting a timer
    // if something changed _and_ there are any external dependencies
    if (reload && didcompile && this->rootFile) {
      if (this->rootFile->hasIncludes() || this->rootFile->usesLibraries()) {
        this->waitAfterReloadTimer->start();
        this->procevents = false;
        return;
      }
    }

    compileDone(didcompile | forcedone);
  } catch (const HardWarningException&) {
    exceptionCleanup();
  } catch (const std::exception& ex) {
    UnknownExceptionCleanup(ex.what());
  } catch (...) {
    UnknownExceptionCleanup();
  }
}

void MainWindow::waitAfterReload()
{
  setCurrentOutput();
  no_exceptions_for_warnings();
  auto mtime = this->rootFile->handleDependencies();
  auto stop = would_have_thrown();
  if (mtime > this->depsMTime) this->depsMTime = mtime;
  else if (!stop) {
    compile(true, true);  // In case file itself or top-level includes changed during dependency updates
    return;
  }
  this->waitAfterReloadTimer->start();
}

void MainWindow::on_toolButtonCompileResultClose_clicked()
{
  frameCompileResult->hide();
}

void MainWindow::updateCompileResult()
{
  if ((compileErrors == 0) && (compileWarnings == 0)) {
    frameCompileResult->hide();
    return;
  }

  if (!Settings::Settings::showWarningsIn3dView.value()) {
    return;
  }

  QString msg;
  if (compileErrors > 0) {
    if (activeEditor->filepath.isEmpty()) {
      msg = QString(_("Compile error."));
    } else {
      const QFileInfo fileInfo(activeEditor->filepath);
      msg = QString(_("Error while compiling '%1'.")).arg(fileInfo.fileName());
    }
    toolButtonCompileResultIcon->setIcon(
      QIcon(QString::fromUtf8(":/icons/information-icons-error.png")));
  } else {
    const char *fmt = ngettext("Compilation generated %1 warning.", "Compilation generated %1 warnings.",
                               compileWarnings);
    msg = QString(fmt).arg(compileWarnings);
    toolButtonCompileResultIcon->setIcon(
      QIcon(QString::fromUtf8(":/icons/information-icons-warning.png")));
  }
  const QFontMetrics fm(labelCompileResultMessage->font());
  const int sizeIcon = std::max(12, std::min(32, fm.height()));
  const int sizeClose = std::max(10, std::min(32, fm.height()) - 4);
  toolButtonCompileResultIcon->setIconSize(QSize(sizeIcon, sizeIcon));
  toolButtonCompileResultClose->setIconSize(QSize(sizeClose, sizeClose));

  msg += _(
    R"( For details see the <a href="#errorlog">error log</a> and <a href="#console">console window</a>.)");
  labelCompileResultMessage->setText(msg);
  frameCompileResult->show();
}

void MainWindow::compileDone(bool didchange)
{
  if (renderCancelRequested.load()) {
    compileEnded();
    return;
  }
  OpenSCAD::hardwarnings = GlobalPreferences::inst()->getValue("advanced/enableHardwarnings").toBool();
  try {
    const char *callslot;
    if (didchange) {
      instantiateRoot();
      updateCompileResult();
      callslot = renderCancelRequested.load() ? "compileEnded" : afterCompileSlot;
    } else {
      callslot = "compileEnded";
    }

    this->procevents = false;
    QMetaObject::invokeMethod(this, callslot);
  } catch (const HardWarningException&) {
    exceptionCleanup();
  }

  if (didchange) {
    const bool flagAutoCompleteIncludeVariables =
      GlobalPreferences::inst()->getValue("editor/autoCompleteIncludeVariables").toBool();
    const bool flagAutoCompleteIncludeModules =
      GlobalPreferences::inst()->getValue("editor/autoCompleteIncludeModules").toBool();
    const bool flagAutoCompleteIncludeFunctions =
      GlobalPreferences::inst()->getValue("editor/autoCompleteIncludeFunctions").toBool();

    const auto completionMode = Settings::SettingsAutoCompletion::autocompleteMode.value();

    auto *scintillaEditor = dynamic_cast<ScintillaEditor *>(this->activeEditor);

    if (scintillaEditor) {
      if (completionMode == "ParsedFileMode") {
        scintillaEditor->correctUserVarNamesForCompletionFromSourceFile(
          parsedFile.get(), flagAutoCompleteIncludeVariables, flagAutoCompleteIncludeModules,
          flagAutoCompleteIncludeFunctions);

      } else if (completionMode == "RegexInputTextMode") {
        scintillaEditor->correctUserVarNamesForCompletionFromInputText(flagAutoCompleteIncludeVariables,
                                                                       flagAutoCompleteIncludeModules,
                                                                       flagAutoCompleteIncludeFunctions);
      }
    }
  }
}

void MainWindow::resetCompileMessageCounts()
{
  this->compileErrors = 0;
  this->compileWarnings = 0;
}

// Preview and thrown-together are the two non-rendered view modes; which one a preview lands in
// is the user's choice, and OpenCSG has to be compiled in for preview to be one of the options.
void MainWindow::selectPreviewViewMode()
{
#ifdef ENABLE_OPENCSG
  if (viewActionThrownTogether->isChecked()) {
    viewModeThrownTogether();
  } else {
    viewModePreview();
  }
#else
  viewModeThrownTogether();
#endif
}

void MainWindow::cancelRenderForEditor(EditorInterface *editor)
{
  if (compilingEditor != editor) return;
  renderCancelRequested.store(true);
  clearPendingAfterRender();
}

void MainWindow::compileEnded()
{
  compilingEditor.clear();
  clearCurrentOutput();
  GuiLocker::unlock();
  if (!dragActive) dragKeepView = false;  // the recompile after a drag is done
  if (designActionAutoReload->isChecked()) autoReloadTimer->start();
#ifdef ENABLE_GUI_TESTS
  emit compilationDone(this->rootFile.get());
#endif
}

#ifdef ENABLE_GUI_TESTS
std::shared_ptr<AbstractNode> MainWindow::instantiateRootFromSource(SourceFile *file)
{
  EvaluationSession session{file->getFullpath()};
  ContextHandle<BuiltinContext> builtin_context{Context::create<BuiltinContext>(&session)};
  setRenderVariables(builtin_context);

  std::shared_ptr<const FileContext> file_context;
  std::shared_ptr<AbstractNode> node = this->rootFile->instantiate(*builtin_context, &file_context);

  return node;
}
#endif  // ifdef ENABLE_GUI_TESTS

void MainWindow::instantiateRoot()
{
  // Go on and instantiate root_node, then call the continuation slot

  // Invalidate renderers before we kill the CSG tree. Renderers own vertex
  // buffers and delete them from their destructors, so drop them with our own
  // GL context current.
  // While dragging, keep showing the old image until the new one is ready
  // (the view holds a shared_ptr, so the old renderer stays valid) -> no flicker.
  this->qglview->withCurrentContext([this]() {
    if (!dragKeepView) this->qglview->setRenderer(nullptr);
#ifdef ENABLE_OPENCSG
    this->previewRenderer = nullptr;
#endif
    this->thrownTogetherRenderer = nullptr;
  });

  // Remove previous CSG tree
  this->absoluteRootNode.reset();

  this->csgRoot.reset();
  this->normalizedRoot.reset();
  this->rootProduct.reset();

  this->rootNode.reset();
  this->tree.setRoot(nullptr);

  const std::filesystem::path doc(activeEditor->filepath.toStdString());
  this->tree.setDocumentPath(doc.parent_path().string());

  renderedEditor = activeEditor;

  if (this->rootFile) {
    // Evaluate CSG tree
    LOG("Compiling design (CSG Tree generation)...");
    this->processEvents();

    AbstractNode::resetIndexCounter();

    auto p = doc.empty() ? fs::path{} : doc.parent_path();
    EvaluationSession session{p.string()};
    ContextHandle<BuiltinContext> builtin_context{Context::create<BuiltinContext>(&session)};
    setRenderVariables(builtin_context);

    std::shared_ptr<const FileContext> file_context;
#ifdef ENABLE_PYTHON
    if (genlang_result_node != NULL && currentLanguage != LANG_SCAD)
      this->absoluteRootNode = genlang_result_node;
    else
#endif
      this->absoluteRootNode = this->rootFile->instantiate(*builtin_context, &file_context);
    if (file_context) {
      this->qglview->cam.updateView(file_context, false);
      viewportControlWidget->cameraChanged();
    }

    if (this->absoluteRootNode) {
      // Do we have an explicit root node (! modifier)?
      const Location *nextLocation = nullptr;
      if (!(this->rootNode = find_root_tag(this->absoluteRootNode, &nextLocation))) {
        this->rootNode = this->absoluteRootNode;
      }
      if (nextLocation) {
        //        LOG(message_group::NONE, *nextLocation, builtin_context->documentRoot(), "More than one
        //        Root Modifier (!)"); TODO activate
      }

      // FIXME: Consider giving away ownership of root_node to the Tree, or use reference counted
      // pointers
      this->tree.setRoot(this->rootNode);
    }
  }

  if (!this->rootNode) {
    if (parser_error_pos < 0) {
      LOG(message_group::Error, "Compilation failed! (no top level object found)");
    } else {
      LOG(message_group::Error, "Compilation failed!");
    }
    LOG(" ");
    this->processEvents();
  }
}

/*!
   Generates CSG tree for OpenCSG evaluation.
   Assumes that the design has been parsed and evaluated (this->root_node is set)
 */
void MainWindow::compileCSG()
{
  OpenSCAD::hardwarnings = GlobalPreferences::inst()->getValue("advanced/enableHardwarnings").toBool();
  try {
    assert(this->rootNode);
    LOG("Compiling design (CSG Products generation)...");
    this->processEvents();
    if (renderCancelRequested.load()) {
      compileEnded();
      return;
    }

    // Main CSG evaluation
    this->progresswidget = new ProgressWidget(this);
    connect(this->progresswidget, &ProgressWidget::requestShow, this, &MainWindow::showProgress);
  } catch (const HardWarningException&) {
    exceptionCleanup();
  }

  csgworker->start();
  // compileCSGThread();
  // compileCSGDone();
}

void MainWindow::compileCSGThread(void)
{
  GeometryEvaluator geomevaluator(this->tree);
#ifdef ENABLE_OPENCSG
  this->csgrenderer = new CSGTreeEvaluator(this->tree, &geomevaluator);
#endif

  if (!isClosing) progress_report_prep(this->rootNode, report_func, this);
  else return;
  try {
#ifdef ENABLE_OPENCSG
    this->processEvents();
    this->csgRoot = this->csgrenderer->buildCSGTree(*rootNode);
#endif
    renderStatistic.printCacheStatistic();
    this->processEvents();
  } catch (const ProgressCancelException&) {
    LOG("CSG generation cancelled.");
  } catch (const HardWarningException&) {
    LOG("CSG generation cancelled due to hardwarning being enabled.");
  }
}
void MainWindow::compileCSGDone()
{
  setCurrentOutput();
#ifdef ENABLE_PYTHON
  python_lock();
#endif
  try {
    progress_report_fin();
    updateStatusBar(nullptr);

    if (renderCancelRequested.load()) {
      delete this->csgrenderer;
      this->csgrenderer = nullptr;
      compileEnded();
      return;
    }

    LOG("Compiling design (CSG Products normalization)...");
    this->processEvents();

    const size_t normalizelimit =
      2ul * GlobalPreferences::inst()->getValue("advanced/openCSGLimit").toUInt();
    CSGTreeNormalizer normalizer(normalizelimit);

    if (this->csgRoot) {
      this->normalizedRoot = normalizer.normalize(this->csgRoot);
      if (this->normalizedRoot) {
        this->rootProduct = std::make_shared<CSGProducts>();
        this->rootProduct->import(this->normalizedRoot);
      } else {
        this->rootProduct.reset();
        LOG(message_group::Warning, "CSG normalization resulted in an empty tree");
        this->processEvents();
      }
    }

    const std::vector<std::shared_ptr<CSGNode>>& highlight_terms =
      this->csgrenderer->getHighlightNodes();
    if (highlight_terms.size() > 0) {
      LOG("Compiling highlights (%1$d CSG Trees)...", highlight_terms.size());
      this->processEvents();

      this->highlightsProducts = std::make_shared<CSGProducts>();
      for (const auto& highlight_term : highlight_terms) {
        auto nterm = normalizer.normalize(highlight_term);
        if (nterm) {
          this->highlightsProducts->import(nterm);
        }
      }
    } else {
      this->highlightsProducts.reset();
    }

    const auto& background_terms = this->csgrenderer->getBackgroundNodes();
    if (background_terms.size() > 0) {
      LOG("Compiling background (%1$d CSG Trees)...", background_terms.size());
      this->processEvents();

      this->backgroundProducts = std::make_shared<CSGProducts>();
      for (const auto& background_term : background_terms) {
        auto nterm = normalizer.normalize(background_term);
        if (nterm) {
          this->backgroundProducts->import(nterm);
        }
      }
    } else {
      this->backgroundProducts.reset();
    }

    if (this->rootProduct && (this->rootProduct->size() >
                              GlobalPreferences::inst()->getValue("advanced/openCSGLimit").toUInt())) {
      LOG(message_group::UI_Warning, "Normalized tree has %1$d elements!", this->rootProduct->size());
      LOG(message_group::UI_Warning, "OpenCSG rendering has been disabled.");
    }
#ifdef ENABLE_OPENCSG
    else {
      LOG("Normalized tree has %1$d elements!", (this->rootProduct ? this->rootProduct->size() : 0));
      this->previewRenderer = std::make_shared<OpenCSGRenderer>(
        this->rootProduct, this->highlightsProducts, this->backgroundProducts);
    }
#endif  // ifdef ENABLE_OPENCSG
    this->thrownTogetherRenderer = std::make_shared<ThrownTogetherRenderer>(
      this->rootProduct, this->highlightsProducts, this->backgroundProducts);
    LOG("Compile and preview finished.");
    renderStatistic.printRenderingTime();
    this->processEvents();
  } catch (const HardWarningException&) {
    exceptionCleanup();
  }
  delete this->csgrenderer;
  csgRenderFinished();
}

void MainWindow::on_fileActionOpen_triggered()
{
  auto guard = scopedSetCurrentOutput();
  auto fileInfoList = UIUtils::openFiles(this);
  for (auto& i : fileInfoList) {
    if (!i.exists()) {
      return;
    }
    tabManager->open(i.filePath());
  }
}

void MainWindow::on_fileActionNewWindow_triggered()
{
  new MainWindow(QStringList());
}

void MainWindow::on_fileActionOpenWindow_triggered()
{
  auto fileInfoList = UIUtils::openFiles(this);
  for (auto& i : fileInfoList) {
    if (!i.exists()) {
      return;
    }
    new MainWindow(QStringList(i.filePath()));
  }
}

void MainWindow::on_fileActionWelcome_triggered()
{
  LaunchingScreen launcher(this);
  if (launcher.exec() != QDialog::Accepted) {
    return;
  }

  if (launcher.isForceShowEditor()) {
    QSettingsCached settings;
    settings.setValue("view/hideEditor", false);
  }

  const QStringList files = launcher.selectedFiles();
  for (const auto& file : files) {
    if (!file.isEmpty()) {
      tabManager->open(file);
    }
  }
}

void MainWindow::quitApplication()
{
  if (Settings::Settings::sessionManagementEnabled.value()) {
    const QString sessionPath = TabManager::getSessionFilePath();
    QString error;
    while (!TabManager::saveGlobalSession(sessionPath, &error, false)) {
      QMessageBox box(this);
      box.setIcon(QMessageBox::Warning);
      box.setWindowTitle(_("Session Save"));
      box.setText(_("Could not save the session."));
      box.setInformativeText(QString(_("%1\n\n%2")).arg(sessionPath, error));
      auto *retryButton = box.addButton(QString(_("Try Again")), QMessageBox::AcceptRole);
      auto *ignoreButton =
        box.addButton(QString(_("Quit Without Saving")), QMessageBox::DestructiveRole);
      box.addButton(QString(_("Keep Open")), QMessageBox::RejectRole);
      box.setDefaultButton(retryButton);
      box.exec();
      if (box.clickedButton() == retryButton) {
        continue;
      }
      if (box.clickedButton() == ignoreButton) {
        TabManager::setSkipSessionSave(true);
        break;
      }
      return;
    }
    TabManager::markSessionSavedForShutdown();
  } else {
    for (auto *win : scadApp->windowManager.getWindows()) {
      if (!win->tabManager->shouldClose()) {
        return;
      }
    }
  }
  for (auto *win : scadApp->windowManager.getWindows()) {
    win->isSessionQuitting = true;
  }
  scadApp->quit();
}

void MainWindow::markSessionQuitting()
{
  isSessionQuitting = true;
}

void MainWindow::actionOpenRecent()
{
  auto guard = scopedSetCurrentOutput();
  auto action = qobject_cast<QAction *>(sender());
  tabManager->open(action->data().toString());
}

void MainWindow::on_fileActionClearRecent_triggered()
{
  QSettingsCached settings;  // already set up properly via main.cpp
  const QStringList files;
  settings.setValue("recentFileList", files);

  updateRecentFileActions();
}

// Updates the content of the recent files menu entries
// by iterating over the recently opened files.
void MainWindow::updateRecentFileActions()
{
  auto files = UIUtils::recentFiles();

  for (int i = 0; i < files.size(); ++i) {
    QAction *recent;
    if (i < this->fileActionRecentFiles.size()) {
      recent = this->fileActionRecentFiles[i];
    } else {
      recent = new QAction(this);
      connect(recent, &QAction::triggered, this, &MainWindow::actionOpenRecent);
      this->fileActionRecentFiles.push_back(recent);
    }
    this->menuOpenRecent->addAction(recent);
    recent->setText(QFileInfo(files[i]).fileName().replace("&", "&&"));
    recent->setData(files[i]);
    recent->setVisible(true);
  }
  this->menuOpenRecent->addSeparator();
  this->menuOpenRecent->addAction(this->fileActionClearRecent);
}

void MainWindow::show_examples()
{
  bool found_example = false;

  for (const auto& cat : UIUtils::exampleCategories()) {
    auto examples = UIUtils::exampleFiles(cat.name);
    auto menu = this->menuExamples->addMenu(gettext(cat.name.toStdString().c_str()));
    if (!cat.tooltip.trimmed().isEmpty()) {
      menu->setToolTip(gettext(cat.tooltip.toStdString().c_str()));
      menu->setToolTipsVisible(true);
    }

    for (const auto& ex : examples) {
      auto openAct = new QAction(ex.fileName().replace("&", "&&"), this);
      connect(openAct, &QAction::triggered, this, &MainWindow::actionOpenExample);
      menu->addAction(openAct);
      openAct->setData(ex.canonicalFilePath());
      found_example = true;
    }
  }

  if (!found_example) {
    delete this->menuExamples;
    this->menuExamples = nullptr;
  }
}

void MainWindow::actionOpenExample()
{
  auto guard = scopedSetCurrentOutput();
  const auto action = qobject_cast<QAction *>(sender());
  if (action) {
    const auto& path = action->data().toString();
    tabManager->open(path);
  }
}

void MainWindow::writeBackup(QFile *file)
{
  // see MainWindow::saveBackup()
  file->resize(0);
  QTextStream writer(file);
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
  writer.setCodec("UTF-8");
#endif
  writer << activeEditor->toPlainText();
  this->activeEditor->parameterWidget->saveBackupFile(file->fileName());

  LOG("Saved backup file: %1$s", file->fileName().toUtf8().constData());
}

void MainWindow::saveBackup()
{
  // There is a good argument that the management of the temporary file name belongs
  // in EditorInterface, since that's where it lives and where the path of the file
  // lives.  However, all management of EditorInterface::filepath appears to be in
  // MainWindow and TabManager, *not* in EditorInterface, so I'm leaving the temporary
  // file management here.
  if (!activeEditor->tempFile) {
    auto path = PlatformUtils::backupPath();
    if ((!fs::exists(path)) && (!PlatformUtils::createBackupPath())) {
      LOG(message_group::UI_Warning, "Cannot create backup path: %1$s", path);
      return;
    }

    auto backupPath = QString::fromLocal8Bit(path.c_str());
    if (!backupPath.endsWith("/")) backupPath.append("/");

    QString basename = "unsaved";
    if (!activeEditor->filepath.isEmpty()) {
      auto fileInfo = QFileInfo(activeEditor->filepath);
      basename = fileInfo.baseName();
    }

#ifdef ENABLE_PYTHON
    const QString suffix = currentLanguage == LANG_PYTHON ? "py" : "scad";
#else
    const QString suffix = "scad";
#endif
    activeEditor->tempFile =
      new QTemporaryFile(backupPath.append(basename + "-backup-XXXXXXXX." + suffix));
  }

  if ((!activeEditor->tempFile->isOpen()) && (!activeEditor->tempFile->open())) {
    LOG(message_group::UI_Warning, "Failed to create backup file");
    return;
  }
  return writeBackup(activeEditor->tempFile);
}

void MainWindow::on_fileActionSave_triggered()
{
  tabManager->save(activeEditor);
}

void MainWindow::on_fileActionSaveAs_triggered()
{
  tabManager->saveAs(activeEditor);
}

#ifdef ENABLE_PYTHON
void MainWindow::updatePythonTrustActions()
{
  const bool isPythonWithPath =
    activeEditor && activeEditor->language == LANG_PYTHON && !activeEditor->filepath.isEmpty();
  const bool isUntrustedPython = isPythonWithPath && !activeEditor->trusted && !python_trusted &&
                                 !Settings::SettingsPython::globalTrustPython.value();
  designActionPreview->setEnabled(!isUntrustedPython);
  designActionRender->setEnabled(!isUntrustedPython);
  // Checkable action: enabled for any saved Python design, checked when trusted.
  fileActionPythonTrustCurrentDesign->setEnabled(isPythonWithPath);
  fileActionPythonTrustCurrentDesign->setChecked(isPythonWithPath && activeEditor->trusted);
  // Only disable the parameter widget here; re-enabling is left to parseDocument() so
  // we don't override its intentional disable (e.g. no parameters, parse failure).
  if (isUntrustedPython && activeEditor) activeEditor->parameterWidget->setEnabled(false);
}
#endif

void MainWindow::on_fileActionPythonRevoke_triggered()
{
  const auto ret =
    QMessageBox::question(this, _("Revoke All Trusted Designs"),
                          _("This will revoke trust for all Python designs.\n\nAre you sure?"),
                          QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
  if (ret != QMessageBox::Yes) return;

  QSettingsCached settings;
#ifdef ENABLE_PYTHON
  python_trusted = false;
  for (auto *edt : tabManager->editorList) {
    edt->revokeTrust();
  }
#endif
  settings.remove("python_hash");
}

void MainWindow::on_fileActionPythonTrustCurrentDesign_triggered()
{
#ifdef ENABLE_PYTHON
  if (!activeEditor || activeEditor->language != LANG_PYTHON || activeEditor->filepath.isEmpty()) return;
  if (activeEditor->trusted) {
    // Revoke trust for this design only — remove its hash entry and clear trusted flag.
    const QByteArray pathUtf8 = activeEditor->filepath.toUtf8();
    QSettingsCached settings;
    settings.remove(
      QStringLiteral("python_hash/%1").arg(QString::fromUtf8(pathUtf8.toPercentEncoding())));
    activeEditor->revokeTrust();
  } else {
    activeEditor->trustCurrent();
  }
#endif
}

void MainWindow::on_fileActionPythonCreateVenv_triggered()
{
#ifdef ENABLE_PYTHON
  const QString selectedDir = QFileDialog::getExistingDirectory(this, "Create Virtual Environment");
  if (selectedDir.isEmpty()) {
    return;
  }

  const QDir venvDir{selectedDir};
  if (!venvDir.exists()) {
    // Should not happen, but just in case double check...
    QMessageBox::critical(this, _("Create Virtual Environment"),
                          "Directory does not exist. Can't create virtual environment.",
                          QMessageBox::Ok);
    return;
  }

  if (!venvDir.isEmpty()) {
    QMessageBox::critical(this, _("Create Virtual Environment"),
                          "Directory is not empty. Can't create virtual environment.", QMessageBox::Ok);
    return;
  }

  const auto& path = venvDir.absolutePath().toStdString();
  LOG("Creating Python virtual environment in '%1$s'...", path);
  QProgressDialog progress(_("Creating Python virtual environment. Please wait..."), QString(), 0, 0,
                           this);
  progress.setWindowTitle(_("Create Virtual Environment"));
  progress.setCancelButton(nullptr);
  progress.setWindowModality(Qt::ApplicationModal);
  progress.setMinimumDuration(0);
  progress.show();
  QApplication::processEvents();

  // Run venv creation in a separate pythonscad-python process. Doing it in
  // the GUI process re-initializes (and finalizes) the embedded interpreter;
  // once Python is already running (e.g. .pythonscadrc or a previous render)
  // PyImport_AppendInittab() aborts the whole application (#1215).
  QProcess proc;
  QStringList procArgs;
  for (const auto& arg : pythonCreateVenvArgs(path)) {
    procArgs << QString::fromStdString(arg);
  }
  auto procEnv = QProcessEnvironment::systemEnvironment();
  procEnv.remove("PYTHONHOME");
  procEnv.remove("PYTHONPATH");
  procEnv.insert("PYTHONSCAD_HIDE_CONSOLE_SUBPROCESSES", "1");
  proc.setProcessEnvironment(procEnv);
  proc.setProcessChannelMode(QProcess::MergedChannels);
#ifdef _WIN32
  proc.setCreateProcessArgumentsModifier(
    [](QProcess::CreateProcessArguments *a) { a->flags |= CREATE_NO_WINDOW; });
#endif
  QEventLoop loop;
  connect(&proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), &loop, &QEventLoop::quit);
  connect(&proc, &QProcess::errorOccurred, &loop, [&loop](QProcess::ProcessError err) {
    if (err == QProcess::FailedToStart) loop.quit();
  });
  proc.start(QString::fromStdString(pythonShimExecutablePath()), procArgs);
  if (proc.state() != QProcess::NotRunning) {
    loop.exec();
  }

  int result = 1;
  if (proc.error() == QProcess::FailedToStart) {
    LOG(message_group::Error, "Could not start '%1$s': %2$s", pythonShimExecutablePath(),
        proc.errorString().toStdString());
  } else if (proc.exitStatus() == QProcess::NormalExit) {
    result = proc.exitCode();
  }
  const auto output = QString::fromLocal8Bit(proc.readAll()).trimmed();
  if (!output.isEmpty()) {
    if (result == 0) {
      LOG("%1$s", output.toStdString());
    } else {
      LOG(message_group::Error, "%1$s", output.toStdString());
    }
  }
  if (result == 0) {
    result = pythonFinishVenv(path);
  }
  progress.close();

  if (result == 0) {
    Settings::SettingsPython::pythonVirtualEnv.setValue(path);
    Settings::Settings::visit(SettingsWriter());
    LOG("Python virtual environment creation successfull.");
    QMessageBox::information(this, _("Create Virtual Environment"),
                             "Virtual environment created, please restart PythonSCAD to activate.",
                             QMessageBox::Ok);
  } else {
    LOG("Python virtual environment creation failed.");
    QMessageBox::critical(this, _("Create Virtual Environment"),
                          "Virtual environment creation failed. See the console for details.",
                          QMessageBox::Ok);
  }
#endif  // ifdef ENABLE_PYTHON
}

void MainWindow::on_fileActionPythonSelectVenv_triggered()
{
#ifdef ENABLE_PYTHON
  const QString venvDir = QFileDialog::getExistingDirectory(this, "Select Virtual Environment");
  if (venvDir.isEmpty()) {
    return;
  }
  const QFileInfo fileInfo{QDir{venvDir}, "pyvenv.cfg"};
  if (fileInfo.exists()) {
    Settings::SettingsPython::pythonVirtualEnv.setValue(venvDir.toStdString());
    Settings::Settings::visit(SettingsWriter());
    QMessageBox::information(this, _("Select Virtual Environment"),
                             "Virtual environment selected, please restart PythonSCAD to activate.",
                             QMessageBox::Ok);
  }
#endif  // ifdef ENABLE_PYTHON
}

void MainWindow::on_fileActionSaveACopy_triggered()
{
  tabManager->saveACopy(activeEditor);
}

void MainWindow::on_fileShowLibraryFolder_triggered()
{
  auto guard = scopedSetCurrentOutput();
  auto path = PlatformUtils::userLibraryPath();
  if (!fs::exists(path)) {
    LOG(message_group::UI_Warning, "Library path %1$s doesn't exist. Creating", path);
    if (!PlatformUtils::createUserLibraryPath()) {
      LOG(message_group::UI_Error, "Cannot create library path: %1$s", path);
    }
  }
  auto url = QString::fromStdString(path);
  LOG("Opening file browser for %1$s", url.toStdString());
  QDesktopServices::openUrl(QUrl::fromLocalFile(url));
}

void MainWindow::on_fileShowBackupFiles_triggered()
{
  QString filename = UIUtils::getBackupFileName(this);
  if (filename.size() == 0) return;  // dont proceed when cancelled
  tabManager->actionNew();
  QString errorString;
  QString result = UIUtils::readFileContents(filename, errorString);
  if (result == nullptr) return;
  activeEditor->setText("assert(0);\n" + result);
}

void MainWindow::on_fileActionReload_triggered()
{
  auto guard = scopedSetCurrentOutput();
  if (checkEditorModified()) {
    fileChangedOnDisk();                  // force cached autoReloadId to update
    (void)tabManager->refreshDocument();  // ignore errors opening the file
  }
  // Always re-read companion JSON on File → Reload (like refreshDocument for the design),
  // even if an earlier auto-reload prompt was declined and the fingerprint already matches.
  if (maybeReloadCompanionJson(/*force=*/true)) {
    actionRenderPreview();
  }
}

void MainWindow::on_editActionCopyVPT_triggered()
{
  const auto vpt = qglview->cam.getVpt();
  const QString txt =
    QString("[ %1, %2, %3 ]").arg(vpt.x(), 0, 'f', 2).arg(vpt.y(), 0, 'f', 2).arg(vpt.z(), 0, 'f', 2);
  QApplication::clipboard()->setText(txt);
}

void MainWindow::on_editActionCopyVPR_triggered()
{
  const auto vpr = qglview->cam.getVpr();
  const QString txt =
    QString("[ %1, %2, %3 ]").arg(vpr.x(), 0, 'f', 2).arg(vpr.y(), 0, 'f', 2).arg(vpr.z(), 0, 'f', 2);
  QApplication::clipboard()->setText(txt);
}

void MainWindow::on_editActionCopyVPD_triggered()
{
  const QString txt = QString::number(qglview->cam.zoomValue(), 'f', 2);
  QApplication::clipboard()->setText(txt);
}

void MainWindow::on_editActionCopyVPF_triggered()
{
  const QString txt = QString::number(qglview->cam.fovValue(), 'f', 2);
  QApplication::clipboard()->setText(txt);
}

QList<double> MainWindow::getTranslation() const
{
  QList<double> ret;
  ret.append(qglview->cam.object_trans.x());
  ret.append(qglview->cam.object_trans.y());
  ret.append(qglview->cam.object_trans.z());
  return ret;
}

QList<double> MainWindow::getRotation() const
{
  QList<double> ret;
  ret.append(qglview->cam.object_rot.x());
  ret.append(qglview->cam.object_rot.y());
  ret.append(qglview->cam.object_rot.z());
  return ret;
}

void MainWindow::hideFind()
{
  setFindState(TabManager::FIND_HIDDEN);
}

void MainWindow::refreshFindIndicators()
{
  const int count = activeEditor ? activeEditor->updateFindIndicators(
                                     findInputField->text(), findState != TabManager::FIND_HIDDEN)
                                 : 0;
  findInputField->setFindCount(count);
}

// Apply shared panel state without changing the query, selection, or keyboard focus.
void MainWindow::setFindState(int state)
{
  if (state < TabManager::FIND_HIDDEN || state > TabManager::FIND_REPLACE_VISIBLE) {
    state = TabManager::FIND_HIDDEN;
  }
  if (findState != state) TabManager::bumpSessionDirtyGeneration();
  findState = state;
  const bool visible = state != TabManager::FIND_HIDDEN;
  const bool replace = state == TabManager::FIND_REPLACE_VISIBLE;
  const QSignalBlocker blocker(findTypeComboBox);
  findTypeComboBox->setCurrentIndex(replace ? 1 : 0);
  replaceInputField->setVisible(replace);
  replaceButton->setVisible(replace);
  replaceAllButton->setVisible(replace);
  find_panel->setVisible(visible);
  editActionFindNext->setEnabled(visible);
  editActionFindPrevious->setEnabled(visible);
  refreshFindIndicators();
}

void MainWindow::showFind(bool doFindAndReplace)
{
  if (!activeEditor) return;
  if (!activeEditor->selectedText().isEmpty()) {
    findInputField->setText(activeEditor->selectedText());
  }
  setFindState(doFindAndReplace ? TabManager::FIND_REPLACE_VISIBLE : TabManager::FIND_VISIBLE);
  findInputField->setFocus();
  findInputField->selectAll();
}

void MainWindow::on_editActionFind_triggered()
{
  showFind(false);
}

void MainWindow::findString(const QString& textToFind)
{
  if (!activeEditor) return;

  this->findInputField->setFindCount(activeEditor->updateFindIndicators(textToFind));
  this->processEvents();
  activeEditor->find(textToFind);
}

void MainWindow::on_editActionFindAndReplace_triggered()
{
  showFind(true);
}

void MainWindow::actionSelectFind(int type)
{
  // If type is one, then we shows the find and replace UI component
  setFindState(type == 1 ? TabManager::FIND_REPLACE_VISIBLE : TabManager::FIND_VISIBLE);
}

void MainWindow::replace()
{
  activeEditor->replaceSelectedText(this->replaceInputField->text());
  activeEditor->find(this->findInputField->text());
}

void MainWindow::replaceAll()
{
  activeEditor->replaceAll(this->findInputField->text(), this->replaceInputField->text());
}

void MainWindow::on_editActionConvertTabsToSpaces_triggered()
{
  const auto text = activeEditor->toPlainText();

  QString converted;

  int cnt = 4;
  for (auto c : text) {
    if (c == '\t') {
      for (; cnt > 0; cnt--) {
        converted.append(' ');
      }
    } else {
      converted.append(c);
    }
    if (cnt <= 0 || c == '\n') {
      cnt = 5;
    }
    cnt--;
  }
  activeEditor->setText(converted);
}

void MainWindow::on_editActionFindNext_triggered()
{
  activeEditor->find(this->findInputField->text(), true);
}

void MainWindow::on_editActionFindPrevious_triggered()
{
  activeEditor->find(this->findInputField->text(), true, true);
}

void MainWindow::on_editActionUseSelectionForFind_triggered()
{
  findInputField->setText(activeEditor->selectedText());
}

void MainWindow::updateFindBuffer(const QString& s)
{
  QApplication::clipboard()->setText(s, QClipboard::FindBuffer);
}

void MainWindow::findBufferChanged()
{
  auto t = QApplication::clipboard()->text(QClipboard::FindBuffer);
  // The convention seems to be to not update the search field if the findbuffer is empty
  if (!t.isEmpty()) {
    findInputField->setText(t);
  }
}

bool MainWindow::event(QEvent *event)
{
  if (event->type() == QEvent::WindowActivate) {
    scadApp->windowManager.setLastActive(this);
  }
  if (event->type() == InputEvent::eventType) {
    auto *inputEvent = dynamic_cast<InputEvent *>(event);
    if (inputEvent) {
      inputEvent->deliver(this);
    }
    event->accept();
    return true;
  }
  return QMainWindow::event(event);
}

bool MainWindow::eventFilter(QObject *obj, QEvent *event)
{
  // Don't process events during destruction - member objects may be partially destroyed
  if (isBeingDestroyed) {
    return QMainWindow::eventFilter(obj, event);
  }

  if (obj == languageLabel && event->type() == QEvent::MouseButtonPress) {
    showLanguageMenu();
    return true;
  }

  if (rubberBandManager.isVisible()) {
    if (event->type() == QEvent::KeyRelease) {
      auto keyEvent = static_cast<QKeyEvent *>(event);
      if (keyEvent->key() == Qt::Key_Control) {
        rubberBandManager.hide();
      }
    }
  }

  if (obj == find_panel) {
    if (event->type() == QEvent::KeyPress) {
      auto keyEvent = static_cast<QKeyEvent *>(event);
      if (keyEvent->key() == Qt::Key_Escape) {
        this->hideFind();
        return true;
      }
    }
    return false;
  }

  if (event->type() == QEvent::KeyPress) {
    auto keyEvent = static_cast<QKeyEvent *>(event);
    if (keyEvent->key() == Qt::Key_Escape) {
      if (this->qglview->measure_state != Measurement::MEASURE_IDLE) {
        this->designActionMeasureDist->setChecked(false);
        this->designActionMeasureAngle->setChecked(false);
        this->designActionFindHandle->setChecked(false);
        this->qglview->handle_mode = false;
        this->activeMeasurement = nullptr;
        meas.stopMeasure();
      }
      if (this->qglview->handle_mode) {
        this->qglview->handle_mode = false;
        qglview->update();
      }
    }
  }
  return QMainWindow::eventFilter(obj, event);
}

void MainWindow::setRenderVariables(ContextHandle<BuiltinContext>& context)
{
  const RenderVariables r = {
    .preview = this->isPreview,
    .time = this->animateWidget->getAnimTval(),
    .camera = qglview->cam,
  };
  r.applyToContext(context);
}

/*!
   Returns true if the current document is a file on disk and that file has new content.
   Returns false if a file on disk has disappeared or if we haven't yet saved.
 */
std::string MainWindow::autoReloadIdentityForPath(const QString& filepath)
{
  if (filepath.isEmpty()) return {};
  const QFileInfo fi(filepath);
  if (!fi.exists() || !fi.isFile()) return {};
  // Millisecond mtime so same-second, same-length edits (e.g. "10" -> "20") still
  // change the fingerprint for both design files and companion customizer JSON.
  const qint64 mtime = fi.lastModified().toMSecsSinceEpoch();
  const qint64 size = fi.size();
  const QString identity = QString::number(static_cast<qulonglong>(mtime), 16) + "." +
                           QString::number(static_cast<qulonglong>(size), 16);
  return identity.toStdString();
}

bool MainWindow::autoReloadIdentityMatches(const std::string& saved, const std::string& current)
{
  if (saved.empty() || current.empty()) {
    return false;
  }
  if (saved == current) {
    return true;
  }

  const auto parse = [](const std::string& id) -> std::optional<std::pair<uint64_t, uint64_t>> {
    const auto dot = id.find('.');
    if (dot == std::string::npos || dot == 0 || dot + 1 >= id.size()) {
      return std::nullopt;
    }
    try {
      const uint64_t mtime = std::stoull(id.substr(0, dot), nullptr, 16);
      const uint64_t size = std::stoull(id.substr(dot + 1), nullptr, 16);
      return std::make_pair(mtime, size);
    } catch (const std::exception&) {
      return std::nullopt;
    }
  };

  const auto savedParts = parse(saved);
  const auto currentParts = parse(current);
  if (!savedParts || !currentParts) {
    return false;
  }
  if (savedParts->second != currentParts->second) {
    return false;
  }
  if (savedParts->first == currentParts->first) {
    return true;
  }
  // Legacy sessions stored whole-second mtimes; current fingerprints use milliseconds.
  return savedParts->first == currentParts->first / 1000 ||
         currentParts->first == savedParts->first / 1000;
}

bool MainWindow::fileChangedOnDisk()
{
  if (!activeEditor) return false;
  if (activeEditor->filepath.isEmpty()) return false;
  if (!activeEditor->diskBacked) return false;
  const std::string newid = autoReloadIdentityForPath(activeEditor->filepath);
  // If file isn't there, just return and use current editor text
  if (newid.empty()) return false;
  if (newid != activeEditor->autoReloadId) {
    activeEditor->autoReloadId = newid;
    return true;
  }
  return false;
}

/*!
   Returns true if anything was compiled.
 */

std::shared_ptr<SourceFile> MainWindow::parseDocument(EditorInterface *editor,
                                                      bool pythonDryRunFullScript)
{
  resetSuppressedMessages();

  auto document = editor->toPlainText();
  const QByteArray documentUtf8 = document.toUtf8();
  std::string fulltext(documentUtf8.constData(), static_cast<size_t>(documentUtf8.size()));
  fulltext += "\n\x03\n";
  fulltext += commandline_commands;
  const QByteArray pathUtf8 = editor->filepath.toUtf8();
  const QByteArray pathNative = editor->filepath.toLocal8Bit();
  const std::string trustPathId(pathUtf8.constData(), static_cast<size_t>(pathUtf8.size()));
  const char *fnameNative = editor->filepath.isEmpty() ? "" : pathNative.constData();

  // Use this editor's text, not lastCompiledDoc (only updated in parseTopLevelDocument()).
  auto fulltext_py = std::string(documentUtf8.constData(), static_cast<size_t>(documentUtf8.size()));
  SourceFile *sourceFile = nullptr;
#ifdef ENABLE_PYTHON
  if (editor->language == LANG_PYTHON && !editor->trust_python_file()) {
    LOG(message_group::Warning, Location::NONE, "", "Python design is not trusted");
    editor->resetHighlighting();
    editor->parameterWidget->setEnabled(false);
    updatePythonTrustActions();
    return {};
  } else if (editor->language == LANG_PYTHON) {
    const auto& venv = venvBinDirFromSettings();
    const auto& binDir = venv.empty() ? PlatformUtils::applicationPath() : venv;

    const RenderVariables r = {
      .preview = this->isPreview,
      .time = this->animateWidget->getAnimTval(),
      .camera = qglview->cam,
    };

    initPython(venv, fnameNative, &r);
    editor->resetHighlighting();
    editor->parameterWidget->setEnabled(false);
    // Only reuse rootFile if it belongs to this editor's design; otherwise it may be a
    // previously-compiled SCAD file and injecting Python parameters into it corrupts state.
    const bool rootFileMatchesEditor =
      this->rootFile != nullptr &&
      this->rootFile->getFilename() == editor->filepath.toLocal8Bit().constData();
    if (rootFileMatchesEditor) {
      const size_t evalEnd = findLastAddParameterEvaluationEnd(fulltext_py);
      if (evalEnd != std::string::npos) {
        std::string par_text = fulltext_py.substr(0, evalEnd);
        //
        // add parameters as annotation in AST
        auto error = evaluatePython(par_text, true);  // run dummy
        if (!customizer_parameters.empty()) {
          this->rootFile->scope->assignments = customizer_parameters;
          CommentParser::collectParameters(fulltext_py, this->rootFile.get(), '#');  // add annotations
          editor->parameterWidget->setParameters(this->rootFile.get(),
                                                 "\n");                    // set widgets values
          editor->parameterWidget->applyParameters(this->rootFile.get());  // use widget values
          editor->setIndicator(this->rootFile->indicatorData);
        }
        editor->parameterWidget->setEnabled(true);
      }
    } else {
      // No prior rootFile (e.g. session restore): parse to get parameters for customizer
      const size_t evalEnd = findLastAddParameterEvaluationEnd(fulltext_py);
      if (evalEnd != std::string::npos) {
        std::string par_text = fulltext_py.substr(0, evalEnd);
        auto error = evaluatePython(par_text, true);  // run dummy
        if (!customizer_parameters.empty()) {
          SourceFile *paramRoot = nullptr;
          const bool paramParseOk = parse(paramRoot, "", fnameNative, fnameNative, false);
          if (paramParseOk && paramRoot != nullptr) {
            paramRoot->scope->assignments = customizer_parameters;
            CommentParser::collectParameters(fulltext_py, paramRoot, '#');
            const QByteArray documentUtf8 = document.toUtf8();
            editor->parameterWidget->setParameters(
              paramRoot,
              std::string(documentUtf8.constData(), static_cast<size_t>(documentUtf8.size())));
            editor->parameterWidget->applyParameters(paramRoot);
            sourceFile = paramRoot;
          } else {
            delete paramRoot;
          }
        }
        editor->parameterWidget->setEnabled(true);
      }
    }

    SourceFile *parameterSource =
      sourceFile ? sourceFile : (rootFileMatchesEditor ? this->rootFile.get() : nullptr);
    if (parameterSource != nullptr) {
      // Runtime-discovered Customizer parameters do not take the legacy prefix-scan path. Apply
      // the widget's latest values to the previous parameter AST before using it as this run's
      // effective-value snapshot.
      editor->parameterWidget->applyParameters(parameterSource);
    }
    customizer_parameters_finished =
      parameterSource ? parameterSource->scope->assignments : AssignmentList();
    customizer_parameters.clear();
    if (venv.empty()) {
      LOG("Running %1$s without venv.", python_version());
    } else {
      const auto& v = Settings::SettingsPython::pythonVirtualEnv.value();
      LOG("Running %1$s in venv '%2$s'.", python_version(), v);
    }
    auto error = evaluatePython(fulltext_py, pythonDryRunFullScript);
    if (!error.empty()) LOG(message_group::Error, Location::NONE, "", error.c_str());
    finishPython();

    if (renderVarsSet != nullptr) {
      qglview->cam = renderVarsSet->camera;
      viewportControlWidget->cameraChanged();
      renderVarsSet = nullptr;
    }
    if (sourceFile == nullptr) {
      // Match non-Python path below: parse() can leave sourceFile non-null on failure.
      sourceFile = parse(sourceFile, "", fnameNative, fnameNative, false) ? sourceFile : nullptr;
    }
    if (error.empty() && sourceFile != nullptr) {
      // A full Python evaluation is the source of truth for runtime-declared parameters such as
      // pythonscad.Customizer. Reconcile even an empty list so removing declarations clears stale
      // widgets. Legacy add_parameter() declarations still take the prefix-scan path above, then
      // converge here after the full evaluation.
      sourceFile->scope->assignments = customizer_parameters;
      CommentParser::collectParameters(fulltext_py, sourceFile, '#');
      editor->parameterWidget->setParameters(sourceFile, fulltext_py);
      editor->parameterWidget->applyParameters(sourceFile);
      editor->parameterWidget->setEnabled(true);
      editor->setIndicator(sourceFile->indicatorData);
      customizer_parameters_finished = sourceFile->scope->assignments;
    } else if (!error.empty() && parameterSource != nullptr) {
      // Keep the last complete Customizer usable rather than publishing declarations collected
      // before the exception.
      editor->parameterWidget->setEnabled(true);
    }
    customizer_parameters.clear();

  } else  // python not enabled
#endif    // ifdef ENABLE_PYTHON
  {

    sourceFile = parse(sourceFile, fulltext, fnameNative, fnameNative, false) ? sourceFile : nullptr;

    editor->resetHighlighting();
    if (sourceFile) {
      // add parameters as annotation in AST
      CommentParser::collectParameters(fulltext, sourceFile, '/');
      editor->parameterWidget->setParameters(sourceFile, fulltext);
      editor->parameterWidget->applyParameters(sourceFile);
      editor->parameterWidget->setEnabled(true);
      editor->setIndicator(sourceFile->indicatorData);
    } else {
      editor->parameterWidget->setEnabled(false);
    }
  }
  return std::shared_ptr<SourceFile>(sourceFile);
}

void MainWindow::parseTopLevelDocument(bool pythonDryRunFullScript)
{
  resetSuppressedMessages();

  const bool skipRootUpdate =
    pythonDryRunFullScript && activeEditor && activeEditor->language == LANG_PYTHON;

#ifdef ENABLE_PYTHON
  // Skip dry-run entirely for untrusted Python files: the trust bar is the gate,
  // and parseDocument would only log a WARNING and return null anyway.
  if (pythonDryRunFullScript && activeEditor && activeEditor->language == LANG_PYTHON) {
    const bool effectivelyTrusted = activeEditor->trusted || python_trusted ||
                                    Settings::SettingsPython::globalTrustPython.value() ||
                                    activeEditor->filepath.isEmpty();
    if (!effectivelyTrusted) return;
  }
#endif

  if (!skipRootUpdate) {
    this->lastCompiledDoc = activeEditor->toPlainText();
  }

  activeEditor->resetHighlighting();
  auto newRoot = parseDocument(activeEditor, pythonDryRunFullScript);
  if (!skipRootUpdate) {
    this->rootFile = newRoot;
    this->parsedFile = newRoot;
  }
  // After a parse error, keep the last successful parse of the same file, so that a change to one of
  // its include files (e.g. fixing the error) still triggers an automatic reload.
  const bool keepLastParse = !this->rootFile && this->parsedFile &&
                             this->parsedFile->getFullpath() == activeEditor->filepath.toStdString();
  if (!keepLastParse) this->parsedFile = this->rootFile;
}

void MainWindow::checkAutoReload()
{
  if (!activeEditor->filepath.isEmpty()) {
#ifdef ENABLE_PYTHON
    // For untrusted Python files: still reload the buffer from disk and re-evaluate trust
    // (so external edits are visible and a matching hash auto-trusts), but skip the compile.
    if (activeEditor->language == LANG_PYTHON && !activeEditor->trusted && !python_trusted &&
        !Settings::SettingsPython::globalTrustPython.value()) {
      if (fileChangedOnDisk() && checkEditorModified()) {
        tabManager->refreshDocument();
      }
      maybeReloadCompanionJson();
      return;
    }
#endif
    actionReloadRenderPreview();
  }
}

void MainWindow::on_designActionAutoReload_toggled(bool on)
{
  QSettingsCached settings;
  settings.setValue("design/autoReload", designActionAutoReload->isChecked());
  if (on) {
    autoReloadTimer->start(autoReloadPollingPeriodMS);
  } else {
    autoReloadTimer->stop();
  }
}

bool MainWindow::checkEditorModified()
{
  if (activeEditor->isContentModified()) {
    auto ret = QMessageBox::warning(this, _("Application"),
                                    _("The file has changed on disk, but this tab has unsaved edits.\n"
                                      "Reloading will discard your changes.\n\n"
                                      "Do you really want to reload the file?"),
                                    QMessageBox::Yes | QMessageBox::No);
    if (ret != QMessageBox::Yes) {
      return false;
    }
  }
  return true;
}

bool MainWindow::checkParameterSetsModified(bool userInitiatedReload)
{
  if (!activeEditor || !activeEditor->parameterWidget->isModified()) {
    return true;
  }
  const QString message =
    userInitiatedReload
      ? _("You have unsaved customizer preset edits.\n"
          "Reloading will discard your preset changes.\n\n"
          "Do you really want to reload the presets?")
      : _("The customizer presets file has changed on disk, but this tab has unsaved preset edits.\n"
          "Reloading will discard your preset changes.\n\n"
          "Do you really want to reload the presets?");
  auto ret = QMessageBox::warning(this, _("Application"), message, QMessageBox::Yes | QMessageBox::No);
  return ret == QMessageBox::Yes;
}

bool MainWindow::maybeReloadCompanionJson(bool force)
{
  // Nested event loops from the dirty-Customizer dialog must not re-enter (auto-reload
  // timer → second conflict dialog), especially on the force path which has not advanced
  // the fingerprint yet.
  static bool reentering = false;
  if (reentering) {
    return false;
  }

  if (!activeEditor || activeEditor->filepath.isEmpty() || !activeEditor->diskBacked) {
    return false;
  }
  auto *parameterWidget = activeEditor->parameterWidget;
  // Auto-reload advances the fingerprint before prompting (same as fileChangedOnDisk for
  // designs). Declining means "ignore this disk version until it changes again"; File →
  // Reload uses force=true to bypass the fingerprint and offer disk presets again.
  if (!force && !parameterWidget->jsonFileChangedOnDisk(activeEditor->filepath)) {
    return false;
  }

  const bool timerWasActive = autoReloadTimer && autoReloadTimer->isActive();
  if (autoReloadTimer) {
    autoReloadTimer->stop();
  }
  reentering = true;
  bool reloaded = false;
  if (checkParameterSetsModified(force)) {
    reloaded = parameterWidget->reloadSetsFromDisk(activeEditor->filepath);
  } else if (force) {
    // Declined File → Reload: adopt the current disk fingerprint so auto-reload does not
    // immediately re-prompt for the same revision.
    parameterWidget->primeJsonAutoReloadId(activeEditor->filepath);
  }
  reentering = false;
  if (timerWasActive && designActionAutoReload->isChecked() && autoReloadTimer) {
    autoReloadTimer->start();
  }
  return reloaded;
}

void MainWindow::on_designActionReloadAndPreview_triggered()
{
  actionReloadRenderPreview();
}

void MainWindow::actionReloadRenderPreview()
{
  if (GuiLocker::isLocked()) return;
  GuiLocker::lock();
  compilingEditor = activeEditor;
  renderCancelRequested.store(false);
  autoReloadTimer->stop();
  setCurrentOutput();

  this->afterCompileSlot = "csgReloadRender";
  this->procevents = true;
  this->isPreview = true;
  compile(true);
}

void MainWindow::csgReloadRender()
{
  if (this->rootNode) {
    compileCSG();
  } else {
    compileEnded();
  }
}

void MainWindow::prepareCompile(const char *afterCompileSlot, bool procevents, bool preview)
{
  compilingEditor = activeEditor;
  renderCancelRequested.store(false);
  if (!dragActive) dragLastWasRender = !preview;
  setCurrentOutput();
  autoReloadTimer->stop();
  LOG(" ");
  LOG("Parsing design (AST generation)...");
  this->processEvents();
  this->afterCompileSlot = afterCompileSlot;
  this->procevents = procevents;
  this->isPreview = preview;
}

void MainWindow::on_designActionPreview_triggered()
{
  actionRenderPreview();
}

void MainWindow::actionRenderPreview()
{
  static bool preview_requested;
  preview_requested = true;

  if (GuiLocker::isLocked()) return;

  GuiLocker::lock();
  preview_requested = false;

  resetMeasurementsState(false, "Render (not preview) to enable measurements");

  prepareCompile("csgRender", !animateDock->isVisible(), true);
  compile(false, false);

  if (preview_requested) {
    // if the action was called when the gui was locked, we must request it one more time
    // however, it's not possible to call it directly NOR make the loop
    // it must be called from the mainloop
    QTimer::singleShot(0, this, &MainWindow::actionRenderPreview);
    return;
  }
}

void MainWindow::csgRender()
{
  if (this->rootNode) {
    compileCSG();
  } else {
    compileEnded();
  }
}

void MainWindow::csgRenderFinished()
{
  if (renderCancelRequested.load()) {
    compileEnded();
    return;
  }
  // Go to non-CGAL view mode
  if (viewActionThrownTogether->isChecked()) {
    viewModeThrownTogether();
  } else {
#ifdef ENABLE_OPENCSG
    viewModePreview();
#else
    viewModeThrownTogether();
#endif
  }

  if (animateWidget->dumpPictures()) {
    const int steps = animateWidget->nextFrame();
    const QImage img = this->qglview->grabFrame();
    const QString filename = exportPath("png", QString("frame%1").arg(steps, 5, 10, QChar('0')));
    QImageWriter writer(filename, "PNG");
    if (!writer.write(img)) {
      LOG(message_group::Error, "%1$s: %2$s", filename.toStdString(),
          writer.errorString().toStdString());
      animateWidget->pauseAnimation();
    }
  }

  compileEnded();
}

void MainWindow::sendToExternalTool(ExternalToolInterface& externalToolService)
{
  const QFileInfo activeFile(activeEditor->filepath);
  QString activeFileName = activeFile.fileName();
  if (activeFileName.isEmpty()) {
#ifdef ENABLE_PYTHON
    activeFileName = (activeEditor->language == LANG_PYTHON) ? QStringLiteral("Untitled.py")
                                                             : QStringLiteral("Untitled.scad");
#else
    activeFileName = QStringLiteral("Untitled.scad");
#endif
  }
  // TODO: Replace suffix to match exported file format?

  activeFileName = activeFileName +
                   QString::fromStdString("." + fileformat::toSuffix(externalToolService.fileFormat()));

  const bool export_status =
    externalToolService.exportTemporaryFile(rootGeom, activeFileName, &qglview->cam);
  if (!export_status) {
    return;
  }

  this->progresswidget = new ProgressWidget(this);
  connect(this->progresswidget, &ProgressWidget::requestShow, this, &MainWindow::showProgress);

  const bool process_status = externalToolService.process(
    activeFileName.toStdString(), [this](double permille) { return network_progress_func(permille); });
  updateStatusBar(nullptr);
  if (!process_status) {
    return;
  }

  const auto url = externalToolService.getURL();
  if (!url.empty()) {
    QDesktopServices::openUrl(QUrl{QString::fromStdString(url)});
  }
}

void MainWindow::on_designAction3DPrint_triggered()
{
  if (GuiLocker::isLocked()) return;

  pendingAfterRender_ = PendingAfterRender::Print3D;
  {
    const GuiLocker lock;
    const unsigned int dim = 3;
    if (!canExport(dim)) return;
  }
  clearPendingAfterRender();

  PrintInitDialog printInitDialog;
  const auto status = printInitDialog.exec();

  if (status == QDialog::Accepted) {
    auto guard = scopedSetCurrentOutput();
    const print_service_t serviceType = printInitDialog.getServiceType();
    const QString serviceName = printInitDialog.getServiceName();
    const FileFormat fileFormat = printInitDialog.getFileFormat();

    LOG("Selected File format: %1$s", fileformat::info(fileFormat).description);

    GlobalPreferences::inst()->updateGUI();
    const auto externalToolService = createExternalToolService(serviceType, serviceName, fileFormat);
    if (!externalToolService) {
      LOG("Error: Unable to create service: %1$d %2$s %3$d", static_cast<int>(serviceType),
          serviceName.toStdString(), static_cast<int>(fileFormat));
      return;
    }
    sendToExternalTool(*externalToolService);
  }
}

void MainWindow::on_designActionRender_triggered()
{
  if (GuiLocker::isLocked()) return;
  GuiLocker::lock();

  prepareCompile("cgalRender", true, false);
  compile(false);
}

void MainWindow::cgalRender()
{
  if (!this->rootFile || !this->rootNode) {
    clearPendingAfterRender();
    compileEnded();
    return;
  }

  if (!dragKeepView) this->qglview->setRenderer(nullptr);
  this->qglview->withCurrentContext([this]() {
    if (!dragKeepView) this->qglview->setRenderer(nullptr);
    this->geomRenderer = nullptr;
  });
  rootGeom.reset();
  geometrySourceEditor_ = nullptr;
  rootGeomEditor = renderedEditor;

  LOG("Rendering Polygon Mesh using %1$s...",
      renderBackend3DToString(RenderSettings::inst()->backend3D).c_str());

  this->progresswidget = new ProgressWidget(this);
  connect(this->progresswidget, &ProgressWidget::requestShow, this, &MainWindow::showProgress);

  if (!isClosing) progress_report_prep(this->rootNode, report_func, this);
  else return;

  this->geometryWorker->start(this->tree);
}

void MainWindow::actionRenderDone(const std::shared_ptr<const Geometry>& root_geom)
{
#ifdef ENABLE_PYTHON
  python_lock();
#endif
  progress_report_fin();

  // instantiateRoot() recorded the editor that started this render. Prefer that
  // over activeEditor — the user can switch tabs while geometry is computing.
  EditorInterface *const owner = renderedEditor;
  if (!owner || renderCancelRequested.load()) {
    LOG(message_group::UI_Warning,
        "Render finished after the source tab was closed; discarding geometry.");
    this->rootGeom.reset();
    this->geomRenderer = nullptr;
    this->qglview->setRenderer(nullptr);
    geometrySourceEditor_ = nullptr;
    clearPendingAfterRender();
    updateStatusBar(nullptr);
    compileEnded();
    return;
  }

  if (root_geom) {
    std::vector<std::string> options;
    if (Settings::Settings::summaryCamera.value()) {
      options.emplace_back(RenderStatistic::CAMERA);
    }
    if (Settings::Settings::summaryArea.value()) {
      options.emplace_back(RenderStatistic::AREA);
    }
    if (Settings::Settings::summaryBoundingBox.value()) {
      options.emplace_back(RenderStatistic::BOUNDING_BOX);
    }
    renderStatistic.printAll(root_geom, qglview->cam, options);
    LOG("Rendering finished.");

    this->rootGeom = root_geom;
#if defined(USE_POLYSET_FOR_CGAL)
    this->geomRenderer = std::make_shared<PolySetRenderer>(this->rootGeom);
#else
    // Choose PolySetRenderer for PolySet and Polygon2d, and for Manifold since we
    // know that all geometries are convertible to PolySet.
    if (RenderSettings::inst()->backend3D == RenderBackend3D::ManifoldBackend ||
        std::dynamic_pointer_cast<const PolySet>(this->rootGeom) ||
        std::dynamic_pointer_cast<const Polygon2d>(this->rootGeom)) {
      this->geomRenderer = std::make_shared<PolySetRenderer>(this->rootGeom);
    } else {
      this->geomRenderer = std::make_shared<CGALRenderer>(this->rootGeom);
    }
#endif

    // Go to CGAL view mode
    viewModeRender();
    resetMeasurementsState(true, "Click to start measuring");
  } else {
    resetMeasurementsState(false, "No top level geometry; render something to enable measurements");
    LOG(message_group::UI_Warning, "No top level geometry to render");
  }

  updateStatusBar(nullptr);

  const bool renderSoundEnabled =
    GlobalPreferences::inst()->getValue("advanced/enableSoundNotification").toBool();
  const uint soundThreshold =
    GlobalPreferences::inst()->getValue("advanced/timeThresholdOnRenderCompleteSound").toUInt();
  if (renderSoundEnabled && soundThreshold <= renderStatistic.ms().count() / 1000) {
    renderCompleteSoundEffect->play();
  }

  if (root_geom) {
    owner->contentsRendered = true;
    geometrySourceEditor_ = owner;
  } else {
    // Rendering failed or produced no top-level geometry. Do not resume into
    // the same cold-start prompt indefinitely.
    owner->contentsRendered = false;
    clearPendingAfterRender();
  }
  this->qglview->shown_obj = nullptr;
  compileEnded();
  if (root_geom && pendingAfterRender_ != PendingAfterRender::None) {
    // Continue Export / Print after GuiLocker is released by compileEnded().
    QTimer::singleShot(0, this, &MainWindow::runPendingAfterRender);
  }
}

void MainWindow::handleMeasurementClicked(QAction *clickedAction)
{
  // If we're unchecking, just stop.
  if (activeMeasurement == clickedAction) {
    resetMeasurementsState(true, "Click to start measuring");
    return;
  }

  resetMeasurementsState(true, "Click to start measuring");
  clickedAction->setToolTip("Click to cancel measurement");
  clickedAction->setChecked(true);
  activeMeasurement = clickedAction;

  if (clickedAction == designActionMeasureDist) {
    meas.startMeasureDistance();
  }
  if (clickedAction == designActionMeasureAngle) {
    meas.startMeasureAngle();
  }
  if (clickedAction == designActionFindHandle) {
    meas.startFindHandle();
  }
}

void MainWindow::findHandleClicked(void)
{
  this->qglview->handle_mode = this->designActionFindHandle->isChecked();
  qglview->update();
}

void MainWindow::leftClick(QPoint mouse)
{
  std::vector<QString> strs = meas.statemachine(mouse);
  QMenu resultmenu(this);
  // Ensures we clean the display regardless of how menu gets closed.
  connect(&resultmenu, &QMenu::aboutToHide, this, &MainWindow::measureFinished);

  // Can eventually be replaced with C++20 std::views::reverse
  for (const auto& str : strs) {
    this->qglview->measure_state = Measurement::MEASURE_DIRTY;
    if (str.startsWith("I:")) {
      this->activeEditor->insert(QString(str.toStdString().c_str() + 2));
      this->qglview->selected_obj.clear();
      this->qglview->shown_obj = nullptr;
      this->qglview->update();
      this->qglview->measure_state = Measurement::MEASURE_IDLE;
      this->qglview->handle_mode = false;
      return;
    }
    // Ensures we clean the display regardless of how menu gets closed.
    auto action = resultmenu.addAction(str);
    connect(action, &QAction::triggered, this, [str]() { QApplication::clipboard()->setText(str); });
  }
  if (strs.size() > 0) {
    resultmenu.addAction("Click any above to copy its text to the clipboard");
    resultmenu.exec(qglview->mapToGlobal(mouse));
    resetMeasurementsState(true, "Click to start measuring");
  }
}

/**
 * Call the mouseselection to determine the id of the clicked-on object.
 * Use the generated ID and try to find it within the list of products
 * And finally move the cursor to the beginning of the selected object in the editor
 */
void MainWindow::rightClick(QPoint position)
{
  // selecting without a renderer?!
  if (!this->qglview->renderer) {
    return;
  }
  // Nothing to select
  if (!this->rootProduct) {
    return;
  }

  if (this->csgworker->isStarted()) {  // results are not stable when python is running
    return;
  }
  // Select the object at mouse coordinates
  const int index = this->qglview->pickObject(position);
  std::deque<std::shared_ptr<const AbstractNode>> path;
  const std::shared_ptr<const AbstractNode> result = this->rootNode->getNodeByID(index, path);

  if (result) {
    // Create context menu with the backtrace
    QMenu tracemenu(this);
    std::stringstream ss;
    for (auto& step : path) {
      // Skip certain node types
      if (step->name() == "root") {
        continue;
      }
      const bool hasSourceRef = step->modinst && !step->modinst->location().isNone();
      if (!hasSourceRef) {
        // Show an entry so the backtrace stays complete; no jump/highlight (no "id", no hover)
        std::string name;
        if (step->modinst) {
          const std::string vname = step->verbose_name();
          const int first_position = (vname.find("module") == std::string::npos) ? 0 : 7;
          name = vname.empty() ? step->modinst->name() : vname.substr(first_position);
        } else {
          const std::string vname = step->verbose_name();
          const int first_position = (vname.find("module") == std::string::npos) ? 0 : 7;
          name = vname.empty() ? "?" : vname.substr(first_position);
        }
        ss.str("");
        ss << name << " (no source reference)";
        tracemenu.addAction(QString::fromStdString(ss.str()));
        continue;
      }
      auto location = step->modinst->location();
      ss.str("");

      // Remove the "module" prefix if any as it induce confusion between the module declaration and
      // instanciation
      const int first_position = (step->verbose_name().find("module") == std::string::npos) ? 0 : 7;
      std::string name = step->verbose_name().substr(first_position);

      // It happens that the verbose_name is empty (eg: in for loops), when this happens instead of
      // letting empty entry in the menu we prefer using the name in the modinstanciation.
      if (step->verbose_name().empty()) name = step->modinst->name();

      // Check if the path is contained in a library (using parsersettings.h)
      const fs::path libpath = get_library_for_path(location.filePath());
      if (!libpath.empty()) {
        // Display the library (without making the window too wide!)
        ss << name << " (library " << location.fileName().substr(libpath.string().length() + 1) << ":"
           << location.firstLine() << ")";
      } else if (renderedEditor->filepath.toStdString() == location.fileName()) {
        // removes the "module" prefix if any as it makes it not clear if it is module declaration or
        // call.
        ss << name << " (" << location.filePath().filename().string() << ":" << location.firstLine()
           << ")";
      } else {
        auto relative_filename =
          fs_uncomplete(location.filePath(),
                        fs::path(renderedEditor->filepath.toStdString()).parent_path())
            .generic_string();

        // Set the displayed name relative to the active editor window
        ss << name << " (" << relative_filename << ":" << location.firstLine() << ")";
      }
      // Prepare the action to be sent
      auto action = tracemenu.addAction(QString::fromStdString(ss.str()));
      if (editorDock->isVisible()) {
        action->setProperty("file", QString::fromStdString(location.fileName()));
        action->setProperty("line", location.firstLine());
        action->setProperty("column", location.firstColumn());

        connect(action, SIGNAL(triggered()), this, SLOT(measureFinished()));
      }
    }

    // Before starting we need to lock the GUI to avoid interferance with reload/update
    // triggered by other part of the application (eg: changing the renderedEditor)
    GuiLocker::lock();

    // Execute this lambda function when the selection menu is closing.
    connect(&tracemenu, &QMenu::aboutToHide, [this]() {
      // remove the visual hints in the editor
      renderedEditor->clearAllSelectionIndicators();
      // unlock the GUI so the other part of the interface can now be updated.
      // (eg: changing the renderedEditor)
      GuiLocker::unlock();
    });
    tracemenu.exec(this->qglview->mapToGlobal(position));
  } else {
    clearAllSelectionIndicators();
  }
}

void MainWindow::measureFinished()
{
  this->qglview->handle_mode = false;
  auto didSomething = meas.stopMeasure();
  if (didSomething) resetMeasurementsState(true, "Click to start measuring");
}

void MainWindow::clearAllSelectionIndicators()
{
  this->activeEditor->clearAllSelectionIndicators();
}

void MainWindow::setSelectionIndicatorStatus(EditorInterface *editor, int nodeIndex,
                                             EditorSelectionIndicatorStatus status)
{
  std::deque<std::shared_ptr<const AbstractNode>> stack;
  this->rootNode->getNodeByID(nodeIndex, stack);

  int level = 1;

  // first we flags all the nodes in the stack of the provided index
  // ends at size - 1 because we are not doing anything for the root node.
  // starts at 1 because we will process this one after later
  for (size_t i = 1; i < stack.size() - 1; i++) {
    const auto& node = stack[i];
    if (!node->modinst || node->modinst->location().isNone()) {
      level++;
      continue;
    }
    auto& location = node->modinst->location();
    if (location.filePath().compare(editor->filepath.toStdString()) != 0) {
      level++;
      continue;
    }

    if (node->verbose_name().rfind("module", 0) == 0 || node->modinst->name() == "children") {
      editor->setSelectionIndicatorStatus(status, level, location.firstLine() - 1,
                                          location.firstColumn() - 1, location.lastLine() - 1,
                                          location.lastColumn() - 1);
      level++;
    }
  }

  auto& node = stack[0];
  if (!node->modinst || node->modinst->location().isNone()) {
    return;
  }
  auto location = node->modinst->location();
  auto line = location.firstLine();
  auto column = location.firstColumn();
  auto lastLine = location.lastLine();
  auto lastColumn = location.lastColumn();

  // Update the location returned by location to cover the whole section.
  node->getCodeLocation(0, 0, &line, &column, &lastLine, &lastColumn, 0);

  editor->setSelectionIndicatorStatus(status, 0, line - 1, column - 1, lastLine - 1, lastColumn - 1);
}

void MainWindow::setSelection(int index)
{
  assert(renderedEditor != nullptr);
  if (currentlySelectedObject == index) return;

  std::deque<std::shared_ptr<const AbstractNode>> path;
  const std::shared_ptr<const AbstractNode> selected_node = rootNode->getNodeByID(index, path);

  if (!selected_node) return;
  if (!selected_node->modinst || selected_node->modinst->location().isNone()) {
    return;
  }

  currentlySelectedObject = index;

  auto location = selected_node->modinst->location();
  auto file = location.fileName();
  auto line = location.firstLine();
  auto column = location.firstColumn();

  // Unsaved files do have the pwd as current path, therefore we will not open a new
  // tab on click
  if (!fs::is_directory(fs::path(file))) {
    tabManager->open(QString::fromStdString(file));
  }

  // removes all previsly configure selection indicators.
  renderedEditor->clearAllSelectionIndicators();
  renderedEditor->show();

  std::vector<std::shared_ptr<const AbstractNode>> nodesSameModule{};
  rootNode->findNodesWithSameMod(selected_node, nodesSameModule);

  // highlight in the text editor all the text fragment of the hierarchy of object with same mode.
  for (const auto& element : nodesSameModule) {
    if (element->index() != currentlySelectedObject) {
      setSelectionIndicatorStatus(renderedEditor, element->index(),
                                  EditorSelectionIndicatorStatus::IMPACTED);
    }
  }

  // highlight in the text editor only the fragment correponding to the selected stack.
  // this step must be done after all the impacted element have been marked.
  setSelectionIndicatorStatus(renderedEditor, currentlySelectedObject,
                              EditorSelectionIndicatorStatus::SELECTED);

  renderedEditor->setCursorPosition(line - 1, column - 1);
}

/**
 * Expects the sender to have properties "id" defined
 */
void MainWindow::onHoveredObjectInSelectionMenu()
{
  assert(renderedEditor != nullptr);
  auto *action = qobject_cast<QAction *>(sender());
  if (!action || !action->property("id").isValid()) {
    return;
  }

  setSelection(action->property("id").toInt());
}

void MainWindow::setLastFocus(QWidget *widget)
{
  this->lastFocus = widget;
}

/**
 * Switch version label and progress widget. When switching to the progress
 * widget, the new instance is passed by the caller.
 * In case of resetting back to the version label, nullptr will be passed and
 * multiple calls can happen. So this method must guard against adding the
 * version label multiple times.
 *
 * @param progressWidget a pointer to the progress widget to show or nullptr in
 * case the display should switch back to the version label.
 */
void MainWindow::updateStatusBar(ProgressWidget *progressWidget)
{
  auto sb = this->statusBar();

  // Temporarily remove the language label so we can re-add it last,
  // ensuring it stays as the rightmost permanent widget.
  if (languageLabel != nullptr) {
    sb->removeWidget(languageLabel);
  }

  if (progressWidget == nullptr) {
    if (this->progresswidget != nullptr) {
      sb->removeWidget(this->progresswidget);
      delete this->progresswidget;
      this->progresswidget = nullptr;
    }
    if (versionLabel == nullptr) {
      versionLabel =
        new QLabel("PythonSCAD " + QString::fromStdString(std::string(openscad_displayversionnumber)));
      sb->addPermanentWidget(this->versionLabel);
    }
    updateBackend3DLabel();  // shows if appropriate
  } else {
    versionLabel->hide();
    backend3DLabel.hide();
    sb->addPermanentWidget(progressWidget);
  }

  // Re-add language label so it's always rightmost.
  if (languageLabel != nullptr) {
    sb->addPermanentWidget(languageLabel);
    languageLabel->show();
  }
}

void MainWindow::updateLanguageLabel()
{
  auto sb = this->statusBar();

  if (languageLabel == nullptr) {
    languageLabel = new QLabel();
    languageLabel->setCursor(Qt::PointingHandCursor);
    languageLabel->installEventFilter(this);
    languageLabel->setToolTip(_("Click to change language"));
    languageLabel->setStyleSheet(
      "QLabel {"
      "  border: 1px solid palette(mid);"
      "  border-radius: 3px;"
      "  padding: 1px 6px;"
      "}"
      "QLabel:hover {"
      "  background-color: palette(midlight);"
      "  border-color: palette(dark);"
      "}");
    sb->addPermanentWidget(this->languageLabel);
  }

  QString languageText;
  switch (currentLanguage) {
  case LANG_SCAD:   languageText = "OpenSCAD"; break;
  case LANG_PYTHON: languageText = "Python"; break;
  case LANG_JS:     languageText = "JavaScript"; break;
  case LANG_LUA:    languageText = "Lua"; break;
  default:          languageText = "Unknown"; break;
  }

  languageLabel->setText(languageText + " \u25BE");
}

void MainWindow::showLanguageMenu()
{
  if (!activeEditor) return;

  QMenu menu(this);

  QAction *scadAction = menu.addAction(QIcon(":/icons/filetype-openscad.svg"), "OpenSCAD");
  scadAction->setCheckable(true);
  scadAction->setChecked(activeEditor->language == LANG_SCAD);

#ifdef ENABLE_PYTHON
  QAction *pythonAction = menu.addAction(QIcon(":/icons/filetype-python.svg"), "Python");
  pythonAction->setCheckable(true);
  pythonAction->setChecked(activeEditor->language == LANG_PYTHON);
#endif

  menu.addSeparator();

  QAction *autoDetectAction =
    menu.addAction(QIcon(":/icons/filetype-autodetect.svg"), _("Auto-detect from file extension"));
  autoDetectAction->setCheckable(true);
  autoDetectAction->setChecked(!activeEditor->languageManuallySet);

  QAction *selected = menu.exec(QCursor::pos());

  if (selected == scadAction) {
    activeEditor->setLanguageManually(LANG_SCAD);
    onLanguageActiveChanged(LANG_SCAD);
    tabManager->updateTabIcon(activeEditor);
  }
#ifdef ENABLE_PYTHON
  else if (selected == pythonAction) {
    activeEditor->setLanguageManually(LANG_PYTHON);
    onLanguageActiveChanged(LANG_PYTHON);
    tabManager->updateTabIcon(activeEditor);
  }
#endif
  else if (selected == autoDetectAction) {
    activeEditor->resetLanguageDetection();
    onLanguageActiveChanged(activeEditor->language);
    tabManager->updateTabIcon(activeEditor);
  }
}

void MainWindow::exceptionCleanup()
{
  compilingEditor.clear();
  LOG("Execution aborted");
  LOG(" ");
  GuiLocker::unlock();
  if (designActionAutoReload->isChecked()) autoReloadTimer->start();
}

void MainWindow::UnknownExceptionCleanup(std::string msg)
{
  compilingEditor.clear();
  auto guard = scopedSetCurrentOutput();  // we need to show this error
  if (msg.size() == 0) {
    LOG(message_group::Error, "Compilation aborted by unknown exception");
  } else {
    LOG(message_group::Error, "Compilation aborted by exception: %1$s", msg);
  }
  LOG(" ");
  GuiLocker::unlock();
  if (designActionAutoReload->isChecked()) autoReloadTimer->start();
}

void MainWindow::showTextInWindow(const QString& type, const QString& content)
{
  auto e = new QTextEdit(this);
  e->setAttribute(Qt::WA_DeleteOnClose);
  e->setWindowFlags(Qt::Window);
  e->setTabStopDistance(tabStopWidth);
  e->setWindowTitle(type + " Dump");
  if (content.isEmpty()) e->setPlainText("No " + type + " to dump. Please try compiling first...");
  else e->setPlainText(content);

  e->setReadOnly(true);
  e->resize(600, 400);
  e->show();
}

void MainWindow::on_designActionDisplayAST_triggered()
{
  auto guard = scopedSetCurrentOutput();
  QString text = (rootFile) ? QString::fromStdString(rootFile->dump("")) : "";
  showTextInWindow("AST", text);
}

void MainWindow::on_designActionDisplayPython_triggered()
{
  setCurrentOutput();
  auto e = new QTextEdit(this);
  e->setAttribute(Qt::WA_DeleteOnClose);
  e->setWindowFlags(Qt::Window);
  e->setTabStopDistance(tabStopWidth);
  e->setWindowTitle("Python Dump");
  e->setReadOnly(true);
  if (rootFile) {
    e->setPlainText(QString::fromStdString(rootFile->dump_python("")));
  } else {
    e->setPlainText("No Python to dump. Please try compiling first...");
  }
  e->resize(600, 400);
  e->show();
  clearCurrentOutput();
}

void MainWindow::on_designActionDisplayCSGTree_triggered()
{
  auto guard = scopedSetCurrentOutput();
  QString text = (rootNode) ? QString::fromStdString(tree.getString(*rootNode, "  ")) : "";
  showTextInWindow("CSG", text);
}

void MainWindow::on_designActionDisplayCSGProducts_triggered()
{
  auto guard = scopedSetCurrentOutput();
  // a small lambda to avoid code duplication
  auto constexpr dump = [](auto node) { return QString::fromStdString(node ? node->dump() : "N/A"); };
  auto text =
    QString(
      "\nCSG before normalization:\n%1\n\n\nCSG after normalization:\n%2\n\n\nCSG rendering "
      "chain:\n%3\n\n\nHighlights CSG rendering chain:\n%4\n\n\nBackground CSG rendering chain:\n%5\n")
      .arg(dump(csgRoot), dump(normalizedRoot), dump(rootProduct), dump(highlightsProducts),
           dump(backgroundProducts));
  showTextInWindow("CSG Products Dump", text);
}

void html_encode(std::string& data)
{
  std::string buffer;
  buffer.reserve(data.size());
  for (size_t pos = 0; pos != data.size(); ++pos) {
    switch (data[pos]) {
    case '\"': buffer.append("%22"); break;
    case '<':  buffer.append("%3C"); break;
    case '+':  buffer.append("%2b"); break;
    case '>':  buffer.append("%3e"); break;
    case ' ':  buffer.append("%20"); break;
    case '&':  buffer.append("%26"); break;
    case '\'': buffer.append("%27"); break;
    case '%':  buffer.append("%%"); break;
    default:   buffer.append(&data[pos], 1); break;
    }
  }
  data.swap(buffer);
}

ShareDesignDialog *shareDesignDialog;
void MainWindow::actionShareDesignPublish()
{
  QMessageBox::StandardButton disclaimer;
  disclaimer = QMessageBox::question(this, "Disclaimer",
                                     "By Clicking Yes, you accept that:\n\
\n\
1) Your design will be public on pythonscad.org\n\
2) it's on good purpose and not offending to anybody\n\
3) you keep the copyright by your name \n\
4) you accept that anybody can use it\n\
5) no commerical use/adverisement\n\
6) inapropriate content will be deleted without prior  notice\n\
\n\
\nProceed?",
                                     QMessageBox::Yes | QMessageBox::No);
  if (disclaimer != QMessageBox::Yes) {
    shareDesignDialog->close();
    return;
  }
  int success = 0;
  CURL *curl;
  CURLcode res;
  auto design = shareDesignDialog->getDesignName();
  auto author = shareDesignDialog->getAuthorName();
  std::string code = std::string(this->lastCompiledDoc.toUtf8().constData());
  html_encode(design);
  html_encode(author);
  html_encode(code);
  std::string poststring = "author=" + author + "&design=" + design + "&code=" + code;

  curl = curl_easy_init();
  if (curl) {
    curl_easy_setopt(curl, CURLOPT_URL, "https://pythonscad.org/share_design.php");
    //    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, poststring.size());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, poststring.c_str());
    curl_easy_setopt(curl, CURLOPT_FORBID_REUSE, 1L);
    //    curl_easy_setopt(curl, CURLOPT_VERBOSE, 1L);

    res = curl_easy_perform(curl);
    /* Check for errors */
    if (res != CURLE_OK) {
      fprintf(stderr, "curl_easy_perform() failed: %s\n", curl_easy_strerror(res));
    } else success = 1;

    /* always cleanup */
    curl_easy_cleanup(curl);
  }
  shareDesignDialog->close();
  if (success) QMessageBox::information(this, "Share Design", "Design successfully submitted");
  //  else QMessageBox::information(this,"Share Design","Error during submission");
}

void MainWindow::on_designShareDesign_triggered()
{
  shareDesignDialog = new ShareDesignDialog();
  connect(shareDesignDialog->publishButton, SIGNAL(clicked()), this, SLOT(actionShareDesignPublish()));

  if (shareDesignDialog->exec() == QDialog::Rejected) {
    return;
  };
}

LoadShareDesignDialog *loadShareDesignDialog;
std::string actionLoadSharedDesignData;

size_t actionLoadSharedDesignDataFunc(void *ptr, size_t size, size_t nmemb, struct string *s)
{
  actionLoadSharedDesignData += std::string((char *)ptr, size * nmemb);
  return size * nmemb;
}

std::vector<std::vector<std::string>> loadShareDesignDatabase;

void MainWindow::actionLoadShareDesignSelect()
{
  CURL *curl;
  CURLcode res;
  int success = 0;
  int selected = loadShareDesignDialog->list_design->currentRow();
  if (selected < 0 || selected >= loadShareDesignDatabase.size()) return;
  std::string url = "https://pythonscad.org/shared_designs/" + loadShareDesignDatabase[selected][2];
  curl = curl_easy_init();
  if (curl) {
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_FORBID_REUSE, 1L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, actionLoadSharedDesignDataFunc);

    actionLoadSharedDesignData = "";
    res = curl_easy_perform(curl);
    /* Check for errors */
    if (res != CURLE_OK) {
      fprintf(stderr, "curl_easy_perform() failed: %s\n", curl_easy_strerror(res));
    } else success = 1;

    /* always cleanup */
    curl_easy_cleanup(curl);
  }
  this->activeEditor->setPlainText(QString(actionLoadSharedDesignData.c_str()));

  loadShareDesignDialog->close();
}

void MainWindow::on_designLoadShareDesign_triggered()
{
  CURL *curl;
  CURLcode res;
  int success = 0;
  curl = curl_easy_init();
  if (curl) {
    curl_easy_setopt(curl, CURLOPT_URL, "https://pythonscad.org/list_design.php");
    curl_easy_setopt(curl, CURLOPT_FORBID_REUSE, 1L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, actionLoadSharedDesignDataFunc);

    actionLoadSharedDesignData = "";
    res = curl_easy_perform(curl);
    /* Check for errors */
    if (res != CURLE_OK) {
      fprintf(stderr, "curl_easy_perform() failed: %s\n", curl_easy_strerror(res));
    } else success = 1;

    /* always cleanup */
    curl_easy_cleanup(curl);
  }

  loadShareDesignDialog = new LoadShareDesignDialog();
  // now json_decode
  std::string word;
  std::vector<std::string> words;
  loadShareDesignDatabase.clear();
  int in_string = 0;
  int level = 0;
  for (int i = 0; i < actionLoadSharedDesignData.size(); i++) {
    switch (actionLoadSharedDesignData[i]) {
    case '[': level++; break;
    case ']':
      if (level == 2) {
        loadShareDesignDatabase.push_back(words);
        if (words.size() > 0) loadShareDesignDialog->list_design->addItem(QString(words[0].c_str()));

        words.clear();
      }
      level--;
      break;
    case '\'':
      if (in_string) {
        words.push_back(word);
        word = "";
      }
      in_string = 1 - in_string;
      break;
    default:
      if (in_string) word += actionLoadSharedDesignData[i];
      break;
    }
  }
  connect(loadShareDesignDialog->selectButton, SIGNAL(clicked()), this,
          SLOT(actionLoadShareDesignSelect()));
  if (loadShareDesignDialog->exec() == QDialog::Rejected) {
    return;
  };
}

void MainWindow::on_designCheckValidity_triggered()
{
  if (GuiLocker::isLocked()) return;
  const GuiLocker lock;
  auto guard = scopedSetCurrentOutput();

  if (!rootGeom) {
    LOG("Nothing to validate! Try building first (press F6).");
    return;
  }

  if (rootGeom->getDimension() != 3) {
    LOG("Current top level object is not a 3D object.");
    return;
  }

  bool valid = true;
#ifdef ENABLE_CGAL
  if (auto N = std::dynamic_pointer_cast<const CGALNefGeometry>(rootGeom)) {
    valid = N->p3 ? const_cast<CGAL_Nef_polyhedron3&>(*N->p3).is_valid() : false;
  } else
#endif
#ifdef ENABLE_MANIFOLD
    if (auto mani = std::dynamic_pointer_cast<const ManifoldGeometry>(rootGeom)) {
    valid = mani->isValid();
  }
#endif
  LOG("Valid:      %1$6s", (valid ? "yes" : "no"));
}

bool MainWindow::offerColdStartRenderThenContinue()
{
  const bool forPrint = pendingAfterRender_ == PendingAfterRender::Print3D;
  QMessageBox box(this);
  box.setIcon(QMessageBox::Warning);
  box.setWindowTitle(forPrint ? _("3D Print") : _("Export"));
  box.setText(_("The design has not been rendered yet (F6)."));
  box.setInformativeText(forPrint ? _("Render the design and print, or cancel.")
                                  : _("Render the design and export, or cancel."));
  // Same roles as the stale-render dialog and session-save prompts: primary
  // affirmative = AcceptRole, dismiss = RejectRole (platform lays out Cancel
  // opposite the default action).
  auto *renderButton =
    box.addButton(forPrint ? _("Render and Print") : _("Render and Export"), QMessageBox::AcceptRole);
  auto *cancelButton = box.addButton(_("Cancel"), QMessageBox::RejectRole);
  box.setDefaultButton(renderButton);
  box.setEscapeButton(cancelButton);
  box.exec();

  if (box.clickedButton() == renderButton) {
    // Leave pendingAfterRender_ set so actionRenderDone can resume.
    startRenderThenContinue();
    return false;
  }
  clearPendingAfterRender();
  return false;
}

bool MainWindow::confirmCrossTabGeometryOrRender(EditorInterface *sourceEditor)
{
  const bool forPrint = pendingAfterRender_ == PendingAfterRender::Print3D;
  QString sourceName = _("Untitled");
  if (sourceEditor && !sourceEditor->filepath.isEmpty()) {
    sourceName = QFileInfo(sourceEditor->filepath).fileName();
  }

  QMessageBox box(this);
  box.setIcon(QMessageBox::Warning);
  box.setWindowTitle(forPrint ? _("3D Print") : _("Export"));
  box.setText(QString(_("The current render belongs to a different tab (%1).")).arg(sourceName));
  box.setInformativeText(forPrint ? _("Use that tab's render, render this tab first, or cancel.")
                                  : _("Export that tab's render, render this tab first, or cancel."));
  // Align with cold-start / stale-render: Render = Accept, other-tab = Action, Cancel = Reject.
  auto *otherButton = box.addButton(
    forPrint ? _("Use Other Tab's Render") : _("Export Other Tab's Render"), QMessageBox::ActionRole);
  auto *renderButton =
    box.addButton(forPrint ? _("Render and Print") : _("Render and Export"), QMessageBox::AcceptRole);
  auto *cancelButton = box.addButton(_("Cancel"), QMessageBox::RejectRole);
  box.setDefaultButton(renderButton);
  box.setEscapeButton(cancelButton);
  box.exec();

  if (box.clickedButton() == renderButton) {
    startRenderThenContinue();
    return false;
  }
  if (box.clickedButton() == otherButton) {
    approvedGeometrySourceEditor_ = sourceEditor;
    approvedGeometryTargetEditor_ = activeEditor;
    return true;
  }
  clearPendingAfterRender();
  return false;
}

// Returns if we can export (true) or not(false) (bool)
// Separated into its own function for re-use.
bool MainWindow::canExport(unsigned int dim)
{
  if (!rootGeom) {
    // Cold start: offer Render and Continue when an Export/Print is pending.
    if (pendingAfterRender_ != PendingAfterRender::None) {
      return offerColdStartRenderThenContinue();
    }
    QMessageBox::warning(this, _("Export"), _("Nothing to export! Try rendering first (press F6)"));
    return false;
  }

  // F6 mesh still belongs to another tab.
  const bool usingOtherTabGeom = geometrySourceEditor_ && geometrySourceEditor_ != activeEditor;
  const bool otherTabGeomApproved = usingOtherTabGeom &&
                                    approvedGeometrySourceEditor_ == geometrySourceEditor_ &&
                                    approvedGeometryTargetEditor_ == activeEditor;
  if (usingOtherTabGeom && !otherTabGeomApproved) {
    if (!confirmCrossTabGeometryOrRender(geometrySourceEditor_)) {
      return false;
    }
  }

  // Active tab source changed since its last F6. Skip when the user already
  // chose to export another tab's mesh (contentsRendered is about this tab).
  if (!activeEditor->contentsRendered && !usingOtherTabGeom) {
    const bool forPrint = pendingAfterRender_ == PendingAfterRender::Print3D;
    QMessageBox box(this);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(forPrint ? _("3D Print") : _("Export"));
    box.setText(_("The design has changed since it was last rendered (F6)."));
    box.setInformativeText(
      forPrint ? _("Print the last rendered geometry, render the current design first, or cancel.")
               : _("Export the last rendered geometry, render the current design first, or cancel."));
    // Match cold-start roles: Render = Accept (primary/default), Cancel = Reject.
    // Export Previous is the extra alternative (Action), like session-save's
    // secondary actions — Qt lays out by role so both dialogs keep Cancel and
    // Render on the same sides.
    auto *previousButton =
      box.addButton(forPrint ? _("Use Previous") : _("Export Previous"), QMessageBox::ActionRole);
    auto *renderButton =
      box.addButton(forPrint ? _("Render and Print") : _("Render and Export"), QMessageBox::AcceptRole);
    auto *cancelButton = box.addButton(_("Cancel"), QMessageBox::RejectRole);
    box.setDefaultButton(renderButton);
    box.setEscapeButton(cancelButton);
    box.exec();

    if (box.clickedButton() == renderButton) {
      // Leave pendingAfterRender_ set so actionRenderDone can resume.
      startRenderThenContinue();
      return false;
    }
    if (box.clickedButton() != previousButton) {
      clearPendingAfterRender();
      return false;
    }
    // Export/use previous render — do not resume again after a later render.
    clearPendingAfterRender();
  }

  if (this->rootGeom->getDimension() != dim && dim != 0) {
    QMessageBox::warning(this, _("Export"),
                         QString(_("Current top level object is not a %1D object.")).arg(dim));
    clearPendingAfterRender();
    return false;
  }

  if (rootGeom->isEmpty()) {
    QMessageBox::warning(this, _("Export"), _("Current top level object is empty."));
    clearPendingAfterRender();
    return false;
  }

  auto guard = scopedSetCurrentOutput();
#ifdef ENABLE_CGAL
  auto N = dynamic_cast<const CGALNefGeometry *>(rootGeom.get());
  if (N && !N->p3->is_simple()) {
    LOG(message_group::UI_Warning,
        "Object may not be a valid 2-manifold and may need repair! See "
        "https://en.wikibooks.org/wiki/OpenSCAD_User_Manual/STL_Import_and_Export");
  }
#endif
#ifdef ENABLE_MANIFOLD
  auto manifold = dynamic_cast<const ManifoldGeometry *>(rootGeom.get());
  if (manifold && !manifold->isValid()) {
    LOG(message_group::UI_Warning,
        "Object may not be a valid manifold and may need repair! "
        "Error message: %1$s. See "
        "https://en.wikibooks.org/wiki/OpenSCAD_User_Manual/STL_Import_and_Export",
        ManifoldUtils::statusToString(manifold->getManifold().Status()));
  }
#endif

  return true;
}

void MainWindow::clearPendingAfterRender()
{
  pendingAfterRender_ = PendingAfterRender::None;
  pendingAfterRenderEditor_ = nullptr;
  approvedGeometrySourceEditor_ = nullptr;
  approvedGeometryTargetEditor_ = nullptr;
}

void MainWindow::startRenderThenContinue()
{
  // Remember which tab asked to continue after F6 (user may switch tabs meanwhile).
  pendingAfterRenderEditor_ = activeEditor;
  // Match on_designActionRender_triggered(): one lock level that compileEnded() releases.
  // Safe when the caller already holds GuiLocker — the caller's unlock happens first,
  // then compileEnded() releases this level.
  GuiLocker::lock();
  prepareCompile("cgalRender", true, false);
  compile(false);
}

void MainWindow::runPendingAfterRender()
{
  const auto pending = pendingAfterRender_;
  EditorInterface *const editor = pendingAfterRenderEditor_;
  clearPendingAfterRender();

  if (pending == PendingAfterRender::None) return;

  if (editor) {
    if (!tabManager->editorList.contains(editor)) {
      // Initiating tab was closed during the render.
      return;
    }
    if (editor != activeEditor) {
      tabManager->switchToEditor(editor);
    }
  }

  switch (pending) {
  case PendingAfterRender::Export:   actionExport(); break;
  case PendingAfterRender::ExportAs: actionExportAs(); break;
  case PendingAfterRender::Print3D:  on_designAction3DPrint_triggered(); break;
  case PendingAfterRender::None:     break;
  }
}

namespace {

struct ExportFormatChoice {
  FileFormat format;
  QString filter;  // Qt name-filter string
};

FileFormatInfo foldablePsInfo()
{
  return {FileFormat::PS, "ps", "ps", "Foldable PS"};
}

QString formatFilterLabel(const FileFormatInfo& info)
{
  // Native dialogs parse filters as "Description (*.ext)". Nested parentheses
  // in the description (e.g. "STL (ascii)") make many portals show only "STL",
  // so ASCII and binary STL become indistinguishable in the type dropdown.
  QString description;
  if (info.format == FileFormat::ASCII_STL) {
    description = _("ASCII STL");
  } else if (info.format == FileFormat::BINARY_STL) {
    description = _("Binary STL");
  } else {
    description = QString::fromStdString(info.description);
    if (description.contains(QLatin1Char('('))) {
      description.replace(QLatin1Char('('), QLatin1String("- "));
      description.remove(QLatin1Char(')'));
      description = description.simplified();
    }
  }
  return QStringLiteral("%1 (*.%2)").arg(description, QString::fromStdString(info.suffix));
}

std::vector<ExportFormatChoice> buildExportFormatChoices()
{
  std::vector<ExportFormatChoice> choices;
  const std::vector<FileFormat> menuOrder = {
    FileFormat::ASCII_STL, FileFormat::BINARY_STL, FileFormat::OBJ, FileFormat::POV, FileFormat::OFF,
    FileFormat::WRL,
#ifdef ENABLE_CGAL
    FileFormat::PS,
#endif
    FileFormat::STEP,      FileFormat::GCODE,
#ifdef ENABLE_LIB3MF
    FileFormat::_3MF,
#endif
    FileFormat::DXF,       FileFormat::SVG,        FileFormat::CSG, FileFormat::PDF, FileFormat::PNG,
  };

  for (FileFormat format : menuOrder) {
    FileFormatInfo info = (format == FileFormat::PS) ? foldablePsInfo() : fileformat::info(format);
    if (format != FileFormat::PS && info.identifier.empty()) continue;
    choices.push_back({format, formatFilterLabel(info)});
  }
  return choices;
}

bool isGuiExportFormat(FileFormat format)
{
  for (const auto& choice : buildExportFormatChoices()) {
    if (choice.format == format) return true;
  }
  return false;
}

QString byExtensionFilter()
{
  // Qt name filters need a wildcard pattern; without one the dialog can show an empty list.
  return _("By Extension (*.*)");
}

bool resolveExportFormatFromSuffix(const QString& suffix, FileFormat& format)
{
  const QString s = suffix.toLower();
  if (s.isEmpty()) return false;
#ifdef ENABLE_CGAL
  // Foldable PS is not in the standard fileformat registry identifier map.
  if (s == QStringLiteral("ps")) {
    format = FileFormat::PS;
    return true;
  }
#endif
  // Only accept identifiers that are actually offered in this build's Export UI.
  if (fileformat::fromIdentifier(s.toStdString(), format) && isGuiExportFormat(format)) return true;

  // Match registry / menu suffixes that differ from the identifier (e.g. .stp vs "step").
  // Prefer ASCII STL when both STL variants share the suffix.
  for (const auto& choice : buildExportFormatChoices()) {
    if (choice.format == FileFormat::BINARY_STL) continue;
    const FileFormatInfo info =
      (choice.format == FileFormat::PS) ? foldablePsInfo() : fileformat::info(choice.format);
    if (QString::fromStdString(info.suffix).toLower() == s) {
      format = choice.format;
      return true;
    }
  }
  return false;
}

}  // namespace

QString MainWindow::exportStartDirectory() const
{
  if (!lastExportDirectory.isEmpty()) {
    const QFileInfo fi(lastExportDirectory);
    if (fi.isDir()) return lastExportDirectory;
  }
  if (activeEditor && !activeEditor->filepath.isEmpty()) {
    return QFileInfo(activeEditor->filepath).absolutePath();
  }
  const QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
  if (!pictures.isEmpty() && QDir(pictures).exists()) return pictures;
  const QString home = QDir::homePath();
  if (!home.isEmpty() && QDir(home).exists()) return home;
  return QDir::currentPath();
}

QString MainWindow::defaultExportBasename() const
{
  if (!activeEditor || activeEditor->filepath.isEmpty()) return QStringLiteral("Untitled");
  return QFileInfo(activeEditor->filepath).completeBaseName();
}

QString MainWindow::defaultExportSuffix() const
{
  FileFormat format = FileFormat::ASCII_STL;
  const std::string& pref3d = Settings::Settings::toolbarExport3D.value();
  const std::string& pref2d = Settings::Settings::toolbarExport2D.value();
  if (rootGeom && rootGeom->getDimension() == 2) {
    if (!fileformat::fromIdentifier(pref2d, format) || !isGuiExportFormat(format)) {
      format = FileFormat::DXF;
    }
  } else {
    if (!fileformat::fromIdentifier(pref3d, format) || !isGuiExportFormat(format)) {
      format = FileFormat::ASCII_STL;
    }
  }
  if (format == FileFormat::PS) return QStringLiteral("ps");
  return QString::fromStdString(fileformat::toSuffix(format));
}

FileFormatInfo MainWindow::fileFormatInfoFor(FileFormat format) const
{
  if (format == FileFormat::PS) return foldablePsInfo();
  return fileformat::info(format);
}

void MainWindow::updateExportMenuText()
{
  if (!fileActionExport) return;
  if (activeEditor && activeEditor->lastExport) {
    const QString name = QFileInfo(activeEditor->lastExport->path)
                           .fileName()
                           .replace(QLatin1Char('&'), QLatin1String("&&"));
    fileActionExport->setText(QString(_("E&xport to %1")).arg(name));
  } else {
    fileActionExport->setText(_("&Export..."));
  }
}

void MainWindow::updateExportToolbarIcon()
{
  if (fileActionExport) {
    QAction *pref3d = formatIdentifierToAction(Settings::Settings::toolbarExport3D.value());
    if (pref3d && !pref3d->icon().isNull()) {
      fileActionExport->setIcon(pref3d->icon());
    }
  }
  if (fileActionExportAs) {
    QAction *pref2d = formatIdentifierToAction(Settings::Settings::toolbarExport2D.value());
    if (pref2d && !pref2d->icon().isNull()) {
      fileActionExportAs->setIcon(pref2d->icon());
    }
  }
}

bool MainWindow::promptExportOptions(FileFormat format, ExportInfo& exportInfo)
{
  switch (format) {
  case FileFormat::PDF: {
    ExportPdfDialog dialog;
    if (dialog.exec() == QDialog::Rejected) return false;
    exportInfo.optionsPdf = dialog.getOptions();
    return true;
  }
  case FileFormat::_3MF: {
    Export3mfDialog dialog;
    if (dialog.exec() == QDialog::Rejected) return false;
    exportInfo.options3mf = dialog.getOptions();
    return true;
  }
  case FileFormat::SVG: {
    ExportSvgDialog dialog;
    if (dialog.exec() == QDialog::Rejected) return false;
    exportInfo.optionsSvg = std::make_shared<ExportSvgOptions>(dialog.getOptions());
    return true;
  }
  case FileFormat::GCODE: {
    ExportGcodeDialog dialog;
    if (dialog.exec() == QDialog::Rejected) return false;
    exportInfo.optionsGcode = std::make_shared<ExportGcodeOptions>(dialog.getOptions());
    return true;
  }
  default: return true;
  }
}

bool MainWindow::confirmExportPreconditions()
{
  // This generic check is used only before a save-as dialog, where the format
  // is not known yet. Remembered Export uses confirmExportFormat() directly.
  // No F6 mesh yet.
  if (!rootGeom) {
    // Never open save-as on cold start.
    if (pendingAfterRender_ != PendingAfterRender::None) {
      return offerColdStartRenderThenContinue();
    }
    return false;
  }

  // Export / Export as both start from the currently displayed F6 result.
  // Ask about cross-tab ownership before save-as, then retain the answer until
  // confirmExportFormat() so the same warning is not shown twice.
  const bool opensSaveAs =
    pendingAfterRender_ == PendingAfterRender::ExportAs ||
    (pendingAfterRender_ == PendingAfterRender::Export && activeEditor && !activeEditor->lastExport);
  if (opensSaveAs && geometrySourceEditor_ && geometrySourceEditor_ != activeEditor) {
    return confirmCrossTabGeometryOrRender(geometrySourceEditor_);
  }
  // Same-tab save-as: format-specific checks happen after format selection.
  return true;
}

bool MainWindow::confirmExportFormat(FileFormat format)
{
  if (format == FileFormat::PNG) {
    return true;
  }
  if (format == FileFormat::CSG) {
    if (!this->rootNode) {
      QMessageBox::warning(this, _("Export"), _("Nothing to export. Please try compiling first."));
      clearPendingAfterRender();
      return false;
    }
    // CSG comes from the last compiled tab (renderedEditor), not from F6.
    const bool compiledOtherTab = renderedEditor && renderedEditor != activeEditor;
    const bool compiledOtherTabApproved = compiledOtherTab &&
                                          approvedGeometrySourceEditor_ == renderedEditor &&
                                          approvedGeometryTargetEditor_ == activeEditor;
    if (compiledOtherTab && !compiledOtherTabApproved) {
      if (!confirmCrossTabGeometryOrRender(renderedEditor)) {
        return false;
      }
    }
    return true;
  }

  unsigned int dim = 0;
  if (fileformat::is3D(format) || format == FileFormat::PS) dim = 3;
  else if (fileformat::is2D(format)) dim = 2;

  if (!rootGeom) {
    // Save-as already chose a mesh format — offer render, then reopen Export as…
    if (pendingAfterRender_ == PendingAfterRender::None) {
      pendingAfterRender_ = PendingAfterRender::ExportAs;
    }
    return offerColdStartRenderThenContinue();
  }
  // Full ownership / stale / dimension checks (may start Render-and-Export).
  return canExport(dim);
}

bool MainWindow::writeExportFile(const QString& filename, FileFormat format, ExportInfo& exportInfo)
{
  const auto type_name = QString::fromStdString(exportInfo.info.description);
  auto guard = scopedSetCurrentOutput();

  if (format == FileFormat::CSG) {
    if (!this->rootNode) {
      LOG(message_group::Error, "Nothing to export. Please try compiling first.");
      return false;
    }
    std::ofstream fstream(std::filesystem::u8path(filename.toStdString()));
    if (!fstream.is_open()) {
      LOG("Can't open file \"%1$s\" for export", filename.toStdString());
      return false;
    }
    fstream << this->tree.getString(*this->rootNode, "\t") << "\n";
    fstream.close();
    if (!fstream) {
      LOG("Error writing file \"%1$s\"", filename.toStdString());
      return false;
    }
    fileExportedMessage("CSG", filename);
    return true;
  }

  if (format == FileFormat::PNG) {
    qglview->grabFrame();
    const bool saveResult = qglview->save(filename.toStdString().c_str());
    if (saveResult) {
      fileExportedMessage("PNG", filename);
      return true;
    }
    LOG("Can't open file \"%1$s\" for export image", filename.toStdString());
    return false;
  }

  // Caller must have validated via confirmExportPreconditions / confirmExportFormat.
  if (!rootGeom) {
    LOG(message_group::Error, "Nothing to export! Try rendering first (press F6)");
    return false;
  }

  const bool exportResult = exportFileByName(rootGeom, filename.toStdString(), exportInfo);
  if (exportResult) fileExportedMessage(type_name, filename);
  return exportResult;
}

void MainWindow::rememberSuccessfulExport(const QString& filename, FileFormat format,
                                          const ExportInfo& exportInfo)
{
  lastExportDirectory = QFileInfo(filename).absolutePath();
  if (!activeEditor) return;

  EditorInterface::LastExport state;
  state.path = filename;
  state.format = format;
  state.optionsPdf = exportInfo.optionsPdf;
  state.options3mf = exportInfo.options3mf;
  state.optionsSvg = exportInfo.optionsSvg;
  state.optionsGcode = exportInfo.optionsGcode;
  activeEditor->lastExport = std::move(state);
  activeEditor->sessionMetadataModified = true;
  TabManager::bumpSessionDirtyGeneration();
  updateExportMenuText();
}

bool MainWindow::performRememberedExport(bool checkPreconditions)
{
  if (!activeEditor || !activeEditor->lastExport) return false;
  if (GuiLocker::isLocked()) return false;
  const GuiLocker lock;

  const auto& remembered = *activeEditor->lastExport;
  if (checkPreconditions && !confirmExportFormat(remembered.format)) return false;

  const FileFormatInfo info = fileFormatInfoFor(remembered.format);
  ExportInfo exportInfo =
    createExportInfo(remembered.format, info, activeEditor->filepath.toStdString(), &qglview->cam, {});
  // Keep createExportInfo() defaults when a session restore omitted options.
  if (remembered.optionsPdf) exportInfo.optionsPdf = remembered.optionsPdf;
  if (remembered.options3mf) exportInfo.options3mf = remembered.options3mf;
  if (remembered.optionsSvg) exportInfo.optionsSvg = remembered.optionsSvg;
  if (remembered.optionsGcode) exportInfo.optionsGcode = remembered.optionsGcode;

  // PNG: grab after any prior UI, immediately before write
  if (!writeExportFile(remembered.path, remembered.format, exportInfo)) return false;
  lastExportDirectory = QFileInfo(remembered.path).absolutePath();
  return true;
}

bool MainWindow::runExportAsDialogFlow(bool checkPreconditions)
{
  if (GuiLocker::isLocked()) return false;
  const GuiLocker lock;
  if (!activeEditor) return false;

  if (checkPreconditions && !confirmExportPreconditions()) return false;

  const auto choices = buildExportFormatChoices();
  const QString byExt = byExtensionFilter();
  QStringList filters;
  filters << byExt;
  for (const auto& choice : choices) filters << choice.filter;

  QString directory = exportStartDirectory();
  QString selectedFilter = byExt;
  QString suggestedName = QString("%1.%2").arg(defaultExportBasename(), defaultExportSuffix());

  while (true) {
    QFileDialog dialog(this, _("Export"));
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setFileMode(QFileDialog::AnyFile);
    dialog.setOption(QFileDialog::DontConfirmOverwrite, false);
    dialog.setLabelText(QFileDialog::Accept, _("Export"));
    dialog.setNameFilters(filters);
    dialog.selectNameFilter(selectedFilter);
    dialog.setDirectory(directory);
    dialog.selectFile(suggestedName);
    // Matches design-save dialogs: Qt appends this when the user omits a suffix.
    dialog.setDefaultSuffix(defaultExportSuffix());

    if (dialog.exec() != QDialog::Accepted) return false;

    QStringList selected = dialog.selectedFiles();
    if (selected.isEmpty() || selected.first().isEmpty()) return false;

    QString filename = selected.first();
    selectedFilter = dialog.selectedNameFilter();
    directory = QFileInfo(filename).absolutePath();
    suggestedName = QFileInfo(filename).fileName();

    FileFormat format = FileFormat::ASCII_STL;
    bool resolved = false;
    if (selectedFilter == byExt) {
      const QString suffix = QFileInfo(filename).suffix();
      if (!resolveExportFormatFromSuffix(suffix, format)) {
        QMessageBox::warning(
          this, _("Export"),
          _("The given filename does not have any known file extension. Please enter a known file "
            "extension or select a file format from the file format list."));
        continue;
      }
    } else {
      for (const auto& choice : choices) {
        if (choice.filter == selectedFilter) {
          format = choice.format;
          resolved = true;
          break;
        }
      }
      if (!resolved) {
        QMessageBox::warning(
          this, _("Export"),
          _("The given filename does not have any known file extension. Please enter a known file "
            "extension or select a file format from the file format list."));
        continue;
      }
      // Named filter: ensure the filename uses that format's suffix (setDefaultSuffix
      // only helps when the native dialog honors it; enforce after accept).
      const QString expectedSuffix = QString::fromStdString(fileFormatInfoFor(format).suffix);
      const QFileInfo fi(filename);
      if (fi.suffix().compare(expectedSuffix, Qt::CaseInsensitive) != 0) {
        filename = fi.dir().filePath(fi.completeBaseName() + QLatin1Char('.') + expectedSuffix);
        suggestedName = QFileInfo(filename).fileName();
        if (QFileInfo::exists(filename)) {
          const auto text =
            QString(_("%1 already exists.\nDo you want to replace it?")).arg(suggestedName);
          if (QMessageBox::warning(this, _("Export"), text, QMessageBox::Yes | QMessageBox::No,
                                   QMessageBox::No) != QMessageBox::Yes) {
            continue;
          }
        }
      }
    }

    if (!confirmExportFormat(format)) {
      // Render-and-Export keeps the operation pending. Stop this dialog now;
      // actionRenderDone() will resume it after F6.
      if (pendingAfterRender_ != PendingAfterRender::None) return false;
      // No usable mesh geometry: stop — reopening save-as cannot help until F6.
      // Wrong dimension with existing geometry: let the user pick another format.
      if (!rootGeom || rootGeom->isEmpty()) return false;
      continue;
    }

    const FileFormatInfo info = fileFormatInfoFor(format);
    ExportInfo exportInfo =
      createExportInfo(format, info, activeEditor->filepath.toStdString(), &qglview->cam, {});

    if (!promptExportOptions(format, exportInfo)) {
      // Cancelled options dialog — reopen save-as with same state
      continue;
    }

    if (!writeExportFile(filename, format, exportInfo)) {
      return false;
    }

    rememberSuccessfulExport(filename, format, exportInfo);
    return true;
  }
}

void MainWindow::actionExport()
{
  if (GuiLocker::isLocked()) return;
  pendingAfterRender_ = PendingAfterRender::Export;

  if (activeEditor && activeEditor->lastExport) {
    // Format-aware preconditions exactly once. In particular, stale/cross-tab
    // choices must not be consumed here and then prompted again below.
    if (!confirmExportFormat(activeEditor->lastExport->format)) return;
    if (performRememberedExport(/*checkPreconditions=*/false)) {
      clearPendingAfterRender();
      return;
    }
    // confirmExportFormat may have started Render-and-Export.
    if (pendingAfterRender_ != PendingAfterRender::None) return;
    // Remembered path failed (I/O, etc.) — fall back to Export as… only with mesh.
    if (!rootGeom) {
      clearPendingAfterRender();
      return;
    }
  } else {
    if (!confirmExportPreconditions()) return;
  }

  // Keep ExportAs pending through the dialog so Render-and-Export can resume it.
  pendingAfterRender_ = PendingAfterRender::ExportAs;
  if (!runExportAsDialogFlow(/*checkPreconditions=*/false)) {
    if (!pendingAfterRenderEditor_ && pendingAfterRender_ == PendingAfterRender::ExportAs) {
      clearPendingAfterRender();
    }
    return;
  }
  clearPendingAfterRender();
}

void MainWindow::actionExportAs()
{
  if (GuiLocker::isLocked()) return;
  pendingAfterRender_ = PendingAfterRender::ExportAs;
  if (!confirmExportPreconditions()) return;
  // Leave pending ExportAs set through the dialog for Render-and-Export resume.
  if (!runExportAsDialogFlow(/*checkPreconditions=*/false)) {
    if (!pendingAfterRenderEditor_ && pendingAfterRender_ == PendingAfterRender::ExportAs) {
      clearPendingAfterRender();
    }
    return;
  }
  clearPendingAfterRender();
}

void MainWindow::on_fileActionExport_triggered()
{
  actionExport();
}

void MainWindow::on_fileActionExportAs_triggered()
{
  actionExportAs();
}

void MainWindow::actionExportFileFormat(int fmt)
{
  // Kept for toolbar preference icon lookup / any remaining format actions.
  // Prefer the unified Export / Export as flow.
  Q_UNUSED(fmt);
  actionExportAs();
}

void MainWindow::on_editActionCopy_triggered()
{
  auto *c = dynamic_cast<Console *>(lastFocus);
  if (c) {
    c->copy();
  } else {
    tabManager->copy();
  }
}

void MainWindow::on_editActionCopyViewport_triggered()
{
  const auto& image = qglview->grabFrame();
  auto clipboard = QApplication::clipboard();
  clipboard->setImage(image);
}

void MainWindow::on_designActionFlushCaches_triggered()
{
  auto guard = scopedSetCurrentOutput();
  GeometryCache::instance()->clear();
  CGALCache::instance()->clear();
  dxf_dim_cache.clear();
  dxf_cross_cache.clear();
  SourceFileCache::instance()->clear();

  LOG("Caches Flushed");
}

void MainWindow::viewModeActionsUncheck()
{
  previewModeGroup->setEnabled(false);
}

#ifdef ENABLE_OPENCSG

void MainWindow::viewModeRender()
{
  previewModeGroup->setEnabled(false);
  this->qglview->setRenderer(this->geomRenderer);
  this->qglview->updateColorScheme();
  this->qglview->update();
}

/*!
   Go to the OpenCSG view mode.
   Falls back to thrown together mode if OpenCSG is not available
 */
void MainWindow::on_viewActionPreview_triggered()
{
  viewModePreview();
}

void MainWindow::viewModePreview()
{
  previewModeGroup->setEnabled(true);
  if (this->qglview->hasOpenCSGSupport()) {
    viewActionPreview->setChecked(true);
    this->qglview->setRenderer(this->previewRenderer ? this->previewRenderer
                                                     : this->thrownTogetherRenderer);
    this->qglview->updateColorScheme();
    this->qglview->update();
  } else {
    viewModeThrownTogether();
  }
}

#endif /* ENABLE_OPENCSG */

void MainWindow::updateViewModeAfterGLInit()
{
#ifdef ENABLE_OPENCSG
  viewActionPreview->setEnabled(this->qglview->hasOpenCSGSupport());
  if (this->qglview->hasOpenCSGSupport()) {
    viewModePreview();
  }
#endif
}

void MainWindow::on_viewActionThrownTogether_triggered()
{
  viewModeThrownTogether();
}

void MainWindow::viewModeThrownTogether()
{
  previewModeGroup->setEnabled(true);
  viewActionThrownTogether->setChecked(true);
  this->qglview->setRenderer(this->thrownTogetherRenderer);
  this->qglview->updateColorScheme();
  this->qglview->update();
}

void MainWindow::on_viewActionShowEdges_toggled(bool checked)
{
  QSettingsCached settings;
  settings.setValue("view/showEdges", checked);
  this->qglview->setShowEdges(checked);
  this->qglview->update();
}

void MainWindow::on_viewActionShowAxes_toggled(bool checked)
{
  QSettingsCached settings;
  settings.setValue("view/showAxes", checked);
  this->viewActionShowScaleProportional->setEnabled(checked);
  this->qglview->setShowAxes(checked);
  this->qglview->update();
}

void MainWindow::on_viewActionShowCrosshairs_toggled(bool checked)
{
  QSettingsCached settings;
  settings.setValue("view/showCrosshairs", checked);
  this->qglview->setShowCrosshairs(checked);
  this->qglview->update();
}

void MainWindow::on_viewActionShowScaleProportional_toggled(bool checked)
{
  QSettingsCached settings;
  settings.setValue("view/showScaleProportional", checked);
  this->qglview->setShowScaleProportional(checked);
  this->qglview->update();
}

bool MainWindow::isEmpty()
{
  return activeEditor->toPlainText().isEmpty();
}

void MainWindow::editorContentChanged()
{
  // this slot is called when the content of the active editor changed.
  // it rely on the activeEditor member to pick the new data.

  auto current_doc = activeEditor->toPlainText();
  if (current_doc != lastCompiledDoc) {
    animateWidget->editorContentChanged();

    // removes the live selection feedbacks in both the 3d view and editor.
    clearAllSelectionIndicators();
  }
}

void MainWindow::on_viewActionTop_triggered()
{
  qglview->cam.object_rot << 90, 0, 0;
  qglview->cam.object_trans << 0, 0, 0;
  this->qglview->update();
}

void MainWindow::on_viewActionBottom_triggered()
{
  qglview->cam.object_rot << 270, 0, 0;
  qglview->cam.object_trans << 0, 0, 0;
  this->qglview->update();
}

void MainWindow::on_viewActionLeft_triggered()
{
  qglview->cam.object_rot << 0, 0, 90;
  qglview->cam.object_trans << 0, 0, 0;
  this->qglview->update();
}

void MainWindow::on_viewActionRight_triggered()
{
  qglview->cam.object_rot << 0, 0, 270;
  qglview->cam.object_trans << 0, 0, 0;
  this->qglview->update();
}

void MainWindow::on_viewActionFront_triggered()
{
  qglview->cam.object_rot << 0, 0, 0;
  qglview->cam.object_trans << 0, 0, 0;
  this->qglview->update();
}

void MainWindow::on_viewActionBack_triggered()
{
  qglview->cam.object_rot << 0, 0, 180;
  qglview->cam.object_trans << 0, 0, 0;
  this->qglview->update();
}

void MainWindow::on_viewActionDiagonal_triggered()
{
  qglview->cam.object_rot << 35, 0, -25;
  this->qglview->update();
}

void MainWindow::on_viewActionCenter_triggered()
{
  qglview->cam.object_trans << 0, 0, 0;
  this->qglview->update();
}

void MainWindow::setProjectionType(ProjectionType mode)
{
  const bool isOrthogonal = ProjectionType::ORTHOGONAL == mode;
  QSettingsCached settings;
  settings.setValue("view/orthogonalProjection", isOrthogonal);
  qglview->setOrthoMode(isOrthogonal);
  qglview->update();
}

void MainWindow::on_viewActionPerspective_toggled(bool checked)
{
  if (checked) {
    setProjectionType(ProjectionType::PERSPECTIVE);
  }
}

void MainWindow::on_viewActionOrthogonal_toggled(bool checked)
{
  if (checked) {
    setProjectionType(ProjectionType::ORTHOGONAL);
  }
}

void MainWindow::viewTogglePerspective()
{
  const QSettingsCached settings;
  const bool isOrthogonal = settings.value("view/orthogonalProjection").toBool();
  if (isOrthogonal) {
    viewActionOrthogonal->setChecked(true);
  } else {
    viewActionPerspective->setChecked(true);
  }
}

void MainWindow::on_viewActionResetView_triggered()
{
  this->qglview->resetView();
  this->qglview->update();
}

void MainWindow::on_viewActionViewAll_triggered()
{
  this->qglview->viewAll();
  this->qglview->update();
}

void MainWindow::on_viewActionFullScreen_toggled(bool checked)
{
  if (checked == isFullScreen()) {
    return;
  }
  if (checked) {
    setWindowState(windowState() | Qt::WindowFullScreen);
  } else {
    setWindowState(windowState() & ~Qt::WindowFullScreen);
  }
}

void MainWindow::on_viewActionHideEditorToolBar_toggled(bool checked)
{
  QSettingsCached settings;
  settings.setValue("view/hideEditorToolbar", checked);
  if (checked) {
    editortoolbar->hide();
  } else {
    editortoolbar->show();
  }
}

void MainWindow::on_viewActionHide3DViewToolBar_toggled(bool checked)
{
  QSettingsCached settings;
  settings.setValue("view/hide3DViewToolbar", checked);

  if (checked) {
    viewerToolBar->hide();
  } else {
    viewerToolBar->show();
  }
}

void MainWindow::showLink(const QString& link)
{
  if (link == "#console") {
    consoleDock->show();
  } else if (link == "#errorlog") {
    errorLogDock->show();
  } else if (link == "#colorlist") {
    colorListDock->show();
  }
}

void MainWindow::onEditorDockVisibilityChanged(bool isVisible)
{
  auto e = (ScintillaEditor *)this->activeEditor;
  if (isVisible) {
    e->qsci->setReadOnly(false);
    e->setupAutoComplete(false);
    editorDock->raise();
    tabManager->setFocus();
  } else {
    // Workaround manually disabling interactions with editor by setting it
    // to read-only when not being shown.  This is an upstream bug from Qt
    // (tracking ticket: https://bugreports.qt.io/browse/QTBUG-82939) and
    // may eventually get resolved at which point this bit and the stuff in
    // the else should be removed. Currently known to affect 5.14.1 and 5.15.0
    e->qsci->setReadOnly(true);
    e->setupAutoComplete(true);
  }
  updateExportActions();
}

void MainWindow::onConsoleDockVisibilityChanged(bool isVisible)
{
  if (isVisible) {
    frameCompileResult->hide();
    consoleDock->raise();
    console->setFocus();
  }
}

void MainWindow::onErrorLogDockVisibilityChanged(bool isVisible)
{
  if (isVisible) {
    frameCompileResult->hide();
    errorLogDock->raise();
    errorLogWidget->logTable->setFocus();
  }
}

void MainWindow::onAnimateDockVisibilityChanged(bool isVisible)
{
  if (isVisible) {
    animateDock->raise();
    animateWidget->setFocus();
  }
}

void MainWindow::onFontListDockVisibilityChanged(bool isVisible)
{
  if (isVisible) {
    fontListWidget->update_font_list();
    fontListWidget->setFocus();
    fontListDock->raise();
  }
}

void MainWindow::onColorListDockVisibilityChanged(bool isVisible)
{
  if (isVisible) {
    colorListWidget->setFocus();
    colorListDock->raise();
  }
}

void MainWindow::onViewportControlDockVisibilityChanged(bool isVisible)
{
  if (isVisible) {
    viewportControlDock->raise();
    viewportControlWidget->setFocus();
  }
}

void MainWindow::onParametersDockVisibilityChanged(bool isVisible)
{
  if (isVisible) {
    parameterDock->raise();
    activeEditor->parameterWidget->scrollArea->setFocus();
  }
}

void MainWindow::onAIDockVisibilityChanged(bool isVisible)
{
}

void MainWindow::onExperimentalChanged()
{
  bool aiEnabled = Feature::ExperimentalAiFeatures.is_enabled();
  if (this->aiDock) {
    this->aiDock->toggleViewAction()->setVisible(aiEnabled);
    if (!aiEnabled) {
      this->aiDock->hide();
    }
    if (this->navigationMenu) {
      for (auto *action : this->navigationMenu->actions()) {
        if (action->text() == _("&AI Chat")) {
          action->setVisible(aiEnabled);
        }
      }
    }
  }
}

void MainWindow::onColorListColorSelected(const QString& selectedColor)
{
  activeEditor->insertOrReplaceText(selectedColor);
}

// Use the sender's to detect if we are moving forward/backward in docks
// and search for the next dock to "activate" or "emphasize"
// If no dock can be found, returns the first one.
Dock *MainWindow::getNextDockFromSender(QObject *sender)
{
  int direction = 0;

  auto *action = qobject_cast<QAction *>(sender);
  if (action != nullptr) {
    direction = (action == windowActionNextWindow) ? 1 : -1;
  } else {
    auto *shortcut = qobject_cast<QShortcut *>(sender);
    direction = (shortcut == shortcutNextWindow) ? 1 : -1;
  }

  return findVisibleDockToActivate(direction);
}

void MainWindow::onWindowActionNextPrevHovered()
{
  auto dock = getNextDockFromSender(sender());

  // This can happens if there is no visible dock at all
  if (dock == nullptr) return;

  // Hover signal is emitted at each mouse move, to avoid excessive
  // load we only raise/emphasize if it is not yet done.
  if (rubberBandManager.isEmphasized(dock)) return;

  dock->raise();
  rubberBandManager.emphasize(dock);
}

void MainWindow::onWindowActionNextPrevTriggered()
{
  auto dock = getNextDockFromSender(sender());

  // This can happens if there is no visible dock at all
  if (dock == nullptr) return;

  activateDock(dock);
}

void MainWindow::onWindowShortcutNextPrevActivated()
{
  auto dock = getNextDockFromSender(sender());

  // This can happens if there is no visible dock at all
  if (dock == nullptr) return;

  activateDock(dock);
  rubberBandManager.emphasize(dock);
}

QAction *MainWindow::formatIdentifierToAction(const std::string& identifier) const
{
  FileFormat format;
  if (fileformat::fromIdentifier(identifier, format)) {
    const auto it = exportMap.find(format);
    if (it != exportMap.end()) {
      return it->second;
    }
  }
  return nullptr;
}

void MainWindow::on_editActionInsertTemplate_triggered()
{
  activeEditor->displayTemplates();
}

void MainWindow::on_editActionFoldAll_triggered()
{
  activeEditor->foldUnfold();
}

// Shows the name of the current file in the titles of undocked docks.
void MainWindow::updateDockTitles()
{
  const QString name = getCurrentFileName();
  consoleDock->setNameSuffix(name);
  errorLogDock->setNameSuffix(name);
  animateDock->setNameSuffix(name);
  fontListDock->setNameSuffix(name);
  colorListDock->setNameSuffix(name);
  viewportControlDock->setNameSuffix(name);
  parameterDock->setNameSuffix(name);
}

QString MainWindow::getCurrentFileName() const
{
  if (activeEditor == nullptr) return {};

  const QFileInfo fileInfo(activeEditor->filepath);
  if (!fileInfo.fileName().isEmpty()) {
    return fileInfo.fileName().replace("&", "&&");
  }
#ifdef ENABLE_PYTHON
  QString fname = (activeEditor->language == LANG_PYTHON) ? QStringLiteral("Untitled.py")
                                                          : QStringLiteral("Untitled.scad");
#else
  QString fname = QStringLiteral("Untitled.scad");
#endif
  return fname.replace("&", "&&");
}

/**
 * Convert a dock title to a base name for action naming.
 * Removes mnemonic markers (&) and hyphens, creating a camelCase name.
 * Examples: "&Editor" -> "Editor", "Error-&Log" -> "ErrorLog"
 */
QString MainWindow::getDockBaseName(const QString& title) const
{
  QString baseName = title;
  // Remove mnemonic marker
  baseName.remove('&');
  // Remove hyphens
  baseName.remove('-');
  // Remove spaces
  baseName.remove(' ');
  return baseName;
}

void MainWindow::onTabManagerAboutToCloseEditor(EditorInterface *closingEditor)
{
  // Drop F6 mesh ownership if the tab that produced rootGeom is closing.
  if (closingEditor == geometrySourceEditor_) {
    geometrySourceEditor_ = nullptr;
    rootGeom.reset();
  }

  // This slots is in charge of closing properly the preview when the
  // associated editor is about to close.
  if (closingEditor == renderedEditor) {
    renderedEditor = nullptr;

    // Invalidate renderers before we kill the CSG tree, with our own GL
    // context current so their buffers are deleted where they were created.
    this->qglview->withCurrentContext([this]() {
      this->qglview->setRenderer(nullptr);
#ifdef ENABLE_OPENCSG
      this->previewRenderer = nullptr;
#endif
      this->thrownTogetherRenderer = nullptr;
    });

    // Remove previous CSG tree
    this->absoluteRootNode.reset();

    this->csgRoot.reset();
    this->normalizedRoot.reset();
    this->rootProduct.reset();

    this->rootNode.reset();
    this->tree.setRoot(nullptr);
    this->qglview->update();
  }
}

void MainWindow::onTabManagerEditorContentReloaded(EditorInterface *reloadedEditor)
{
  setCurrentOutput();
  try {
    // when a new editor is created, it is important to compile the initial geometry
    // so the customizer panels are ok. Skip for untrusted Python files — the trust
    // bar will trigger a dry-run once the user clicks "Trust Design".
    const bool canParse = reloadedEditor->language != LANG_PYTHON || reloadedEditor->trusted ||
                          python_trusted || Settings::SettingsPython::globalTrustPython.value() ||
                          reloadedEditor->filepath.isEmpty();
    if (canParse) parseDocument(reloadedEditor, true);
    if (reloadedEditor == activeEditor) {
      lastCompiledDoc = activeEditor->toPlainText();
    }
  } catch (const HardWarningException&) {
    exceptionCleanup();
  } catch (const std::exception& ex) {
    UnknownExceptionCleanup(ex.what());
  } catch (...) {
    UnknownExceptionCleanup();
  }

  // updates the content of the Recents Files menu to integrate the one possibly
  // associated with the created editor. The reason is that an editor can be created
  // or updated without a file associated with it.
  updateRecentFileActions();
}

void MainWindow::onTabManagerEditorChanged(EditorInterface *newEditor)
{
  activeEditor = newEditor;

  if (newEditor == nullptr) return;

#ifdef ENABLE_PYTHON
  updatePythonTrustActions();
  disconnect(editorTrustConnection);
  editorTrustConnection = connect(newEditor, &EditorInterface::trustStateChanged, this, [this]() {
    if (!activeEditor) return;
    updatePythonTrustActions();
    if (activeEditor->trusted) {
      // Populate the customizer via dry-run. If GuiLocker is held (e.g. a compile was
      // already running when trust was granted), defer until the event loop is free so
      // we don't re-enter initPython() while the CSG worker holds the GIL.
      if (GuiLocker::isLocked()) {
        QTimer::singleShot(0, this, [this]() {
          if (activeEditor && activeEditor->trusted) parseTopLevelDocument(true);
        });
      } else {
        parseTopLevelDocument(true);
      }
    }
  });
#endif

  parameterDock->setWidget(newEditor->parameterWidget);
  editActionUndo->setEnabled(newEditor->canUndo());

  const QString name = getCurrentFileName();
  setWindowTitle(activeEditor->filepath);

  consoleDock->setNameSuffix(name);
  errorLogDock->setNameSuffix(name);
  animateDock->setNameSuffix(name);
  fontListDock->setNameSuffix(name);
  colorListDock->setNameSuffix(name);
  viewportControlDock->setNameSuffix(name);

  updateExportMenuText();

  // If there is no renderedEditor we request for a new preview if the
  // auto-reload is enabled.
  const bool editorTrusted = newEditor->trusted || python_trusted ||
                             Settings::SettingsPython::globalTrustPython.value() ||
                             newEditor->filepath.isEmpty() || newEditor->language != LANG_PYTHON;
  if (renderedEditor == nullptr && designActionAutoReload->isChecked() && !MainWindow::isEmpty() &&
      editorTrusted) {
    // Do not prime autoReloadId here for dirty on-disk tabs: session restore already syncs ids for
    // all file-backed tabs, and priming only the *active* tab used to make the first auto-reload
    // compile behave differently from switching to another dirty tab first (empty id → reload path).
    if (!(newEditor->isContentModified() && !newEditor->filepath.isEmpty())) {
      fileChangedOnDisk();  // prime autoReloadId to avoid a false-positive auto-reload on first tick
    }
    actionRenderPreview();
  }
}

Dock *MainWindow::findVisibleDockToActivate(int offset) const
{
  const auto dockCount = docks.size();
  int focusedDockIndex = 0;

  // search among the docks the one that is having the focus. This is done by
  // traversing the widget hierarchy from the focused widget up to the docks that
  // contains it.
  const auto focusWidget = QApplication::focusWidget();
  for (auto widget = focusWidget; widget != nullptr; widget = widget->parentWidget()) {
    for (unsigned int index = 0; index < dockCount; ++index) {
      if (docks[index].first == focusWidget) {
        focusedDockIndex = index;
      }
    }
  }

  for (size_t o = 1; o < dockCount; ++o) {
    // starting from dockCount + focusedDockIndex move left or right (o*offset)
    // to find the first visible one. dockCount is there so there is no situation in which
    // (-1) % dockCount
    const int target = (dockCount + focusedDockIndex + o * offset) % dockCount;
    const auto& dock = docks.at(target).first;

    if (dock->isVisible()) {
      return dock;
    }
  }
  return nullptr;
}

void MainWindow::activateDock(Dock *dock)
{
  if (dock == nullptr) return;

  // We always need to activate the window.
  if (dock->isFloating()) dock->activateWindow();
  else QMainWindow::activateWindow();

  dock->raise();
  dock->setFocus();
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
  if (event->mimeData()->hasUrls()) {
    event->acceptProposedAction();
  }
}

void MainWindow::dropEvent(QDropEvent *event)
{
  const QList<QUrl> urls = event->mimeData()->urls();
  for (const auto& url : urls) {
    handleFileDrop(url);
  }
}

void MainWindow::handleFileDrop(const QUrl& url)
{
  if (url.scheme() != "file") return;
  // Also called directly when a file is dropped onto the editor, without dropEvent()
  auto guard = scopedSetCurrentOutput();
  const auto fileName = url.toLocalFile();
  const auto suffix = Importer::effectiveSuffixForOpen(fileName);
  const auto cmd = Importer::knownFileExtensions.value(suffix);
  if (cmd.isEmpty()) {
    tabManager->open(fileName);
  } else {
    activeEditor->insert(cmd.arg(fileName));
  }
}

void MainWindow::on_helpActionAbout_triggered()
{
  qApp->setWindowIcon(QApplication::windowIcon());
  auto dialog = new AboutDialog(this);
  dialog->exec();
  dialog->deleteLater();
}

void MainWindow::on_helpActionHomepage_triggered()
{
  UIUtils::openHomepageURL();
}

void MainWindow::on_helpActionManual_triggered()
{
  UIUtils::openUserManualURL();
}

void MainWindow::on_helpActionOfflineManual_triggered()
{
  UIUtils::openOfflineUserManual();
}

void MainWindow::on_helpActionCheatSheet_triggered()
{
  UIUtils::openCheatSheetURL();
}

void MainWindow::on_helpActionPythonCheatSheet_triggered()
{
  UIUtils::openPythonCheatSheetURL();
}

void MainWindow::on_helpActionOfflineCheatSheet_triggered()
{
  UIUtils::openOfflineCheatSheet();
}

void MainWindow::on_helpActionLibraryInfo_triggered()
{
  if (!this->libraryInfoDialog) {
    const QString rendererInfo(qglview->getRendererInfo().c_str());
    auto dialog = new LibraryInfoDialog(rendererInfo);
    this->libraryInfoDialog = dialog;
  }
  this->libraryInfoDialog->show();
}

void MainWindow::on_helpActionReportIssue_triggered()
{
  UIUtils::openReportIssueURL(QString::fromStdString(qglview->getRendererInfo()), this);
}

void MainWindow::closeEvent(QCloseEvent *event)
{
  isClosing = true;

  if (!isSessionQuitting) {
    if (scadApp->windowManager.getWindows().size() == 1) {
      isClosing = false;
      event->ignore();
      persistWindowGeometry();
      quitApplication();
      return;
    }
    if (!tabManager->shouldClose()) {
      isClosing = false;
      event->ignore();
      return;
    }
  }

  progress_report_fin();
  MainWindow *outputSurvivor = nullptr;
  {
    const auto& wins = scadApp->windowManager.getWindows();
    MainWindow *otherWindow = nullptr;
    for (MainWindow *w : wins) {
      if (w != this) {
        otherWindow = w;
        break;
      }
    }
    if (!isSessionQuitting && otherWindow != nullptr) {
      MainWindow *outTarget = scadApp->windowManager.getLastActive();
      if (outTarget == nullptr || outTarget == this) {
        outTarget = otherWindow;
      }
      outputSurvivor = outTarget;
      outTarget->setCurrentOutput();
    } else {
      hideCurrentOutput();
    }
  }

  if (!outputSurvivor) {
    // Log to stdout from now on (no remaining GUI console owns the handler)
    clearCurrentOutput();
  }

  QSettingsCached settings;
  persistWindowGeometry();
  auto windowState = saveState();
  UIUtils::dumpSaveState(windowState);
  settings.setValue("window/state", windowState);
  if (activeEditor->tempFile) {
    delete activeEditor->tempFile;
    activeEditor->tempFile = nullptr;
  }

  // Disable invokeMethod calls for consoleOutput during shutdown,
  // otherwise will segfault if echos are in progress.
  if (!outputSurvivor) {
    hideCurrentOutput();
  }
  event->accept();
}

void MainWindow::on_editActionPreferences_triggered()
{
  GlobalPreferences::inst()->update();
  GlobalPreferences::inst()->show();
  GlobalPreferences::inst()->activateWindow();
  GlobalPreferences::inst()->raise();
}

void MainWindow::setColorScheme(const QString& scheme)
{
  RenderSettings::inst()->colorscheme = scheme.toStdString();
  this->qglview->setColorScheme(scheme.toStdString());
  this->qglview->update();
}

void MainWindow::setFont(const QString& family, uint size)
{
  QFont font;
  if (!family.isEmpty()) font.setFamily(family);
  else font.setFixedPitch(true);
  if (size > 0) font.setPointSize(size);
  font.setStyleHint(QFont::TypeWriter);
  activeEditor->setFont(font);
}

void MainWindow::consoleOutput(const Message& msgObj, void *userdata)
{
  // Invoke the method in the main thread in case the output
  // originates in a worker thread.
  auto thisp = static_cast<MainWindow *>(userdata);
  QMetaObject::invokeMethod(thisp, "consoleOutput", Q_ARG(Message, msgObj));
}

void MainWindow::consoleOutput(const Message& msgObj)
{
  this->console->addMessage(msgObj);
  if (msgObj.group == message_group::Warning || msgObj.group == message_group::Deprecated) {
    ++this->compileWarnings;
  } else if (msgObj.group == message_group::Error) {
    ++this->compileErrors;
  }
  // FIXME: scad parsing/evaluation should be done on separate thread so as not to block the gui.
  // Then processEvents should no longer be needed here.
  this->processEvents();
  if (consoleUpdater && !consoleUpdater->isActive()) {
    consoleUpdater->start(50);  // Limit console updates to 20 FPS
  }
}

void MainWindow::consoleOutputRaw(const QString& html)
{
  this->console->addHtml(html);
  this->processEvents();
}

void MainWindow::errorLogOutput(const Message& log_msg, void *userdata)
{
  auto thisp = static_cast<MainWindow *>(userdata);
  QMetaObject::invokeMethod(thisp, "errorLogOutput", Q_ARG(Message, log_msg));
}

void MainWindow::errorLogOutput(const Message& log_msg)
{
  this->errorLogWidget->toErrorLog(log_msg);
}

void MainWindow::setCurrentOutput()
{
  set_output_handler(&MainWindow::consoleOutput, &MainWindow::errorLogOutput, this);
}

void MainWindow::hideCurrentOutput()
{
  set_output_handler(&MainWindow::noOutputConsole, &MainWindow::noOutputErrorLog, this);
}

void MainWindow::clearCurrentOutput()
{
  set_output_handler(nullptr, nullptr, nullptr);
}

void MainWindow::openCSGSettingsChanged()
{
#ifdef ENABLE_OPENCSG
  OpenCSG::setOption(OpenCSG::AlgorithmSetting,
                     GlobalPreferences::inst()->getValue("advanced/forceGoldfeather").toBool()
                       ? OpenCSG::Goldfeather
                       : OpenCSG::Automatic);
#endif
}

void MainWindow::processEvents()
{
  if (this->procevents) QApplication::processEvents();
}

QString MainWindow::exportPath(const QString& suffix, const QString& basename)
{
  // Derive the directory.
  const auto path_it = this->exportPaths.find(suffix);
  QString dir;
  if (path_it != exportPaths.end()) {
    dir = QFileInfo(path_it->second).absolutePath();
  } else if (!activeEditor->filepath.isEmpty()) {
    dir = QFileInfo(activeEditor->filepath).absolutePath();
  } else {
    dir = QString::fromStdString(PlatformUtils::userDocumentsPath());
  }

  // Derive the base name.
  const auto derivedBasename = !basename.isEmpty() ? basename
                               : !activeEditor->filepath.isEmpty()
                                 ? QFileInfo(activeEditor->filepath).completeBaseName()
                                 : "Untitled";

  // Construct the full path.
  return QString("%1/%2.%3").arg(dir, derivedBasename, suffix);
}

void MainWindow::jumpToLine(int line, int col)
{
  this->activeEditor->setCursorPosition(line, col);
}

void MainWindow::resetMeasurementsState(bool enable, const QString& tooltipMessage)
{
  if (RenderSettings::inst()->backend3D != RenderBackend3D::ManifoldBackend) {
    enable = false;
    static const auto noCGALMessage =
      "Measurements only work with Manifold backend; Preferences->Advanced->3D Rendering->Backend";
    this->designActionMeasureDist->setToolTip(noCGALMessage);
    this->designActionMeasureAngle->setToolTip(noCGALMessage);
  } else {
    this->designActionMeasureDist->setToolTip(tooltipMessage);
    this->designActionMeasureAngle->setToolTip(tooltipMessage);
  }

  this->designActionMeasureDist->setEnabled(enable);
  this->designActionMeasureDist->setChecked(false);
  this->designActionMeasureAngle->setEnabled(enable);
  this->designActionMeasureAngle->setChecked(false);
  this->designActionFindHandle->setChecked(false);

  (void)meas.stopMeasure();
  activeMeasurement = nullptr;
  this->qglview->handle_mode = false;
}

/**
  Initialize the GUI from the .ui design file and other top-level GUI setup.
 */
void MainWindow::setupWindow()
{
  installEventFilter(this);
  setupUi(this);
  this->fileActionWelcome->setText(QString(_("Welcome...")));
  this->fileActionCloseWindow->setText(QString(_("Close &Window")));
  this->setAttribute(Qt::WA_DeleteOnClose);
  scadApp->windowManager.add(this);
  setAcceptDrops(true);
}

/**
  Set up non-GUI elements like timers, workers, sounds, etc.
 */
void MainWindow::setupCoreSubsystems()
{
  renderCompleteSoundEffect = new QSoundEffect(this);
  renderCompleteSoundEffect->setSource(QUrl("qrc:/sounds/complete.wav"));

  this->geometryWorker = new GeometryWorker();
  connect(this->geometryWorker, &GeometryWorker::done, this, &MainWindow::actionRenderDone);
  this->csgworker = new CSGWorker(this);
  connect(this->csgworker, SIGNAL(done(void)), this, SLOT(compileCSGDone(void)));

  autoReloadTimer = new QTimer(this);
  autoReloadTimer->setSingleShot(false);
  autoReloadTimer->setInterval(autoReloadPollingPeriodMS);
  connect(autoReloadTimer, &QTimer::timeout, this, &MainWindow::checkAutoReload);

  waitAfterReloadTimer = new QTimer(this);
  waitAfterReloadTimer->setSingleShot(true);
  waitAfterReloadTimer->setInterval(autoReloadPollingPeriodMS);
  connect(waitAfterReloadTimer, &QTimer::timeout, this, &MainWindow::waitAfterReload);

  consoleUpdater = new QTimer(this);
  consoleUpdater->setSingleShot(true);
  connect(consoleUpdater, &QTimer::timeout, this->console, &Console::update);
  this->consoleUpdater->start(0);  // Show initial messages immediately

  progressThrottle->start();
}

/**
  Initialize preferences and set up connections to respond to preference changes.
 */
void MainWindow::setupPreferences()
{
  connect(GlobalPreferences::inst(), &Preferences::updateReorderMode, this,
          &MainWindow::updateReorderMode);
  connect(GlobalPreferences::inst(), &Preferences::updateUndockMode, this,
          &MainWindow::updateUndockMode);
  connect(GlobalPreferences::inst(), &Preferences::openCSGSettingsChanged, this,
          &MainWindow::openCSGSettingsChanged);
  connect(GlobalPreferences::inst(), &Preferences::colorSchemeChanged, this,
          &MainWindow::setColorScheme);
  connect(GlobalPreferences::inst(), &Preferences::toolbarExportChanged, this,
          &MainWindow::updateExportActions);
#ifdef ENABLE_PYTHON
  connect(GlobalPreferences::inst(), &Preferences::editorConfigChanged, this,
          [this]() { updatePythonTrustActions(); });
#endif

  connect(GlobalPreferences::inst(), &Preferences::requestRedraw, this->qglview,
          QOverload<>::of(&QGLView::update));
  connect(GlobalPreferences::inst(), &Preferences::updateMouseCentricZoom, this->qglview,
          &QGLView::setMouseCentricZoom);
  connect(GlobalPreferences::inst()->MouseConfig, &MouseConfigWidget::updateMouseActions, this,
          &MainWindow::setAllMouseViewActions);

  GlobalPreferences::inst()->apply_win();
  GlobalPreferences::inst()->ButtonConfig->init();
  GlobalPreferences::inst()->MouseConfig->init();

  connect(GlobalPreferences::inst()->ButtonConfig, &ButtonConfigWidget::inputMappingChanged,
          InputDriverManager::instance(), &InputDriverManager::onInputMappingUpdated,
          Qt::UniqueConnection);
  connect(GlobalPreferences::inst()->AxisConfig, &AxisConfigWidget::inputMappingChanged,
          InputDriverManager::instance(), &InputDriverManager::onInputMappingUpdated,
          Qt::UniqueConnection);
  connect(GlobalPreferences::inst()->AxisConfig, &AxisConfigWidget::inputCalibrationChanged,
          InputDriverManager::instance(), &InputDriverManager::onInputCalibrationUpdated,
          Qt::UniqueConnection);
  connect(GlobalPreferences::inst()->AxisConfig, &AxisConfigWidget::inputGainChanged,
          InputDriverManager::instance(), &InputDriverManager::onInputGainUpdated, Qt::UniqueConnection);

  connect(GlobalPreferences::inst(), &Preferences::ExperimentalChanged, this,
          &MainWindow::onExperimentalChanged);
  onExperimentalChanged();
}

/**
  Set up resources related to the Status Bar
 */
void MainWindow::setupStatusBar()
{
  // Must be initialized before setupEditor(), because creating a tab triggers
  // tabSwitched -> onLanguageActiveChanged -> updateLanguageLabel() which
  // dereferences these pointers.
  this->languageLabel = nullptr;
  this->versionLabel = nullptr;
  // Remove ugly frames in the QStatusBar when using additional widgets.
  const auto stylesheet = QString(R"(
    QStatusBar::item {
        border: 0px solid black;
    }
  )");
  this->statusBar()->setStyleSheet(stylesheet);
  updateStatusBar(nullptr);
}

/**
  Set up resources related to the Console dock widget
 */
void MainWindow::setupConsole()
{
  connect(this->console, &Console::openWindowRequested, this, &MainWindow::showLink);
  connect(this->console, &Console::openFile, this, &MainWindow::openFileFromPath);

  QObject::connect(consoleDock, &Dock::visibilityChanged, this,
                   &MainWindow::onConsoleDockVisibilityChanged);

  this->console->setConsoleFont(
    GlobalPreferences::inst()->getValue("advanced/consoleFontFamily").toString(),
    GlobalPreferences::inst()->getValue("advanced/consoleFontSize").toUInt());

  const QString version =
    QString("<b>PythonSCAD %1</b>").arg(QString::fromStdString(std::string(openscad_versionnumber)));
  const QString weblink = "<a href=\"https://www.pythonscad.org/\">https://www.pythonscad.org/</a><br>";

  consoleOutputRaw(version);
  consoleOutputRaw(weblink);
  consoleOutputRaw(copyrighttext);
}

/**
  Set up resources related to the Error Log dock widget
 */
void MainWindow::setupErrorLog()
{
  connect(this->errorLogWidget, &ErrorLog::openFile, this, &MainWindow::openFileFromPath);

  QObject::connect(errorLogDock, &Dock::visibilityChanged, this,
                   &MainWindow::onErrorLogDockVisibilityChanged);
}

/**
  Set up resources related to the Editor dock widget
 */
void MainWindow::setupEditor(const QStringList& filenames)
{
  QString ctorFirst;
  if (!filenames.isEmpty()) {
    const QString& f0 = filenames[0];
    if (!f0.startsWith(QStringLiteral(":session:")) && TabManager::isMissingDesignDocumentPath(f0)) {
      deferredCliMissingFile = QFileInfo(f0).absoluteFilePath();
    } else {
      ctorFirst = f0;
    }
  }

  tabManager = new TabManager(this, ctorFirst);
  activeEditor = tabManager->editor;
  editorDockContents->layout()->addWidget(tabManager->getTabContent());
  if (!deferredCliMissingFile.isEmpty()) {
    tabManager->getTabContent()->hide();
  }

  connect(this->fileActionNew, &QAction::triggered, tabManager, &TabManager::actionNew);
  connect(this->fileActionClose, &QAction::triggered, tabManager, &TabManager::closeCurrentTab);
  connect(this->fileActionSaveAll, &QAction::triggered, tabManager, &TabManager::saveAll);

  connect(this, &MainWindow::highlightError, tabManager, &TabManager::highlightError);
  connect(this, &MainWindow::unhighlightLastError, tabManager, &TabManager::unhighlightLastError);

  connect(this->editActionUndo, &QAction::triggered, tabManager, &TabManager::undo);
  connect(this->editActionRedo, &QAction::triggered, tabManager, &TabManager::redo);
  connect(this->editActionRedo_2, &QAction::triggered, tabManager, &TabManager::redo);
  connect(this->editActionCut, &QAction::triggered, tabManager, &TabManager::cut);
  connect(this->editActionPaste, &QAction::triggered, tabManager, &TabManager::paste);

  connect(this->editActionIndent, &QAction::triggered, tabManager, &TabManager::indentSelection);
  connect(this->editActionUnindent, &QAction::triggered, tabManager, &TabManager::unindentSelection);
  connect(this->editActionComment, &QAction::triggered, tabManager, &TabManager::commentSelection);
  connect(this->editActionUncomment, &QAction::triggered, tabManager, &TabManager::uncommentSelection);
  connect(this->editActionMoveLineUp, &QAction::triggered, tabManager, &TabManager::moveLineUp);
  connect(this->editActionMoveLineDown, &QAction::triggered, tabManager, &TabManager::moveLineDown);

  connect(this->editActionToggleBookmark, &QAction::triggered, tabManager, &TabManager::toggleBookmark);
  connect(this->editActionNextBookmark, &QAction::triggered, tabManager, &TabManager::nextBookmark);
  connect(this->editActionPrevBookmark, &QAction::triggered, tabManager, &TabManager::prevBookmark);
  connect(this->editActionJumpToNextError, &QAction::triggered, tabManager,
          &TabManager::jumpToNextError);

  connect(tabManager, &TabManager::editorAboutToClose, this,
          &MainWindow::onTabManagerAboutToCloseEditor);
  connect(tabManager, &TabManager::currentEditorChanged, this, &MainWindow::onTabManagerEditorChanged);
  connect(tabManager, &TabManager::editorContentReloaded, this,
          &MainWindow::onTabManagerEditorContentReloaded);

  connect(this->editActionNextTab, &QAction::triggered, tabManager, &TabManager::nextTab);
  connect(this->editActionPrevTab, &QAction::triggered, tabManager, &TabManager::prevTab);

  onTabManagerEditorChanged(activeEditor);
  QObject::connect(editorDock, &Dock::visibilityChanged, this,
                   &MainWindow::onEditorDockVisibilityChanged);
}

/**
  Set up resources related to the Customizer dock widget
 */
void MainWindow::setupCustomizer()
{
  QObject::connect(parameterDock, &Dock::visibilityChanged, this,
                   &MainWindow::onParametersDockVisibilityChanged);
}

/**
  Set up resources related to the Animate dock widget
 */
void MainWindow::setupAnimate()
{
  this->animateWidget->setMainWindow(this);
  QObject::connect(animateDock, &Dock::visibilityChanged, this,
                   &MainWindow::onAnimateDockVisibilityChanged);
}

/**
  Set up resources related to the Font List  dock widget
 */
void MainWindow::setupFontList()
{
  QObject::connect(fontListDock, &Dock::visibilityChanged, this,
                   &MainWindow::onFontListDockVisibilityChanged);
}

/**
  Set up resources related to the Color List  dock widget
 */
void MainWindow::setupColorList()
{
  QObject::connect(colorListDock, &Dock::visibilityChanged, this,
                   &MainWindow::onColorListDockVisibilityChanged);
  QObject::connect(colorListWidget, &ColorList::colorSelected, this,
                   &MainWindow::onColorListColorSelected);
}

/**
  Set up resources related to the Viewport Control dock widget
 */
void MainWindow::setupViewportControl()
{
  this->viewportControlWidget->setMainWindow(this);
  QObject::connect(viewportControlDock, &Dock::visibilityChanged, this,
                   &MainWindow::onViewportControlDockVisibilityChanged);
}

/**
  Setup AIDock
 */
void MainWindow::setupAIDock()
{
  this->aiDock = new AIDock(this);
  addDockWidget(Qt::RightDockWidgetArea, this->aiDock);
  this->aiDock->hide();

  QObject::connect(this->aiDock, &Dock::visibilityChanged, this, &MainWindow::onAIDockVisibilityChanged);
}

/**
  Set up resources related to the 3d View
 */
void MainWindow::setup3DView()
{
  this->qglview->statusLabel = new QLabel(this);
  this->qglview->statusLabel->setMinimumWidth(100);
  statusBar()->addWidget(this->qglview->statusLabel);

  const QSettingsCached settings;
  this->qglview->setMouseCentricZoom(Settings::Settings::mouseCentricZoom.value());
  this->setAllMouseViewActions();
  this->meas.setView(qglview);
  resetMeasurementsState(false, "Render (not preview) to enable measurements");

  // Initial Color Scheme
  const QString cs = GlobalPreferences::inst()->getValue("3dview/colorscheme").toString();
  this->setColorScheme(cs);

  // Initialize View Mode
  // Default to ThrownTogether as OpenCSG support is not known until initializeGL()
  // runs (after show()). The initialized() signal will trigger an update to
  // Preview mode if supported.
  viewModeThrownTogether();

  loadViewSettings();
  loadDesignSettings();

  connect(this->qglview, &QGLView::cameraChanged, animateWidget, &Animate::cameraChanged);
  connect(this->qglview, &QGLView::cameraChanged, viewportControlWidget,
          &ViewportControl::cameraChanged);
  connect(this->qglview, &QGLView::resized, viewportControlWidget, &ViewportControl::viewResized);
  connect(this->qglview, &QGLView::doRightClick, this, &MainWindow::rightClick);
  connect(this->qglview, &QGLView::doLeftClick, this, &MainWindow::leftClick);
  connect(this->qglview, &QGLView::toolTipShow, this, &MainWindow::toolTipShow);
  connect(this->qglview, &QGLView::dragPoint, this, &MainWindow::dragPoint);
  connect(this->qglview, &QGLView::dragPointEnd, this, &MainWindow::dragPointEnd);
  dragTimer = new QTimer(this);
  dragTimer->setSingleShot(true);
  connect(dragTimer, &QTimer::timeout, this, &MainWindow::dragProcess);
  connect(this->qglview, &QGLView::initialized, this, &MainWindow::updateViewModeAfterGLInit);
}

/**
FIXME(kintel): Is this the right place for this?
 */
void MainWindow::setupInput()
{
  InputDriverManager::instance()->registerActions(this->menuBar()->actions(), "", "");
  InputDriverManager::instance()->registerActions(this->animateWidget->actions(), "animation",
                                                  "animate");
}

/**
 Set up glocal Dock widget handling.
 */
void MainWindow::setupDocks()
{
  setCorner(Qt::TopLeftCorner, Qt::LeftDockWidgetArea);
  setCorner(Qt::TopRightCorner, Qt::RightDockWidgetArea);
  setCorner(Qt::BottomLeftCorner, Qt::LeftDockWidgetArea);
  setCorner(Qt::BottomRightCorner, Qt::RightDockWidgetArea);

  // clang-format off
  docks = {
    {editorDock, _("&Editor")},
    {consoleDock, _("&Console")},
    {parameterDock, _("C&ustomizer")},
    {errorLogDock, _("Error &Log")},
    {animateDock, _("&Animate")},
    {fontListDock, _("&Font List")},
    {colorListDock, _("C&olor List")},
    {viewportControlDock, _("&Viewport Control")},
    {aiDock,_("&AI Chat")}
  };
  // clang-format off

  // Connect the menu "Windows/Navigation" to slot that process it by opening in a pop menu
  // the navigationMenu.
  connect(windowActionJumpTo, &QAction::triggered, this, &MainWindow::onNavigationOpenContextMenu);

  // Create the popup menu to navigate between the docks by keyboard.
  navigationMenu = new QMenu();

  // Create the docks, connect corresponding action and install menu entries
  for (auto& [dock, title] : docks) {
    dock->setName(title);
    dock->setFocusPolicy(Qt::FocusPolicy::StrongFocus);

    // It is neede to have the event filter installed in each dock so that the events are
    // correctly processed when the dock are floating (is in a different window that the mainwindow)
    dock->installEventFilter(this);

    // Get the toggle action from Qt and set an objectName for DBus accessibility
    QAction *toggleAction = dock->toggleViewAction();
    QString baseName = getDockBaseName(title);
    toggleAction->setObjectName("windowActionToggle" + baseName);
    menuWindow->addAction(toggleAction);

    auto dockAction = navigationMenu->addAction(title);
    dockAction->setProperty("id", QVariant::fromValue(dock));
    connect(dockAction, &QAction::triggered, this, &MainWindow::onNavigationTriggerContextMenuEntry);
    connect(dockAction, &QAction::hovered, this, &MainWindow::onNavigationHoveredContextMenuEntry);
  }

  connect(navigationMenu, &QMenu::aboutToHide, this, &MainWindow::onNavigationCloseContextMenu);
  connect(menuWindow, &QMenu::aboutToHide, this, &MainWindow::onNavigationCloseContextMenu);
  windowActionJumpTo->setMenu(navigationMenu);
}

/**
  Connect menus and other actions.
 */
void MainWindow::setupMenusAndActions()
{
  this->exportFormatMapper = new QSignalMapper(this);
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
  connect(this->exportFormatMapper, &QSignalMapper::mappedInt, this,
          &MainWindow::actionExportFileFormat);
#else
  connect(this->exportFormatMapper, static_cast<void (QSignalMapper::*)(int)>(&QSignalMapper::mapped),
          this, &MainWindow::actionExportFileFormat);
#endif
 ((QApplication *) qapp_global)->installEventFilter(this);
  frameCompileResult->hide();
  this->labelCompileResultMessage->setOpenExternalLinks(false);
  connect(this->labelCompileResultMessage, &QLabel::linkActivated, this, &MainWindow::showLink);

  // actions not included in menu
  this->addAction(editActionInsertTemplate);
  this->addAction(editActionFoldAll);

  //
  // File menu
  //


  // Recent files
  updateRecentFileActions();

  show_examples();
#ifndef __APPLE__
  auto shortcuts = this->fileActionReload->shortcuts();
  shortcuts.push_back(QKeySequence(Qt::Key_F3));
  this->fileActionReload->setShortcuts(shortcuts);
#endif


#ifndef __APPLE__
  shortcuts = this->fileActionSave->shortcuts();
  this->fileActionSave->setShortcuts(shortcuts);
#endif


  connect(this->fileActionCloseWindow, &QAction::triggered, this, &MainWindow::close);
  connect(this->fileActionQuit, &QAction::triggered, this, &MainWindow::quitApplication,
          Qt::QueuedConnection);

#ifdef ENABLE_PYTHON
#else
  this->menuPython->menuAction()->setVisible(false);
#endif

  //
  // Edit menu
  //
  // Edit->Find
#ifdef Q_OS_WIN
  this->editActionFindAndReplace->setShortcut(QKeySequence("Ctrl+Shift+F"));
#endif

  //
  // Design menu
  //
  measurementGroup = new QActionGroup(this);
  measurementGroup->addAction(designActionMeasureDist);
  measurementGroup->addAction(designActionMeasureAngle);
  connect(this->measurementGroup, &QActionGroup::triggered, this, &MainWindow::handleMeasurementClicked);
  connect(this->designActionFindHandle, &QAction::triggered, this, &MainWindow::findHandleClicked);

  exportMap[FileFormat::BINARY_STL] = this->fileActionExportBinarySTL;
  exportMap[FileFormat::ASCII_STL] = this->fileActionExportAsciiSTL;
  exportMap[FileFormat::_3MF] = this->fileActionExport3MF;
  exportMap[FileFormat::OBJ] = this->fileActionExportOBJ;
  exportMap[FileFormat::OFF] = this->fileActionExportOFF;
  exportMap[FileFormat::WRL] = this->fileActionExportWRL;
  exportMap[FileFormat::POV] = this->fileActionExportPOV;
  exportMap[FileFormat::PS] = this->fileActionExportFoldable;
  exportMap[FileFormat::STEP] = this->fileActionExportSTP;
  exportMap[FileFormat::GCODE] = this->fileActionExportGCode;
  exportMap[FileFormat::DXF] = this->fileActionExportDXF;
  exportMap[FileFormat::SVG] = this->fileActionExportSVG;
  exportMap[FileFormat::PDF] = this->fileActionExportPDF;
  exportMap[FileFormat::CSG] = this->fileActionExportCSG;
  exportMap[FileFormat::PNG] = this->fileActionExportImage;

  for (auto& [format, action] : exportMap) {
    connect(action, &QAction::triggered, this->exportFormatMapper, QOverload<>::of(&QSignalMapper::map));
    this->exportFormatMapper->setMapping(action, int(format));
  }

#ifndef ENABLE_LIB3MF
  this->fileActionExport3MF->setVisible(false);
#endif

  //
  // View menu
  //
  previewModeGroup = new QActionGroup(this);
  previewModeGroup->setExclusive(true);
  previewModeGroup->addAction(this->viewActionPreview);
  previewModeGroup->addAction(this->viewActionThrownTogether);
  if (this->qglview->hasOpenCSGSupport()) {
    this->viewActionPreview->setChecked(true);
  } else {
    this->viewActionThrownTogether->setChecked(true);
  }

  viewActionProjectionGroup = new QActionGroup(this);
  viewActionProjectionGroup->setExclusive(true);
  viewActionProjectionGroup->addAction(this->viewActionPerspective);
  viewActionProjectionGroup->addAction(this->viewActionOrthogonal);


  connect(this->viewActionZoomIn, &QAction::triggered, qglview, &QGLView::ZoomIn);
  connect(this->viewActionZoomOut, &QAction::triggered, qglview, &QGLView::ZoomOut);

  //
  // Help menu
  //

  // Checks if the Documentation has been downloaded and hides the Action otherwise
  if (!UIUtils::hasOfflineUserManual()) {
    this->helpActionOfflineManual->setVisible(false);
  }
  if (!UIUtils::hasOfflineCheatSheet()) {
    this->helpActionOfflineCheatSheet->setVisible(false);
  }
#ifdef OPENSCAD_UPDATER
  this->menuBar()->addMenu(AutoUpdater::updater()->updateMenu);
#endif

  connect(this->findTypeComboBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          &MainWindow::actionSelectFind);
  connect(this->findInputField, &QWordSearchField::textChanged, this, &MainWindow::findString);
  connect(this->findInputField, &QWordSearchField::textChanged, this,
          [] { TabManager::bumpSessionDirtyGeneration(); });
  connect(this->replaceInputField, &QLineEdit::textChanged, this,
          [] { TabManager::bumpSessionDirtyGeneration(); });
  connect(this->findInputField, &QWordSearchField::returnPressed, this->findNextButton,
          [this] { this->findNextButton->animateClick(); });
  find_panel->installEventFilter(this);
  if (QApplication::clipboard()->supportsFindBuffer()) {
    connect(this->findInputField, &QWordSearchField::textChanged, this, &MainWindow::updateFindBuffer);
    connect(QApplication::clipboard(), &QClipboard::findBufferChanged, this,
            &MainWindow::findBufferChanged);
    // With Qt 4.8.6, there seems to be a bug that often gives an incorrect findbuffer content when
    // the app receives focus for the first time
    this->findInputField->setText(QApplication::clipboard()->text(QClipboard::FindBuffer));
  }

  this->findPrevButton->setDefaultAction(editActionFindPrevious);
  this->findNextButton->setDefaultAction(editActionFindNext);
  connect(this->findDoneButton, &QPushButton::clicked, this, &MainWindow::hideFind);
  connect(this->replaceButton, &QPushButton::clicked, this, &MainWindow::replace);
  connect(this->replaceAllButton, &QPushButton::clicked, this, &MainWindow::replaceAll);
  connect(this->replaceInputField, &QLineEdit::returnPressed, this->replaceButton,
          [this] { this->replaceButton->animateClick(); });
  addKeyboardShortCut(this->viewerToolBar->actions());
  addKeyboardShortCut(this->editortoolbar->actions());

  // connect the signal of next/prev windowAction and the dedicated slot
  // hovering is connected to rubberband activation while triggering is for actual
  // activation of the corresponding dock.
  const std::vector<QAction *> actions = {windowActionNextWindow, windowActionPreviousWindow};
  for (auto& action : actions) {
    connect(action, &QAction::hovered, this, &MainWindow::onWindowActionNextPrevHovered);
    connect(action, &QAction::triggered, this, &MainWindow::onWindowActionNextPrevTriggered);
  }

  // Adds shortcut for the prev/next window switching
  shortcutNextWindow = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_K), this);
  QObject::connect(shortcutNextWindow, &QShortcut::activated, this,
                   &MainWindow::onWindowShortcutNextPrevActivated);
  shortcutPreviousWindow = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_H), this);
  QObject::connect(shortcutPreviousWindow, &QShortcut::activated, this,
                   &MainWindow::onWindowShortcutNextPrevActivated);

  updateExportMenuText();
  updateExportActions();
}

/**
   Restore the top-level window geometry from serialized geometry data.
   Used for both settings-based and session-based window restore.
 */
void MainWindow::applySessionWindowGeometry(const QByteArray& geometry)
{
  if (geometry.isEmpty()) {
    return;
  }

  restoreGeometry(geometry);
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
  // Workaround for a Qt bug (possible QTBUG-46620, but it's still there in Qt-6.5.3)
  // Blindly restoring a maximized window to a different screen resolution causes a crash
  // on the next move/resize operation on macOS:
  // https://github.com/openscad/openscad/issues/5486
  if (isMaximized()) {
    setGeometry(screen()->availableGeometry());
  }
#endif
  viewActionFullScreen->setChecked(isFullScreen());
}

void MainWindow::persistWindowGeometry()
{
  QSettingsCached settings;
  if (Settings::Settings::sessionManagementEnabled.value()) {
    settings.remove("window/geometry");
    return;
  }
  settings.setValue("window/geometry", saveGeometry());
}

void MainWindow::restoreWindowState()
{
  const QSettingsCached settings;
  const auto windowState = settings.value("window/state", QByteArray()).toByteArray();
  clearCurrentOutput();
  UIUtils::dumpSaveState(windowState);
  setCurrentOutput();
  if (!Settings::Settings::sessionManagementEnabled.value()) {
    applySessionWindowGeometry(settings.value("window/geometry", QByteArray()).toByteArray());
  }
  restoreState(windowState);

  if (windowState.size() == 0) {
    /*
     * This triggers only in case the configuration file has no
     * window state information (or no configuration file at all).
     * When this happens, the editor would default to a very ugly
     * width due to the dock widget layout. This overwrites the
     * value reported via sizeHint() to a width a bit smaller than
     * half the main window size (either the one loaded from the
     * configuration or the default value of 800).
     * The height is only a dummy value which will be essentially
     * ignored by the layouting as the editor is set to expand to
     * fill the available space.
     */
    activeEditor->setInitialSizeHint(QSize((5 * this->width() / 11), 100));
    tabifyDockWidget(consoleDock, errorLogDock);
    tabifyDockWidget(errorLogDock, fontListDock);
    tabifyDockWidget(fontListDock, colorListDock);
    tabifyDockWidget(colorListDock, animateDock);
    tabifyDockWidget(animateDock, viewportControlDock);
    tabifyDockWidget(parameterDock, aiDock);
    parameterDock->hide();
    aiDock->hide();
    errorLogDock->hide();
    fontListDock->hide();
    colorListDock->hide();
    animateDock->hide();
    viewportControlDock->hide();
    consoleDock->show();
    consoleDock->raise();
  } else {
#ifdef Q_OS_WIN
    // Try moving the main window into the display range, this
    // can occur when closing OpenSCAD on a second monitor which
    // is not available at the time the application is started
    // again.
    // On Windows that causes the main window to open in a not
    // easily reachable place.
    auto primaryScreen = QApplication::primaryScreen();
    auto desktopRect = primaryScreen->availableGeometry().adjusted(250, 150, -250, -150).normalized();
    auto windowRect = frameGeometry();
    if (!desktopRect.intersects(windowRect)) {
      windowRect.moveCenter(desktopRect.center());
      windowRect = windowRect.intersected(desktopRect);
      move(windowRect.topLeft());
      resize(windowRect.size());
    }
#endif  // ifdef Q_OS_WIN
  }

  if (!Settings::Settings::sessionManagementEnabled.value()) {
    viewActionFullScreen->setChecked(isFullScreen());
  }
}

void MainWindow::handleDeferredCliMissingFile()
{
  const QString path = deferredCliMissingFile;
  deferredCliMissingFile.clear();

  if (!TabManager::confirmCreateMissingDesignFile(this, path)) {
    tabManager->getTabContent()->show();
    activeEditor->setFocus();
    return;
  }

  tabManager->prepareEditorBufferForNewDesignFile(activeEditor, path);

  if (!tabManager->save(activeEditor, path)) {
    tabManager->getTabContent()->show();
    activeEditor->setFocus();
    return;
  }

  activeEditor->resetLanguageDetection();
  onLanguageActiveChanged(activeEditor->language);
  tabManager->updateTabIcon(activeEditor);
  const auto [fname, fpath] = tabManager->getEditorTabNameWithModifier(activeEditor);
  tabManager->setEditorTabName(fname, fpath, activeEditor);
  tabManager->getTabContent()->show();
  onTabManagerEditorChanged(activeEditor);
  onTabManagerEditorContentReloaded(activeEditor);
  activeEditor->setFocus();
}

void MainWindow::openRemainingFiles(const QStringList& filenames)
{
  if (!deferredCliMissingFile.isEmpty()) {
    handleDeferredCliMissingFile();
  }

  for (int i = 1; i < filenames.size(); ++i) tabManager->createTab(filenames[i]);
  if (filenames.size() == 1 && filenames[0].startsWith(QStringLiteral(":session:"))) {
    int windowIndex = 0;
    const QString token = filenames[0];
    if (token != QStringLiteral(":session:")) {
      QString trimmed = token;
      if (trimmed.endsWith(QStringLiteral(":"))) trimmed.chop(1);
      const QString indexStr = trimmed.mid(QStringLiteral(":session:").size());
      bool ok = false;
      const int parsedIndex = indexStr.toInt(&ok);
      if (ok) windowIndex = parsedIndex;
    }
    tabManager->restoreSession(TabManager::getSessionFilePath(), windowIndex);
    // After restore, populate the customizer via a single dry-run parse.
    // We use QTimer::singleShot(0) to defer until after the event loop has
    // processed the compile triggered by tabSwitched()->onTabManagerEditorChanged(),
    // avoiding a re-entrant initPython() call while the CSG worker holds the GIL.
    // If auto-reload is on, parseTopLevelDocument() was already called synchronously
    // inside compile(), so GuiLocker will be locked (CSG thread running) and we skip.
    // If auto-reload is off, no compile runs, GuiLocker is free, and the dry-run
    // populates the customizer once.
    QTimer::singleShot(0, this, [this]() {
      if (activeEditor && !GuiLocker::isLocked()) {
        try {
          auto guard = scopedSetCurrentOutput();
          parseTopLevelDocument(true);
        } catch (const HardWarningException&) {
          exceptionCleanup();
        } catch (const std::exception& ex) {
          UnknownExceptionCleanup(ex.what());
        } catch (...) {
          UnknownExceptionCleanup();
        }
      }
    });
  }

  activeEditor->setFocus();
}

void MainWindow::changeEvent(QEvent *event)
{
  if (event->type() == QEvent::WindowStateChange) {
    viewActionFullScreen->blockSignals(true);
    viewActionFullScreen->setChecked(isFullScreen());
    viewActionFullScreen->blockSignals(false);
  }
  QMainWindow::changeEvent(event);
}

void MainWindow::updateBackend3DLabel()
{
  RenderBackend3D backend = RenderSettings::inst()->backend3D;

  if (backend == DEFAULT_RENDERING_BACKEND_3D) {
    backend3DLabel.hide();
  } else {
    backend3DLabel.setText(QString::fromStdString(renderBackend3DToString(backend)));
    backend3DLabel.show();
  }
}
