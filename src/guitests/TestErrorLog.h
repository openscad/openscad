#pragma once

#include "UXTest.h"

class TestErrorLog : public UXTest
{
  Q_OBJECT;

private slots:
  void checkFilterWithTranslatedLabels_data();
  void checkFilterWithTranslatedLabels();
};
