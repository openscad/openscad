#include "TestMainWindow.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QLineEdit>
#include <QString>
#include <QStringList>
#include <QTest>
#include <QUrl>
#include <Qsci/qsciscintilla.h>

#include "gui/ColorLabel.h"
#include "gui/ColorList.h"
#include "gui/ScintillaEditor.h"
#include "platform/PlatformUtils.h"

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
