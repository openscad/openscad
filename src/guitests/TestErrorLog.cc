#include "TestErrorLog.h"

#include <QByteArray>
#include <QString>
#include <QTest>

#include "gui/ErrorLog.h"
#include "gui/qtgettext.h"
#include "utils/printutils.h"

void TestErrorLog::checkFilterWithTranslatedLabels_data()
{
  QTest::addColumn<QByteArray>("language");
  QTest::addColumn<QString>("allLabel");

  QTest::newRow("English") << QByteArray("en") << "All";
  QTest::newRow("German") << QByteArray("de") << "Alles";
}

void TestErrorLog::checkFilterWithTranslatedLabels()
{
  QFETCH(QByteArray, language);
  QFETCH(QString, allLabel);

  const QByteArray previousLanguage = qgetenv("LANGUAGE");
  const auto setLanguage = [](const QByteArray& value) {
    qputenv("LANGUAGE", value);
    textdomain("openscad");  // Drops the translations gettext has cached.
  };

  setLanguage(language);
  ErrorLog errorLog;
  const QString warningLabel = q_("WARNING", nullptr);
  const QString errorLabel = q_("ERROR", nullptr);
  auto *filter = errorLog.errorLogComboBox;
  const auto rowCount = [&errorLog]() { return errorLog.logTable->model()->rowCount(); };

  if (filter->itemText(0) != allLabel) {
    setLanguage(previousLanguage);
    QSKIP("The translation is not available, it needs the .mo files and a locale other than C.");
  }

  errorLog.toErrorLog({"first warning", message_group::Warning});
  const int rowsAll = rowCount();
  filter->setCurrentText(warningLabel);
  const int rowsWarning = rowCount();
  errorLog.toErrorLog({"second warning", message_group::Warning});
  const int rowsNewWarning = rowCount();
  filter->setCurrentText(errorLabel);
  const int rowsError = rowCount();
  filter->setCurrentIndex(0);
  const int rowsAllAgain = rowCount();
  setLanguage(previousLanguage);

  QCOMPARE(rowsAll, 1);
  QCOMPARE(rowsWarning, 1);
  QCOMPARE(rowsNewWarning, 2);
  QCOMPARE(rowsError, 0);
  QCOMPARE(rowsAllAgain, 2);
}
