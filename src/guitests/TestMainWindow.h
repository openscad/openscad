#pragma once

#include "UXTest.h"

class TestMainWindow : public UXTest
{
  Q_OBJECT;
private slots:
  void checkOpenTabPropagateToWindow();
  void checkSaveToShouldUpdateWindowTitle();
  void checkFileDropLogsToConsole();
  void rejectInvalidDrop_data();
  void rejectInvalidDrop();
  void dropBinaryImport();
  void rejectInvalidReload_data();
  void rejectInvalidReload();
  void copyColorName_data();
  void copyColorName();
};
