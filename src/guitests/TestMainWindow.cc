#include "TestMainWindow.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QLineEdit>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <Qsci/qsciscintilla.h>

#include "gui/ColorLabel.h"
#include "gui/ColorList.h"
#include "gui/OpenSCADApp.h"
#include "gui/ScintillaEditor.h"
#include "platform/PlatformUtils.h"
#include "utils/printutils.h"

void TestMainWindow::checkOpenTabPropagateToWindow()
{
  restoreWindowInitialState();

  QString filename = fixturePath("basic-ux/empty.scad");

  // When we open a new file,
  window->tabManager->open(filename);

  // The window title must also have the name of open file
  QCOMPARE(window->windowTitle(), QFileInfo(filename).fileName());

  filename = fixturePath("basic-ux/empty2.scad");

  // When we open a new file,
  window->tabManager->open(filename);

  // The window title must also have the name of open file
  QCOMPARE(window->windowTitle(), QFileInfo(filename).fileName());
}

void TestMainWindow::checkSaveToShouldUpdateWindowTitle()
{
  restoreWindowInitialState();

  QString filename = fixturePath("basic-ux/empty.scad");

  // When we open a new file,
  window->tabManager->open(filename);

  window->tabManager->saveAs(window->activeEditor, "test-tmp.scad");

  // The window title must also have the name of open file
  QCOMPARE(window->windowTitle(), "test-tmp.scad");
}

void TestMainWindow::checkFileDropLogsToConsole()
{
  restoreWindowInitialState();

  const QString filename = fixturePath("basic-ux/empty.scad");
  window->console->clear();

  // Dropping a file onto the editor emits uriDropped
  emit static_cast<ScintillaEditor *>(window->activeEditor)->uriDropped(QUrl::fromLocalFile(filename));
  QCOMPARE(window->activeEditor->filepath, filename);

  window->console->update();
  QVERIFY(window->console->toPlainText().contains("Loaded design '" + filename + "'."));

  window->tabManager->closeCurrentTab();
}

void TestMainWindow::checkRequestOpenFileLogsToConsole()
{
  restoreWindowInitialState();

  // Open an empty tab so window->isEmpty() is true for requestOpenFile()
  window->tabManager->actionNew();
  QVERIFY(window->isEmpty());

  const QString filename = fixturePath("basic-ux/empty.scad");
  window->console->clear();

  scadApp->requestOpenFile(filename);
  QCOMPARE(window->activeEditor->filepath, filename);

  window->console->update();
  QVERIFY(window->console->toPlainText().contains("Loaded design '" + filename + "'."));

  window->tabManager->closeCurrentTab();
  window->tabManager->closeCurrentTab();
}

void TestMainWindow::checkTabManagerLogsToConsole()
{
  restoreWindowInitialState();

  const QString filename = fixturePath("basic-ux/empty.scad");
  window->console->clear();

  // TabManager::open() without an outer scopedSetCurrentOutput()
  window->tabManager->open(filename);
  window->console->update();
  QVERIFY(window->console->toPlainText().contains("Loaded design '" + filename + "'."));

  // TabManager::refreshDocument() without an outer guard
  window->console->clear();
  QVERIFY(window->tabManager->refreshDocument());
  window->console->update();
  QVERIFY(window->console->toPlainText().contains("Loaded design '" + filename + "'."));

  // TabManager::canCloseTabs() via closeCurrentTab() while locked, without an outer guard
  window->console->clear();
  {
    const GuiLocker lock;
    window->tabManager->closeCurrentTab();
  }
  window->console->update();
  QVERIFY(window->console->toPlainText().contains("Can't close a tab during a preview or render."));

  // TabManager::saveAs(editor, filepath) without an outer guard
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString savePath = dir.filePath("saved.scad");
  window->console->clear();
  QVERIFY(window->tabManager->saveAs(window->activeEditor, savePath));
  window->console->update();
  QVERIFY(window->console->toPlainText().contains("Saved design '" + savePath + "'."));

  window->tabManager->closeCurrentTab();
}

