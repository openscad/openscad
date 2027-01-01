#pragma once

#include "glview/system-gl.h"
#include "core/Selection.h"
#include "gui/MouseSelector.h"

#include <functional>
#include <memory>
#include <array>
#include <QImage>
#include <QMouseEvent>
#include <QPoint>
#include <QWheelEvent>
#include <QWidget>
#include <QtGlobal>
#include <QOpenGLWidget>
#include <QLabel>
#include <string>
#include <vector>

#include <Eigen/Core>
#include <Eigen/Geometry>
#include "glview/GLView.h"
#include "gui/Stereo3dView.h"
#include "../core/MouseConfig.h"

class QGLView : public QOpenGLWidget, public GLView
{
  Q_OBJECT
  Q_PROPERTY(bool showEdges READ showEdges WRITE setShowEdges);
  Q_PROPERTY(bool showAxes READ showAxes WRITE setShowAxes);
  Q_PROPERTY(bool showCrosshairs READ showCrosshairs WRITE setShowCrosshairs);
  Q_PROPERTY(bool orthoMode READ orthoMode WRITE setOrthoMode);
  Q_PROPERTY(double showScaleProportional READ showScaleProportional WRITE setShowScaleProportional);

public:
  QGLView(QWidget *parent = nullptr);
  ~QGLView() override;

  // Runs fn with this view's GL context current, restoring whichever context
  // was current before. Anything owning GL objects - renderers own vertex
  // buffers - has to be released this way: buffer names are only meaningful in
  // the context that generated them.
  void withCurrentContext(const std::function<void()>& fn);
#ifdef ENABLE_OPENCSG
  bool hasOpenCSGSupport() { return this->is_opencsg_capable; }
#endif
  // The surface format the 3D view asks for
  static QSurfaceFormat compatibleWidgetFormat();
  // Properties
  bool orthoMode() const { return (this->cam.projection == Camera::ProjectionType::ORTHOGONAL); }
  void setOrthoMode(bool enabled);
  bool showScaleProportional() const { return this->showscale; }
  void setShowScaleProportional(bool enabled) { this->showscale = enabled; }
  std::string getRendererInfo() const override;
  float getDPI() override { return this->devicePixelRatio(); }

  const QImage& grabFrame();
  bool save(const char *filename) const override;
  void resetView();
  void viewAll();
  void selectPoint(int x, int y);
  std::vector<SelectedObject> findObject(int x, int y);
  int measure_state;

  int pickObject(QPoint position);

public slots:
  void ZoomIn();
  void ZoomOut();
  void setMouseCentricZoom(bool var) { this->mouseCentricZoom = var; }
  void setMouseActions(int mouseAction, std::array<float, MouseConfig::ACTION_DIMENSION> var)
  {
    // Load an array defining the behaviour for a single mouse action.
    for (int i = 0; i < MouseConfig::ACTION_DIMENSION; i++) {
      this->mouseActions[MouseConfig::ACTION_DIMENSION * mouseAction + i] = var[i];
    }
  }

public:
  QLabel *statusLabel;

  void zoom(double v, bool relative);
  void zoomFov(double v);
  void zoomCursor(int x, int y, int zoom);
  void rotate(double x, double y, double z, bool relative);
  void rotate2(double x, double y, double z);
  void translate(double x, double y, double z, bool relative, bool viewPortRelative = true);

private:
  void init();

  bool mouse_drag_active;
  bool mouse_drag_moved = true;
  bool mouseCentricZoom = true;
  Stereo3dView stereo3d{*this};
  // Information held for each mouse action is a 3x2 rotation matrix, a 3x2 translation matrix, and a
  // zoom 2-vector.
  float mouseActions[MouseConfig::MouseAction::NUM_MOUSE_ACTIONS * MouseConfig::ACTION_DIMENSION];
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  QPointF last_mouse;
#else
  QPoint last_mouse;
#endif
  QImage frame;  // Used by grabFrame() and save()

#ifdef Q_OS_WIN
  bool event(QEvent *event) override;
#endif
  void wheelEvent(QWheelEvent *event) override;
  void mousePressEvent(QMouseEvent *event) override;
  void mouseMoveEvent(QMouseEvent *event) override;
  void mouseReleaseEvent(QMouseEvent *event) override;
  void mouseDoubleClickEvent(QMouseEvent *event) override;

  void initializeGL() override;
  void resizeGL(int w, int h) override;

  void paintGL() override;
  void normalizeAngle(GLdouble& angle);

#ifdef ENABLE_OPENCSG
  void display_opencsg_warning() override;
  std::unique_ptr<MouseSelector> selector;
private slots:
  void display_opencsg_warning_dialog();
#endif

signals:
  void cameraChanged();
  void resized();
  void doRightClick(QPoint screen_coordinate);
  void doLeftClick(QPoint screen_coordinate);
  void initialized();
};

/* These are defined in QLGView2.cc.  See the commentary there. */
// Can't include <QOpenGLContext>, as it will clash with glew. Forward declare.
class QOpenGLContext;
QOpenGLContext *getGLContext();
void setGLContext(QOpenGLContext *);
QSurfaceFormat createdContextFormat(const QSurfaceFormat& format);
