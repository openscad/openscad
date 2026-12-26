#include "TestMainWindow.h"

#include <QAction>
#include <QApplication>
#include <QByteArray>
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QLineEdit>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include "gui/ColorLabel.h"
#include "gui/ColorList.h"
#include "gui/ImportUtils.h"
#include "gui/QSettingsCached.h"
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

void TestMainWindow::rejectInvalidDrop_data()
{
  QTest::addColumn<QString>("name");
  QTest::addColumn<QByteArray>("contents");
  QTest::newRow("directory") << QString("donutTests.scad") << QByteArray();
  QTest::newRow("import directory") << QString("model.stl") << QByteArray();
  // Empty ZIP archive, including its end-of-central-directory record.
  QTest::newRow("archive") << QString("donutTests.scad.zip")
                           << QByteArray::fromHex("504b0506000000000000000000000000000000000000");
  QTest::newRow("truncated UTF-8") << QString("invalid.scad") << QByteArray::fromHex("2f2fe282");
  QTest::newRow("interrupted UTF-8") << QString("invalid.scad") << QByteArray::fromHex("c30da9");
  QTest::newRow("binary controls") << QString("binary.bin") << QByteArray::fromHex("504b0304");
  QTest::newRow("truncated UTF-16") << QString("invalid.scad") << QByteArray::fromHex("fffe2f");
  QTest::newRow("unpaired surrogate") << QString("invalid.scad") << QByteArray::fromHex("fffe00d8");
  QTest::newRow("invalid UTF-32") << QString("invalid.scad") << QByteArray::fromHex("0000feff00110000");
}

void TestMainWindow::rejectInvalidDrop()
{
  QFETCH(QString, name);
  QFETCH(QByteArray, contents);
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const auto path = dir.filePath(name);
  if (contents.isEmpty()) {
    QVERIFY(QDir().mkdir(path));
  } else {
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(contents), contents.size());
  }

  auto *editor = static_cast<ScintillaEditor *>(window->activeEditor);
  const auto count = window->tabManager->count();
  const auto text = editor->toPlainText();
  const auto filename = editor->filepath;
  QSettingsCached settings;
  const auto recent = settings.value("recentFileList");
  window->console->clear();
  emit editor->uriDropped(QUrl::fromLocalFile(path));
  QCOMPARE(window->tabManager->count(), count);
  QCOMPARE(window->activeEditor, editor);
  QCOMPARE(editor->filepath, filename);
  QCOMPARE(editor->toPlainText(), text);
  QCOMPARE(settings.value("recentFileList"), recent);
  QVERIFY(!Importer::knownFileExtensions.contains("zip"));
  window->console->update();
  QVERIFY(window->console->toPlainText().contains(path));
}

void TestMainWindow::dropBinaryImport()
{
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QFile file(dir.filePath("mesh.STL"));
  QVERIFY(file.open(QIODevice::WriteOnly));
  QVERIFY(file.putChar('\xff'));
  file.close();

  window->tabManager->actionNew();
  auto *editor = static_cast<ScintillaEditor *>(window->activeEditor);
  emit editor->uriDropped(QUrl::fromLocalFile(file.fileName()));
  QCOMPARE(editor->toPlainText(), QString("import(\"%1\");\n").arg(file.fileName()));
  editor->setContentModified(false);
  window->tabManager->closeCurrentTab();
}

void TestMainWindow::rejectInvalidReload_data()
{
  QTest::addColumn<QByteArray>("contents");
  // The same comment with a byte-order mark, tab, accented character and CRLF.
  QTest::newRow("UTF-8") << QByteArray::fromHex("efbbbf2f2f09c3a90d0a");
  QTest::newRow("UTF-16LE") << QByteArray::fromHex("fffe2f002f000900e9000d000a00");
  QTest::newRow("UTF-16BE") << QByteArray::fromHex("feff002f002f000900e9000d000a");
  QTest::newRow("UTF-32LE") << QByteArray::fromHex(
    "fffe00002f0000002f00000009000000e90000000d0000000a000000");
  QTest::newRow("UTF-32BE") << QByteArray::fromHex(
    "0000feff0000002f0000002f00000009000000e90000000d0000000a");
}

void TestMainWindow::rejectInvalidReload()
{
  QFETCH(QByteArray, contents);
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QFile file(dir.filePath("reload.scad"));
  QVERIFY(file.open(QIODevice::WriteOnly));
  QCOMPARE(file.write(contents), contents.size());
  file.close();

  QVERIFY(window->tabManager->open(file.fileName()));
  const auto text = QString::fromUtf8("//\t\xc3\xa9\n");
  QCOMPARE(window->activeEditor->toPlainText(), text);
  QVERIFY(file.open(QIODevice::WriteOnly));
  QVERIFY(file.putChar('\xff'));
  file.close();
  QVERIFY(!window->tabManager->refreshDocument());
  QCOMPARE(window->activeEditor->toPlainText(), text);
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