void TestMainWindow::checkNestedScopedOutputRestoresHandler()
{
  restoreWindowInitialState();

  struct Capture {
    int outputCalls = 0;
    int diagnosticCalls = 0;
  } capture;

  const auto onOutput = [](const Message&, void *data) { static_cast<Capture *>(data)->outputCalls++; };
  const auto onDiagnostic = [](const Message&, void *data) {
    static_cast<Capture *>(data)->diagnosticCalls++;
  };

  const ScopedOutputHandler customGuard(
    {.output = onOutput, .diagnostic = onDiagnostic, .userdata = &capture});

  const QString filename = fixturePath("basic-ux/empty.scad");
  window->console->clear();

  {
    auto outerGuard = window->scopedSetCurrentOutput();
    window->tabManager->open(filename);
    {
      const GuiLocker lock;
      window->tabManager->closeCurrentTab();
    }
    LOG("Outer output handler still active.");
  }

  // After outerGuard exits, the previous custom output/diagnostic handlers must be restored.
  LOG(message_group::UI_Warning, "Restored custom handler check.");

  window->console->update();
  const auto text = window->console->toPlainText();
  QVERIFY(text.contains("Loaded design '" + filename + "'."));
  QVERIFY(text.contains("Can't close a tab during a preview or render."));
  QVERIFY(text.contains("Outer output handler still active."));
  QVERIFY(!text.contains("Restored custom handler check."));
  QCOMPARE(capture.outputCalls, 1);
  QCOMPARE(capture.diagnosticCalls, 1);

  window->tabManager->closeCurrentTab();
}

void TestMainWindow::copyColorName_data()
{
  QTest::addColumn<QString>("caption");
  QTest::addColumn<QString>("name");
  QTest::newRow("XKCD") << QString("adobe") << QString("xkcd:adobe");
  QTest::newRow("web") << QString("aliceblue") << QString("aliceblue");
}

void TestMainWindow::copyColorName()
{
  QFETCH(QString, caption);
  QFETCH(QString, name);

  auto *list = window->colorListWidget;
  auto *swatch = list->findChild<ColorLabel *>(caption);
  auto *selectedName = list->findChild<QLineEdit *>("lineEditColorNameSelected");
  auto *copy = list->findChild<QAction *>("actionCopyColorName");
  QVERIFY(swatch && selectedName && copy);

  QTest::mouseClick(swatch, Qt::LeftButton);
  QCOMPARE(swatch->text(), caption);
  QCOMPARE(selectedName->text(), name);
  copy->trigger();
  QCOMPARE(QApplication::clipboard()->text(), name);
}

void TestMainWindow::autoIndentFollowsBlocks()
{
  restoreWindowInitialState();
  window->tabManager->actionNew();
  auto *qsci = static_cast<ScintillaEditor *>(window->activeEditor)->qsci;
  qsci->setAutoIndent(true);
  qsci->setIndentationsUseTabs(false);
  qsci->setIndentationWidth(4);
  qsci->setAutoCompletionSource(QsciScintilla::AcsNone);  // no popup to accept with Return
  qsci->setText("for(a=v) {\n  echo(a);\n    color(c);\n\n}\n");
  // Auto-indentation looks at the styled text, so style it as typing would.
  qsci->SendScintilla(QsciScintillaBase::SCI_COLOURISE, 0, -1);

  // Return after a statement in a block indents one level into the block,
  // not to the (different) indentation of the statement.
  qsci->setCursorPosition(1, 10);
  QTest::keyClick(qsci, Qt::Key_Return);
  QTest::keyClicks(qsci, "a");
  QCOMPARE(qsci->text(2), QString("    a\n"));

  // Return on an empty line does not indent, even after indented lines above it.
  qsci->setCursorPosition(4, 0);
  QTest::keyClick(qsci, Qt::Key_Return);
  QTest::keyClicks(qsci, "b");
  QCOMPARE(qsci->text(), QString("for(a=v) {\n  echo(a);\n    a\n    color(c);\n\nb\n}\n"));

  qsci->setModified(false);
  window->tabManager->closeCurrentTab();
}
