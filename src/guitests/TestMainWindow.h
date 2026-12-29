#pragma once

#include "UXTest.h"

class TestMainWindow : public UXTest
{
  Q_OBJECT;
private slots:
  void checkOpenTabPropagateToWindow();
  void checkSaveToShouldUpdateWindowTitle();
  void checkFileDropLogsToConsole();
  void checkRequestOpenFileLogsToConsole();
  void checkTabManagerLogsToConsole();
  void checkNestedScopedOutputRestoresHandler();
  void copyColorName_data();
  void copyColorName();
  void autoIndentFollowsBlocks();
};
