#include "TestMainWindow.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QFontDatabase>
#include <QLineEdit>
#include <QScopeGuard>
#include <QString>
#include <QStringList>
#include <QTest>
#include <QUrl>

#include "gui/ColorLabel.h"
#include "gui/ColorList.h"
#include "gui/Preferences.h"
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

void TestMainWindow::fontStylesFollowFamily()
{
  auto *prefs = GlobalPreferences::inst();
  auto *styles = prefs->consoleFontStyle;
  QSettingsCached settings;
  const auto family = settings.value("advanced/consoleFontFamily");
  const auto style = settings.value("advanced/consoleFontStyle");
  const auto restore = qScopeGuard([&]() {
    if (family.isValid()) settings.setValue("advanced/consoleFontFamily", family);
    else settings.remove("advanced/consoleFontFamily");
    if (style.isValid()) settings.setValue("advanced/consoleFontStyle", style);
    else settings.remove("advanced/consoleFontStyle");
    prefs->updateGUI();
    window->console->setFont(prefs->consoleFont());
  });

  auto *families = prefs->consoleFontChooser;
  bool checkedSingle = false;
  bool checkedMultiple = false;
  for (int i = 0; i < families->count(); ++i) {
    const auto name = families->itemText(i);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    auto available = QFontDatabase::styles(name);
#else
    auto available = QFontDatabase().styles(name);
#endif
    available.removeDuplicates();
    if (available.isEmpty() || (available.size() == 1 ? checkedSingle : checkedMultiple)) continue;
    families->setCurrentIndex(i);
    QCOMPARE(styles->count(), available.size());
    QCOMPARE(styles->isEnabled(), available.size() > 1);
    QVERIFY(available.contains(styles->currentText()));
    if (available.size() == 1) {
      checkedSingle = true;
    } else {
      const auto selected = available.at(styles->currentIndex() == 0 ? 1 : 0);
      styles->setCurrentText(selected);
      QCOMPARE(settings.value("advanced/consoleFontStyle").toString(), selected);
      QCOMPARE(window->console->font().weight(), prefs->consoleFont().weight());
      QCOMPARE(window->console->font().italic(), prefs->consoleFont().italic());
      prefs->updateGUI();
      QCOMPARE(styles->currentText(), selected);
      checkedMultiple = true;
    }
    if (checkedSingle && checkedMultiple) break;
  }
  QVERIFY(checkedSingle || checkedMultiple);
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
