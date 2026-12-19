#pragma once

#include "UXTest.h"

class TestMainWindow : public UXTest
{
  Q_OBJECT;
private slots:
  void checkOpenTabPropagateToWindow();
  void checkSaveToShouldUpdateWindowTitle();
  void checkChangingColorSchemeRecolorsPreparedPreview();
  void checkChangingColorSchemeRecolorsThrownTogether();
  void checkChangingColorSchemeRecolorsRender();
  //! A repeat preview of an unchanged model with more products than the old fixed cap builds nothing.
  void checkRepeatPreviewOfManyProductsReusesCachedBuffers();
  void checkFileDropLogsToConsole();
  void copyColorName_data();
  void copyColorName();
  //! Editing earlier code renumbers a node whose geometry, and so its cached buffers, are reused;
  //! picking it must report the new node index, not the one baked in when the buffers were built.
  void checkPickAfterEditSelectsTheRenumberedNode();
  //! Destroying a view releases every buffer built in its GL context.
  void checkDestroyingAViewReleasesItsBuffers();
  //! Destroying an offscreen (PNG export) view releases every buffer built in its GL context.
  void checkDestroyingAnOffscreenViewReleasesItsBuffers();

private:
  //! Previews the editor's text, waits for the compile, then paints the main view.
  void previewAndPaint();
};
