#include "gui/TabManager.h"

#include <QApplication>
#include <QStringBuilder>
#include <string>
#include <tuple>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QKeyCombination>
#endif
#include <Qsci/qscicommand.h>
#include <Qsci/qscicommandset.h>
#include <glib.h>

#include <QByteArray>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QPoint>
#include <QSaveFile>
#include <QShortcut>
#include <QStringList>
#include <QTabBar>
#include <QTextCodec>
#include <QTextStream>
#include <QWidget>
#include <algorithm>
#include <cassert>
#include <cstddef>
#include <exception>
#include <functional>
#include <memory>

#include "gui/Editor.h"
#include "gui/ImportUtils.h"
#include "gui/MainWindow.h"
#include "gui/Preferences.h"
#include "gui/ScintillaEditor.h"
#include "utils/printutils.h"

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
  connect(tabWidget, &QTabWidget::currentChanged, this, &TabManager::updateFindState);
  connect(tabWidget, &QTabWidget::currentChanged, this, &TabManager::tabSwitched);

  connect(parent->editActionZoomTextIn, &QAction::triggered, this, &TabManager::zoomIn);
  connect(parent->editActionZoomTextOut, &QAction::triggered, this, &TabManager::zoomOut);

  if (filename.isEmpty() || !open(filename, OpenMode::NewTab)) createTab();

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

  auto numberOfOpenTabs = tabWidget->count();
  // Hides all the closing button except the one on the currently focused editor
  for (int idx = 0; idx < numberOfOpenTabs; ++idx) {
    bool isVisible = idx == x && numberOfOpenTabs > 1;
    setTabsCloseButtonVisibility(idx, isVisible);
  }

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
  if (!canCloseTabs()) return;
  if (!maybeSave(x)) return;

  auto *closingEditor = qobject_cast<EditorInterface *>(tabWidget->widget(x));
  assert(closingEditor != nullptr);

  emit editorAboutToClose(closingEditor);

  editorList.remove(closingEditor);
  tabWidget->removeTab(x);
  emit tabCountChanged(editorList.size());

  delete closingEditor->parameterWidget;
  delete closingEditor;
}

