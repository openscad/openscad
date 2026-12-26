#pragma once

#include "UXTest.h"

class TestMainWindow : public UXTest
{
  Q_OBJECT;
private slots:
  void checkOpenTabPropagateToWindow();
  void checkSaveToShouldUpdateWindowTitle();
  void checkFileDropLogsToConsole();
  void copyColorName_data();
  void copyColorName();
  void highlightMatchingBraceContents();
  void braceBlockTint_data();
  void braceBlockTint();
};