void TabManager::closeCurrentTab()
{
  assert(tabWidget != nullptr);

  /* Close tab or close the current window if only one tab is open. */
  if (tabWidget->count() > 1) this->closeTabRequested(tabWidget->currentIndex());
  else parent->close();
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

void TabManager::actionNew()
{
  if (!parent->editorDock->isVisible())
    parent->editorDock->setVisible(true);  // if editor hidden, make it visible
  createTab();
}

static bool isRegularFile(const QFileInfo& info)
{
  if (info.isFile()) return true;
  LOG(message_group::UI_Error, "Cannot open '%1$s': not a regular file.", info.filePath().toStdString());
  return false;
}

static bool decodeEditorText(const QByteArray& bytes, QString& text)
{
  // Retain QTextStream's UTF-16/32 BOM detection without replacing malformed input.
  const auto *codec = QTextCodec::codecForUtfText(bytes, nullptr);
  if (codec && codec->name() != "UTF-8") {
    gsize size = 0;
    std::unique_ptr<char, decltype(&g_free)> utf8(
      g_convert(bytes.constData(), bytes.size(), "UTF-8", codec->name().constData(), nullptr, &size,
                nullptr),
      g_free);
    if (!utf8 || !g_utf8_validate(utf8.get(), size, nullptr)) return false;
    text = QString::fromUtf8(utf8.get(), size);
  } else {
    if (!g_utf8_validate(bytes.constData(), bytes.size(), nullptr)) return false;
    text = QString::fromUtf8(bytes);
  }

  // Binary files can contain only valid UTF-8, including control characters.
  return std::none_of(text.cbegin(), text.cend(), [](QChar ch) {
    return ch.category() == QChar::Other_Control && ch != '\t' && ch != '\r' && ch != '\n';
  });
}

static bool readEditorFile(const QString& filename, QString& text)
{
  QFile file(filename);
  if (!file.open(QIODevice::ReadOnly)) {
    LOG("Failed to open file %1$s: %2$s", filename.toStdString(), file.errorString().toStdString());
    return false;
  }
  const auto bytes = file.readAll();
  if (file.error() != QFile::NoError) {
    LOG("Failed to read file %1$s: %2$s", filename.toStdString(), file.errorString().toStdString());
    return false;
  }
  if (!decodeEditorText(bytes, text)) {
    LOG(message_group::UI_Error, "Cannot open '%1$s': not a valid text file.", filename.toStdString());
    return false;
  }
  // Apply QIODevice::Text newline handling only after validating the original bytes.
  text.remove('\r');
  LOG("Loaded design '%1$s'.", filename.toStdString());
  return true;
}

bool TabManager::open(const QString& filename, OpenMode mode)
{
  if (filename.isEmpty()) return false;
  const QFileInfo info(filename);
  if (!isRegularFile(info)) return false;

  const auto suffix = info.suffix().toLower();
  const auto cmd = Importer::knownFileExtensions.value(suffix);
  if (mode == OpenMode::Drop && !cmd.isEmpty()) {
    editor->insert(cmd.arg(filename));
    return true;
  }

  if (mode != OpenMode::NewTab) {
    for (auto edt : editorList) {
      if (filename == edt->filepath) {
        tabWidget->setCurrentWidget(edt);
        return true;
      }
    }
  }

  // Drops have historically accepted text files with unlisted extensions.
  if (mode != OpenMode::Drop && !Importer::knownFileExtensions.contains(suffix)) return false;

  QString text;
  QString path;
  if (cmd.isEmpty()) {
    path = info.absoluteFilePath();
    if (!readEditorFile(path, text)) return false;
  } else {
    text = cmd.arg(filename);
  }

  if (mode == OpenMode::NewTab || !editor->filepath.isEmpty() || editor->isContentModified() ||
      editor->parameterWidget->isModified()) {
    createTab(path, text);
  } else {
    setTabContent(path, text);
  }
  return true;
}

void TabManager::createTab(const QString& filename, const QString& text)
{
  assert(parent != nullptr);

  auto scintillaEditor = new ScintillaEditor(tabWidget);
  editor = scintillaEditor;
  parent->activeEditor = editor;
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
  connect(editor, &EditorInterface::contentsChanged, parent, &MainWindow::editorContentChanged);
  connect(editor, &EditorInterface::contentsChanged, this, &TabManager::setContentRenderState);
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

  // Fill the editor with the content of the file
  if (!filename.isEmpty() || !text.isEmpty()) setTabContent(filename, text);
  editorList.insert(editor);

  // Get the name of the tab in editor
  auto [fname, fpath] = getEditorTabNameWithModifier(editor);
  tabWidget->addTab(editor, fname);
  if (tabWidget->currentWidget() != editor) {
    tabWidget->setCurrentWidget(editor);
  }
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

void TabManager::updateFindState()
{
  if (editor->findState == TabManager::FIND_REPLACE_VISIBLE) parent->showFind(true);
  else if (editor->findState == TabManager::FIND_VISIBLE) parent->showFind(false);
  else parent->hideFind();
}

void TabManager::onTabModified(EditorInterface *edt)
{
  // Get the name of the editor and its filepath with the status modifier
  auto [fname, fpath] = getEditorTabNameWithModifier(edt);

  // and set the tab bar widget.
  setEditorTabName(fname, fpath, edt);
}

void TabManager::setTabContent(const QString& filename, const QString& text)
{
  editor->filepath = filename;
  if (!filename.isEmpty()) {
    editor->parameterWidget->readFile(filename);
    parent->updateRecentFiles(filename);
  }
  editor->setPlainText(text);
  parent->fileChangedOnDisk();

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
    fname = "Untitled.scad";
    fpath = "Untitled.scad";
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

bool TabManager::refreshDocument()
{
  if (editor->filepath.isEmpty() || !isRegularFile(QFileInfo(editor->filepath))) return false;
  QString text;
  if (!readEditorFile(editor->filepath, text)) return false;
  if (editor->toPlainText() != text) {
    editor->setPlainText(text);
    setContentRenderState();  // since last render
  }
  parent->fileChangedOnDisk();
  return true;
}

bool TabManager::maybeSave(int x)
{
  auto *edt = (EditorInterface *)tabWidget->widget(x);
  if (edt->isContentModified() || edt->parameterWidget->isModified()) {
    QMessageBox box(parent);
    box.setText(_("The document has been modified."));
    box.setInformativeText(_("Do you want to save your changes?"));
    box.setStandardButtons(QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    box.setDefaultButton(QMessageBox::Save);
    box.setIcon(QMessageBox::Warning);
    box.setWindowModality(Qt::ApplicationModal);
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
  foreach (EditorInterface *edt, editorList) {
    if (!(edt->isContentModified() || edt->parameterWidget->isModified())) continue;

    QMessageBox box(parent);
    box.setText(_("Some tabs have unsaved changes."));
    box.setInformativeText(_("Do you want to save all your changes?"));
    box.setStandardButtons(QMessageBox::SaveAll | QMessageBox::Discard | QMessageBox::Cancel);
    box.setDefaultButton(QMessageBox::SaveAll);
    box.setIcon(QMessageBox::Warning);
    box.setWindowModality(Qt::ApplicationModal);
#ifdef Q_OS_MACOS
    // Cmd-D is the standard shortcut for this button on Mac
    box.button(QMessageBox::Discard)->setShortcut(QKeySequence("Ctrl+D"));
    box.button(QMessageBox::Discard)->setShortcutEnabled(true);
#endif
    auto ret = (QMessageBox::StandardButton)box.exec();

    if (ret == QMessageBox::Cancel) {
      return false;
    } else if (ret == QMessageBox::Discard) {
      return true;
    } else if (ret == QMessageBox::SaveAll) {
      return saveAll();
    }
  }
  return true;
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
  auto guard = parent->scopedSetCurrentOutput();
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
  } else {
    saveError(file, _("Error saving design"), path);
  }
  return saveOk;
}

bool TabManager::saveAs(EditorInterface *edt)
{
  assert(edt != nullptr);

  const auto dir = edt->filepath.isEmpty() ? _("Untitled.scad") : edt->filepath;
  auto filename =
    QFileDialog::getSaveFileName(parent, _("Save File"), dir, _("OpenSCAD Designs (*.scad)"));
  if (filename.isEmpty()) {
    return false;
  }

  auto guard = parent->scopedSetCurrentOutput();

  if (QFileInfo(filename).suffix().isEmpty()) {
    filename.append(".scad");

    // Manual overwrite check since Qt doesn't do it, when using the
    // defaultSuffix property
    const QFileInfo info(filename);
    if (info.exists()) {
      const auto text =
        QString(_("%1 already exists.\nDo you want to replace it?")).arg(info.fileName());
      if (QMessageBox::warning(parent, parent->windowTitle(), text, QMessageBox::Yes | QMessageBox::No,
                               QMessageBox::No) != QMessageBox::Yes) {
        return false;
      }
    }
  }

  return saveAs(edt, filename);
}

bool TabManager::saveAs(EditorInterface *edt, const QString& filepath)
{
  bool saveOk = save(edt, filepath);
  if (saveOk) {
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

  QDir dir(_("Untitled.scad"));

  if (!path.isEmpty()) {
    QFileInfo info(path);
    QString filecopy(info.absolutePath() % "/" % info.baseName() % "_copy.scad");
    dir.setPath(filecopy);
  }

  QFileDialog saveCopyDialog;
  saveCopyDialog.setAcceptMode(QFileDialog::AcceptSave);  // Set the dialog to "Save" mode.
  saveCopyDialog.setWindowTitle("Save A Copy");
  saveCopyDialog.setNameFilter("OpenSCAD Designs (*.scad)");
  saveCopyDialog.setDefaultSuffix("scad");
  saveCopyDialog.setViewMode(QFileDialog::List);
  saveCopyDialog.setDirectory(dir);

  if (saveCopyDialog.exec() != QDialog::Accepted) return false;

  auto guard = parent->scopedSetCurrentOutput();

  QStringList selectedFiles = saveCopyDialog.selectedFiles();
  if (selectedFiles.isEmpty()) return false;

  QString savefile = selectedFiles.first();

  if (savefile.isEmpty()) return false;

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
