#include "glview/GLView.h"
#include "geometry/linalg.h"
#include "glview/ShaderUtils.h"
#include "core/Selection.h"
#include "glview/system-gl.h"
#include "glview/ColorMap.h"
#include "glview/RenderSettings.h"
#include "utils/printutils.h"
#include "glview/Renderer.h"
#include "utils/degree_trig.h"
#include "glview/hershey.h"

#include <functional>
#include <memory>
#include <cmath>
#include <cstdio>
#include <string>

#ifdef ENABLE_OPENCSG
#include <opencsg.h>
#endif

namespace {

void local_gluPerspective(GLdouble fovy, GLdouble aspect, GLdouble zNear, GLdouble zFar)
{
  GLdouble ymax = zNear * tan_degrees(fovy / 2.0);
  GLdouble ymin = -ymax;
  GLdouble xmin = ymin * aspect;
  GLdouble xmax = ymax * aspect;
  glFrustum(xmin, xmax, ymin, ymax, zNear, zFar);
}

void local_gluLookAt(GLdouble eyeX, GLdouble eyeY, GLdouble eyeZ, GLdouble centerX, GLdouble centerY,
                     GLdouble centerZ, GLdouble upX, GLdouble upY, GLdouble upZ)
{
  double fx = centerX - eyeX;
  double fy = centerY - eyeY;
  double fz = centerZ - eyeZ;
  double rlf = 1.0 / std::sqrt(fx * fx + fy * fy + fz * fz);
  fx *= rlf;
  fy *= rlf;
  fz *= rlf;

  double sx = fy * upZ - fz * upY;
  double sy = fz * upX - fx * upZ;
  double sz = fx * upY - fy * upX;
  double rls = 1.0 / std::sqrt(sx * sx + sy * sy + sz * sz);
  sx *= rls;
  sy *= rls;
  sz *= rls;

  double ux = sy * fz - sz * fy;
  double uy = sz * fx - sx * fz;
  double uz = sx * fy - sy * fx;

  GLdouble m[16] = {sx, ux, -fx, 0.0, sy, uy, -fy, 0.0, sz, uz, -fz, 0.0, 0.0, 0.0, 0.0, 1.0};
  glMultMatrixd(m);
  glTranslated(-eyeX, -eyeY, -eyeZ);
}

GLint local_gluProject(GLdouble objx, GLdouble objy, GLdouble objz, const GLdouble model[16],
                       const GLdouble proj[16], const GLint viewport[4], GLdouble *winx, GLdouble *winy,
                       GLdouble *winz)
{
  double in[4] = {objx, objy, objz, 1.0};
  double out[4];
  for (int i = 0; i < 4; ++i) {
    out[i] = in[0] * model[i] + in[1] * model[4 + i] + in[2] * model[8 + i] + in[3] * model[12 + i];
  }
  for (int i = 0; i < 4; ++i) {
    in[i] = out[0] * proj[i] + out[1] * proj[4 + i] + out[2] * proj[8 + i] + out[3] * proj[12 + i];
  }
  if (in[3] == 0.0) return GL_FALSE;
  in[0] /= in[3];
  in[1] /= in[3];
  in[2] /= in[3];
  *winx = viewport[0] + (1.0 + in[0]) * viewport[2] / 2.0;
  *winy = viewport[1] + (1.0 + in[1]) * viewport[3] / 2.0;
  *winz = (1.0 + in[2]) / 2.0;
  return GL_TRUE;
}

}  // namespace

GLView::GLView()
{
  aspectratio = 1;
  showedges = false;
  showaxes = false;
  showcrosshairs = false;
  showscale = false;
  colorscheme = &ColorMap::instance().defaultColorScheme();
  cam = Camera();
  far_far_away = RenderSettings::inst()->far_gl_clip_limit;
#ifdef ENABLE_OPENCSG
  is_opencsg_capable = false;
  has_shaders = false;
  static int sId = 0;
  this->opencsg_id = sId++;
#endif
}

GLView::~GLView()
{
  teardownShader();
}

void GLView::setupShader()
{
  if (edge_shader) return;

  auto resource = ShaderUtils::compileShaderProgram(ShaderUtils::loadShaderSource("ViewEdges.vert"),
                                                    ShaderUtils::loadShaderSource("ViewEdges.frag"));

  edge_shader = std::make_unique<ShaderUtils::ShaderInfo>(ShaderUtils::ShaderInfo{
    .resource = resource,
    .type = ShaderUtils::ShaderType::EDGE_RENDERING,
    .uniforms = {},
    .attributes =
      {
        {"barycentric", glGetAttribLocation(resource.shader_program, "barycentric")},
      },
  });
}

void GLView::teardownShader()
{
  if (edge_shader == nullptr) return;  // if OpenGL context was not initialized
  if (edge_shader->resource.shader_program) {
    glDeleteProgram(edge_shader->resource.shader_program);
  }
  if (edge_shader->resource.vertex_shader) {
    glDeleteShader(edge_shader->resource.vertex_shader);
  }
  if (edge_shader->resource.fragment_shader) {
    glDeleteShader(edge_shader->resource.fragment_shader);
  }
}

void GLView::setRenderer(std::shared_ptr<Renderer> r)
{
  this->renderer = r;
}

/* update the color schemes of the Renderer attached to this GLView
   to match the colorscheme of this GLView.*/
void GLView::updateColorScheme()
{
  if (this->renderer) this->renderer->setColorScheme(*this->colorscheme);
}

/* change this GLView's colorscheme to the one given, and update the
   Renderer attached to this GLView as well. */
void GLView::setColorScheme(const ColorScheme& cs)
{
  this->colorscheme = &cs;
  this->updateColorScheme();
}

void GLView::setColorScheme(const std::string& cs)
{
  const auto colorscheme = ColorMap::instance().findColorScheme(cs);
  if (colorscheme) {
    setColorScheme(*colorscheme);
  } else {
    LOG(message_group::UI_Warning, "GLView: unknown colorscheme %1$s", cs);
  }
}

void GLView::resizeGL(int w, int h)
{
  cam.pixel_width = w;
  cam.pixel_height = h;
  glViewport(0, 0, w, h);
  aspectratio = 1.0 * w / h;

  // FIXME: Only run once, not every time the window is resized
  setupShader();
}

void GLView::setCamera(const Camera& cam)
{
  this->cam = cam;
}

void GLView::setupCamera()
{
  glMatrixMode(GL_PROJECTION);
  glLoadIdentity();
  auto dist = cam.zoomValue();
  switch (this->cam.projection) {
  case Camera::ProjectionType::PERSPECTIVE: {
    local_gluPerspective(cam.fov, aspectratio, 0.1 * dist, 100 * dist);
    break;
  }
  default:
  case Camera::ProjectionType::ORTHOGONAL: {
    auto height = dist * tan_degrees(cam.fov / 2);
    glOrtho(-height * aspectratio, height * aspectratio, -height, height, -100 * dist, +100 * dist);
    break;
  }
  }
  glMatrixMode(GL_MODELVIEW);
  glLoadIdentity();
  local_gluLookAt(0.0, -dist, 0.0,  // eye
                  0.0, 0.0, 0.0,    // center
                  0.0, 0.0, 1.0);   // up

  glRotated(cam.object_rot.x(), 1.0, 0.0, 0.0);
  glRotated(cam.object_rot.y(), 0.0, 1.0, 0.0);
  glRotated(cam.object_rot.z(), 0.0, 0.0, 1.0);
  glTranslated(cam.object_trans[0], cam.object_trans[1],
               cam.object_trans[2]);  // translation be part of modelview matrix!
  glGetDoublev(GL_MODELVIEW_MATRIX, this->modelview);
  glTranslated(-cam.object_trans[0], -cam.object_trans[1], -cam.object_trans[2]);
  glGetDoublev(GL_PROJECTION_MATRIX, this->projection);
}

void GLView::paintGL()
{
  glDisable(GL_LIGHTING);
  auto bgcol = ColorMap::getColor(*this->colorscheme, RenderColor::BACKGROUND_COLOR);
  auto bgstopcol = ColorMap::getColor(*this->colorscheme, RenderColor::BACKGROUND_STOP_COLOR);
  auto axescolor = ColorMap::getColor(*this->colorscheme, RenderColor::AXES_COLOR);
  auto crosshaircol = ColorMap::getColor(*this->colorscheme, RenderColor::CROSSHAIR_COLOR);

  glClearColor(bgcol.r(), bgcol.g(), bgcol.b(), 1.0);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

  if (bgcol != bgstopcol) {
    glDisable(GL_DEPTH_TEST);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();

    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    // draw screen aligned quad with color gradient
    glBegin(GL_QUADS);
    glColor3f(bgcol.r(), bgcol.g(), bgcol.b());
    glVertex2f(-1.0f, +1.0f);
    glVertex2f(+1.0f, +1.0f);

    glColor3f(bgstopcol.r(), bgstopcol.g(), bgstopcol.b());
    glVertex2f(+1.0f, -1.0f);
    glVertex2f(-1.0f, -1.0f);
    glEnd();
    glEnable(GL_DEPTH_TEST);
  }

  setupCamera();

  // The crosshair should be fixed at the center of the viewport...
  if (showcrosshairs) GLView::showCrosshairs(crosshaircol);
  glTranslated(cam.object_trans.x(), cam.object_trans.y(), cam.object_trans.z());
  // ...the axis lines need to follow the object translation.
  if (showaxes) GLView::showAxes(axescolor);
  // mark the scale along the axis lines
  if (showaxes && showscale) GLView::showScalemarkers(axescolor);

  glEnable(GL_LIGHTING);
  glDepthFunc(GL_LESS);
  glCullFace(GL_BACK);
  glDisable(GL_CULL_FACE);
  glLineWidth(2);
  glColor3d(1.0, 0.0, 0.0);

  if (this->renderer) {
#if defined(ENABLE_OPENCSG)
    // FIXME: This belongs in the OpenCSG renderer, but it doesn't know about this ID yet
    OpenCSG::setContext(this->opencsg_id);
#endif
    this->renderer->prepare(edge_shader.get());
    this->renderer->draw(showedges, edge_shader.get());
  }
  Vector3d eyedir(this->modelview[2], this->modelview[6], this->modelview[10]);
  glColor3f(1, 0, 0);
  for (const SelectedObject& obj : this->selected_obj) {
    showObject(obj, eyedir);
  }
  glColor3f(0, 1, 0);
  for (const SelectedObject& obj : this->shown_obj) {
    showObject(obj, eyedir);
  }
  glDisable(GL_LIGHTING);
  if (showaxes) GLView::showSmallaxes(axescolor);

  // Workaround for inconsistent QT behavior related to handling custom OpenGL widgets that
  // leave non opaque alpha values in final output.
  // On wayland that can cause window to become transparent or blurry trail effect in the
  // parts that contain partially transparent objects.
  //
  // At the end of rendering clear alpha value, so that it doesn't matter how rest of the
  // compositing stack at QT and desktop level would interpret transparent pixels.
  //
  // Solves https://github.com/openscad/openscad/issues/3689.
  //
  // Originally developed by @karliss for FreeCAD (https://github.com/FreeCAD/FreeCAD/pull/19499).
  GLboolean mask[4];
  glGetBooleanv(GL_COLOR_WRITEMASK, mask);
  glColorMask(false, false, false, true);
  glClearColor(0, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glColorMask(mask[0], mask[1], mask[2], mask[3]);
}

#ifdef ENABLE_OPENCSG

void glCompileCheck(GLuint shader)
{
  GLint status;
  glGetShaderiv(shader, GL_COMPILE_STATUS, &status);
  if (status == GL_FALSE) {
    int loglen;
    char logbuffer[1000];
    glGetShaderInfoLog(shader, sizeof(logbuffer), &loglen, logbuffer);
    PRINTDB("OpenGL Shader Program Compile Error:\n%s", logbuffer);
  }
}

void GLView::enable_opencsg_shaders()
{
  // All OpenGL 2 contexts are OpenCSG capable
#ifdef USE_GLEW
  const bool hasOpenGL2_0 = GLEW_VERSION_2_0;
#endif
#ifdef USE_GLAD
  const bool hasOpenGL2_0 = GLAD_GL_VERSION_2_0;
#endif
  if (hasOpenGL2_0) {
    this->is_opencsg_capable = true;
    this->has_shaders = true;
  } else {
    display_opencsg_warning();
  }
}
#endif  // ifdef ENABLE_OPENCSG

#ifdef DEBUG
// Requires OpenGL 4.3+
/*
   void GLAPIENTRY MessageCallback(GLenum source, GLenum type, GLuint id, GLenum severity,
                                  GLsizei length, const GLchar* message, const void* userParam)
   {
    fprintf(stderr, "GL CALLBACK: %s type = 0x%X, severity = 0x%X, message = %s\n",
            (type == GL_DEBUG_TYPE_ERROR ? "** GL ERROR **" : "" ),
            type, severity, message);
   }
   //*/
#endif

void GLView::initializeGL()
{
#ifdef DEBUG
/*
   // Requires OpenGL 4.3+
   glEnable              ( GL_DEBUG_OUTPUT );
   glDebugMessageCallback( MessageCallback, 0 );
   //*/
#endif

  glEnable(GL_DEPTH_TEST);
  glDepthRange(-far_far_away, +far_far_away);

  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

  GLfloat light_diffuse[] = {1.0, 1.0, 1.0, 1.0};
  GLfloat light_position0[] = {-1.0, +1.0, +1.0, 0.0};
  GLfloat light_position1[] = {+1.0, -1.0, -1.0, 0.0};

  glMatrixMode(GL_MODELVIEW);
  glLoadIdentity();
  glLightfv(GL_LIGHT0, GL_DIFFUSE, light_diffuse);
  glLightfv(GL_LIGHT0, GL_POSITION, light_position0);
  glEnable(GL_LIGHT0);
  glLightfv(GL_LIGHT1, GL_DIFFUSE, light_diffuse);
  glLightfv(GL_LIGHT1, GL_POSITION, light_position1);
  glEnable(GL_LIGHT1);
  glEnable(GL_LIGHTING);
  glEnable(GL_NORMALIZE);

  glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
  // The following line is reported to fix issue #71
  glMateriali(GL_FRONT_AND_BACK, GL_SHININESS, 64);
  glEnable(GL_COLOR_MATERIAL);
#ifdef ENABLE_OPENCSG
  enable_opencsg_shaders();
#endif
}

void GLView::showSmallaxes(const Color4f& col)
{
  double axisLength = 10;
  double labelPosition = 13;
  double labelSize = 8;

  auto dpi = this->getDPI();
  // Small axis cross in the lower left corner
  glDepthFunc(GL_ALWAYS);

  // Set up an orthographic projection of the axis cross in the corner
  glMatrixMode(GL_PROJECTION);
  glLoadIdentity();
  glTranslatef(-0.8f, -0.8f, 0.0f);
  auto scale = 90.0;
  glOrtho(-scale * dpi * aspectratio, scale * dpi * aspectratio, -scale * dpi, scale * dpi, -scale * dpi,
          scale * dpi);
  local_gluLookAt(0.0, -1.0, 0.0,  // eye
                  0.0, 0.0, 0.0,   // center
                  0.0, 0.0, 1.0);  // up

  glMatrixMode(GL_MODELVIEW);
  glLoadIdentity();
  glRotated(cam.object_rot.x(), 1.0, 0.0, 0.0);
  glRotated(cam.object_rot.y(), 0.0, 1.0, 0.0);
  glRotated(cam.object_rot.z(), 0.0, 0.0, 1.0);

  glLineWidth(dpi);
  glBegin(GL_LINES);
  glColor3d(1.0, 0.0, 0.0);
  glVertex3d(0, 0, 0);
  glVertex3d(axisLength * dpi, 0, 0);
  glColor3d(0.0, 1.0, 0.0);
  glVertex3d(0, 0, 0);
  glVertex3d(0, axisLength * dpi, 0);
  glColor3d(0.0, 0.0, 1.0);
  glVertex3d(0, 0, 0);
  glVertex3d(0, 0, axisLength * dpi);
  glEnd();

  GLdouble mat_model[16];
  glGetDoublev(GL_MODELVIEW_MATRIX, mat_model);

  GLdouble mat_proj[16];
  glGetDoublev(GL_PROJECTION_MATRIX, mat_proj);

  GLint viewport[4];
  glGetIntegerv(GL_VIEWPORT, viewport);

  GLdouble xlabel_x, xlabel_y, xlabel_z;
  local_gluProject(labelPosition * dpi, 0, 0, mat_model, mat_proj, viewport, &xlabel_x, &xlabel_y,
                   &xlabel_z);
  xlabel_x = std::round(xlabel_x);
  xlabel_y = std::round(xlabel_y);

  GLdouble ylabel_x, ylabel_y, ylabel_z;
  local_gluProject(0, labelPosition * dpi, 0, mat_model, mat_proj, viewport, &ylabel_x, &ylabel_y,
                   &ylabel_z);
  ylabel_x = std::round(ylabel_x);
  ylabel_y = std::round(ylabel_y);

  GLdouble zlabel_x, zlabel_y, zlabel_z;
  local_gluProject(0, 0, labelPosition * dpi, mat_model, mat_proj, viewport, &zlabel_x, &zlabel_y,
                   &zlabel_z);
  zlabel_x = std::round(zlabel_x);
  zlabel_y = std::round(zlabel_y);

  glMatrixMode(GL_PROJECTION);
  glLoadIdentity();
  glTranslated(-1, -1, 0);
  glScaled(2.0 / viewport[2], 2.0 / viewport[3], 1);

  glMatrixMode(GL_MODELVIEW);
  glLoadIdentity();

  glColor3f(col.r(), col.g(), col.b());

  float d = labelSize * dpi / 2;
  glBegin(GL_LINES);
  // X Label
  glVertex3d(xlabel_x - d, xlabel_y - d, 0);
  glVertex3d(xlabel_x + d, xlabel_y + d, 0);
  glVertex3d(xlabel_x - d, xlabel_y + d, 0);
  glVertex3d(xlabel_x + d, xlabel_y - d, 0);
  // Y Label
  glVertex3d(ylabel_x, ylabel_y - d, 0);
  glVertex3d(ylabel_x, ylabel_y, 0);
  glVertex3d(ylabel_x - d, ylabel_y + d, 0);
  glVertex3d(ylabel_x, ylabel_y, 0);
  glVertex3d(ylabel_x + d, ylabel_y + d, 0);
  glVertex3d(ylabel_x, ylabel_y, 0);
  // Z Label
  glVertex3d(zlabel_x - d, zlabel_y - d, 0);
  glVertex3d(zlabel_x + d, zlabel_y - d, 0);
  glVertex3d(zlabel_x - d, zlabel_y + d, 0);
  glVertex3d(zlabel_x + d, zlabel_y + d, 0);
  glVertex3d(zlabel_x - d, zlabel_y - d, 0);
  glVertex3d(zlabel_x + d, zlabel_y + d, 0);
  glEnd();
}

void GLView::showAxes(const Color4f& col)
{
  // Large gray axis cross inline with the model
  glLineWidth(this->getDPI());
  glColor3f(col.r(), col.g(), col.b());

  glBegin(GL_LINES);
  glVertex4d(0, 0, 0, 1);
  glVertex4d(1, 0, 0, 0);  // w = 0 goes to infinity
  glVertex4d(0, 0, 0, 1);
  glVertex4d(0, 1, 0, 0);
  glVertex4d(0, 0, 0, 1);
  glVertex4d(0, 0, 1, 0);
  glEnd();

  glPushAttrib(GL_LINE_BIT);
  glEnable(GL_LINE_STIPPLE);
  glLineStipple(3, 0xAAAA);
  glBegin(GL_LINES);
  glVertex4d(0, 0, 0, 1);
  glVertex4d(-1, 0, 0, 0);
  glVertex4d(0, 0, 0, 1);
  glVertex4d(0, -1, 0, 0);
  glVertex4d(0, 0, 0, 1);
  glVertex4d(0, 0, -1, 0);
  glEnd();
  glPopAttrib();
}

void GLView::showCrosshairs(const Color4f& col)
{
  glLineWidth(this->getDPI());
  glColor3f(col.r(), col.g(), col.b());
  glBegin(GL_LINES);
  for (double xf : {-1.0, 1.0})
    for (double yf : {-1.0, 1.0}) {
      auto vd = cam.zoomValue() / 8;
      glVertex3d(-xf * vd, -yf * vd, -vd);
      glVertex3d(+xf * vd, +yf * vd, +vd);
    }
  glEnd();
}

void GLView::showObject(const SelectedObject& obj, const Vector3d& eyedir)
{
  auto vd = cam.zoomValue() / 200.0;
  switch (obj.type) {
  case SelectionType::SELECTION_POINT: {
    double n = 1 / sqrt(3);
    // create an octaeder
    // x- x+ y- y+ z- z+
    int sequence[] = {2, 0, 4, 1, 2, 4, 0, 3, 4, 3, 1, 4, 0, 2, 5, 2, 1, 5, 3, 0, 5, 1, 3, 5};
    glBegin(GL_TRIANGLES);
    for (int i = 0; i < 8; i++) {
      glNormal3f((i & 1) ? -n : n, (i & 2) ? -n : n, (i & 4) ? -n : n);
      for (int j = 0; j < 3; j++) {
        int code = sequence[i * 3 + j];
        switch (code) {
        case 0: glVertex3d(obj.p1[0] - vd, obj.p1[1], obj.p1[2]); break;
        case 1: glVertex3d(obj.p1[0] + vd, obj.p1[1], obj.p1[2]); break;
        case 2: glVertex3d(obj.p1[0], obj.p1[1] - vd, obj.p1[2]); break;
        case 3: glVertex3d(obj.p1[0], obj.p1[1] + vd, obj.p1[2]); break;
        case 4: glVertex3d(obj.p1[0], obj.p1[1], obj.p1[2] - vd); break;
        case 5: glVertex3d(obj.p1[0], obj.p1[1], obj.p1[2] + vd); break;
        }
      }
    }
    glEnd();
  } break;
  case SelectionType::SELECTION_LINE: {
    Vector3d diff = obj.p2 - obj.p1;
    Vector3d wdir = eyedir.cross(diff).normalized() * vd / 2.0;
    glBegin(GL_QUADS);
    glVertex3d(obj.p1[0] - wdir[0], obj.p1[1] - wdir[1], obj.p1[2] - wdir[2]);
    glVertex3d(obj.p2[0] - wdir[0], obj.p2[1] - wdir[1], obj.p2[2] - wdir[2]);
    glVertex3d(obj.p2[0] + wdir[0], obj.p2[1] + wdir[1], obj.p2[2] + wdir[2]);
    glVertex3d(obj.p1[0] + wdir[0], obj.p1[1] + wdir[1], obj.p1[2] + wdir[2]);
    glEnd();
  } break;
  }
}

/**
 * @brief Calculate the visible range of an axis.
 * 
 * Example for the x-axis:
 * 
 * To find out if a point on the x-axis is visible it is first multiplied by MVP.
 * 
 * @code
 * MVP * x-axis-point = point-clip-space
 * 
 * ┌ m00  m01  m02  m03 ┐   ┌ x ┐   ┌ xc ┐
 * │ m10  m11  m12  m13 │ * │ 0 │ = │ yc │
 * │ m20  m21  m22  m23 │   │ 0 │   │ zc │
 * └ m30  m31  m32  m33 ┘   └ 1 ┘   └ wc ┘
 * @endcode
 * 
 * If xc, yc and zc are within +/-wc, then the point is visible.
 * 
 * @code
 * -wc <= xc <= wc
 * -wc <= yc <= wc
 * -wc <= zc <= wc
 * @endcode
 * 
 * To find the minimal and maximal x value, it can be written.
 * 
 * @code
 * ┌ m00  m01  m02  m03 ┐   ┌ t ┐
 * │ m10  m11  m12  m13 │ * │ 0 │ = t * direction + origin
 * │ m20  m21  m22  m23 │   │ 0 │
 * └ m30  m31  m32  m33 ┘   └ 1 ┘
 * 
 * ┌ m00  m01  m02  m03 ┐   ┌ t ┐       ┌ m00 ┐   ┌ m03 ┐
 * │ m10  m11  m12  m13 │ * │ 0 │ = t * │ m10 │ + │ m13 │
 * │ m20  m21  m22  m23 │   │ 0 │       │ m20 │   │ m23 │
 * └ m30  m31  m32  m33 ┘   └ 1 ┘       └ m30 ┘   └ m33 ┘
 * @endcode
 * 
 * @code
 * xc = t * m00 + m03
 * yc = t * m10 + m13
 * xc = t * m20 + m23
 * wc = t * m30 + m33
 * 
 * -(t * m30 + m33) <= x * m00 + m03 <= t * m30 + m33
 * -(t * m30 + m33) <= x * m10 + m13 <= t * m30 + m33
 * -(t * m30 + m33) <= x * m20 + m23 <= t * m30 + m33
 * @endcode
 * 
 * The given implementation finds minimum and maximum t (in this example x) value for those 6 inequalities.
 * For more information see for example: https://en.wikipedia.org/wiki/Liang%E2%80%93Barsky_algorithm
 * 
 * @param mvp Model-View-Projection matrix.
 * @param axis The axis to calculate the visible range for.
 * @return Minimal und maximal visible value.
 */
GLView::AxisRange GLView::getVisibleAxisRange(const Matrix4d *mvp, Axis axis)
{
  const int axis_id = [&]() constexpr {
    switch(axis) {
      case Axis::X: return 0;
      case Axis::Y: return 1;
      case Axis::Z: return 2;
      default: return 0;
    }
  }();

  const auto direction = mvp->col(axis_id);
  const auto origin = mvp->col(3);

  double tMin = -INFINITY;
  double tMax = INFINITY;

  for (int component = 0; component < 3; component++) {
    for (int sign : {1, -1}) {
      const double a = origin[3] + sign * origin[component];
      const double b = direction[3] + sign * direction[component];

      if (std::abs(b) <= 1e-12) {
        if (a < 0.0) {
          return {0.0, 0.0, false};
        }
        continue;
      }

      const double t = -a / b;
      if (b > 0.0) {
        tMin = std::max(tMin, t);
      } else {
        tMax = std::min(tMax, t);
      }

      if (tMin > tMax) {
        return {0.0, 0.0, false};
      }
    }
  }
  return {tMin, tMax, true};
}

void GLView::showScalemarkers(const Color4f& col)
{
  const Eigen::Map<const Matrix4d> p(this->projection);
  const Eigen::Map<const Matrix4d> mv(this->modelview);
  const Matrix4d mvp = p * mv;

  AxisRange x_range = getVisibleAxisRange(&mvp, Axis::X);
  AxisRange y_range = getVisibleAxisRange(&mvp, Axis::Y);
  AxisRange z_range = getVisibleAxisRange(&mvp, Axis::Z);

  auto l = cam.zoomValue();

    //x
    Eigen::Vector4d dView = mv * Eigen::Vector4d(1, 0, 0, 0);
    double ratio = std::hypot(dView.x(), dView.y()) / dView.head<3>().norm();

    const auto x_tick_real = l / 130;
    const auto x_tick = std::pow(10, std::round(std::log10(x_tick_real))); // round to closest power of 10.
    // const auto minor_label_tick = 2 * x_tick;

    auto range_min = std::round((x_range.minVal - x_tick) / x_tick) * x_tick;
    auto range_max = std::round((x_range.maxVal + x_tick) / x_tick) * x_tick;

  // TODO: eliminate the check for isfinite
  if (x_range.visible && std::isfinite(range_min) && std::isfinite(range_max) )
  {
    for (auto x = range_min; x <= range_max; x += x_tick) { //TODO: überlegen, ob es wirklich so am besten ist mit doubles addieren.
      const auto n = static_cast<int>(std::round(x / x_tick));
      // const auto minor_label_n = static_cast<int>(std::round(x / minor_label_tick));

      if(n == 0) {
        continue;
      }

      auto x_round = std::round(x / x_tick) * x_tick;

      // TODO: Zoom-In in perspective suddenly makes labels smaller.
      // TODO: negative lines must be dotted
      if(std::abs(n) % 10 == 0) {
        // if((std::abs(n) % 20 == 0) || (x_range_abs /(10*x_tick) < 8)) { // only draw uneven labels if less than ? major labels are visible.
        //   GLView::decodeMarkerValue(x_round, l, 60, Axis::X);
        // }

        // GLView::decodeMarkerValue(x_round, l, 60, Axis::X);
        glBegin(GL_LINES);
        glVertex3d(x_round, 0, 0);
        glVertex3d(x_round, -l/30, 0);
        glEnd();
      } else {
        // if(std::abs(n) % 2 == 0 && x_range_abs /(10*x_tick) < 2) { // only draw minor labels if not more than ? major labels are visible.
        //   GLView::decodeMarkerValue(x_round, l, 60, Axis::X);
        // }
        glBegin(GL_LINES);
        glVertex3d(x_round, 0, 0);
        glVertex3d(x_round, -l/60, 0);
        glEnd();
      }


      // calculate the tick for the labels
      // auto x_tick_label = std::pow(10, std::round(std::log10(x_tick / l * 200))) * x_tick; //TODO: can be moved out.
      // auto x_tick_label = std::round((x_tick / l * 200) / x_tick) * x_tick;
      auto x_tick_label_raw = l / 4;

      // const auto x_tick_label    = std::round(x_tick_label_raw /       x_tick ) *       x_tick;
      // const auto x_tick_label_2  = std::round(x_tick_label_raw / ( 2 * x_tick)) * ( 2 * x_tick);
      // const auto x_tick_label_5  = std::round(x_tick_label_raw / ( 5 * x_tick)) * ( 5 * x_tick);
      // const auto x_tick_label_10 = std::round(x_tick_label_raw / (10 * x_tick)) * (10 * x_tick);

      double x_tick_label = 100*x_tick;
      double n_corr = 100;

      if((x_tick_label_raw - 50*x_tick) < x_tick_label) {
        x_tick_label = 50*x_tick;
        n_corr = 50;
      }

      if((x_tick_label_raw - 20*x_tick) < x_tick_label) {
        x_tick_label = 20*x_tick;
        n_corr = 20;
      }

      if((x_tick_label_raw - 10*x_tick) < x_tick_label) {
        x_tick_label = 10*x_tick;
        n_corr = 10;
      }

      if((x_tick_label_raw - 5*x_tick) < x_tick_label) {
        x_tick_label = 5*x_tick;
        n_corr = 5;
      }

      if((x_tick_label_raw - 2*x_tick) < x_tick_label) {
        x_tick_label = 2*x_tick;
        n_corr = 2;
      }

      if((x_tick_label_raw - x_tick) < x_tick_label) {
        x_tick_label = x_tick;
        n_corr = 1;
      }

      // const auto x_tick_label = std::round(x_tick_label_raw / rounding_point) * rounding_point;

      // const auto n_corr = static_cast<int>(std::round(x_tick_label / x_tick));

      const auto n_label = static_cast<int>(std::round(x / x_tick_label)) * n_corr;

      if(n_label == 0) {
        continue;
      }

      if(n == n_label) {
        GLView::decodeMarkerValue(x_round, l, 60, Axis::X);
      }
    }
  }
}

void GLView::decodeMarkerValue(double i, double l, int size_div_sm, Axis axis)
{
  // We draw both at once the positive and corresponding negative number.
  const std::string pos_number_str = STR(i);
  // const std::string neg_number_str = "-" + pos_number_str;

  const float font_size = (l / size_div_sm);
  const float baseline_offset = font_size / 5;  // hovering a bit above axis

  // Length of the minus sign. We want the digits to be centered around
  // their ticks, but not have the minus prefix shift center of gravity.
  const float prefix_offset = hershey::TextWidth("-", font_size) / 2;

  // Draw functions that help map 2D axis label drawings into their plane.
  // Since we're just on axis, no need for fancy affine transformation,
  // just calling glVertex3d() with coordinates in the right plane.
  using PlaneVertexDraw = std::function<void(float x, float y, float font_height, float baseline_offset)>;

  PlaneVertexDraw axis_draw_planes;
  switch (axis) {
    case Axis::X:
      axis_draw_planes = [](float x, float y, float fh, float bl) {
          glVertex3d(x, y + bl, 0);  // x-label along x-axis; font drawn above line
        };
      break;
    case Axis::Y:
      axis_draw_planes = [](float x, float y, float fh, float bl) {
        glVertex3d(-y + (fh + bl), x, 0);  // y-label along y-axis; font below
      };
      break;
    case Axis::Z:
      axis_draw_planes = [](float x, float y, float fh, float bl) {
        glVertex3d(-y + (fh + bl), 0, x);  // z-label along z-axis; font below
      };
  };
  bool needs_glend = false;
  // for (const PlaneVertexDraw& axis_draw : axis_draw_planes) {
    // We get 'plot instructions', a sequence of vertices. Translate into gl ops
    const auto plot_fun = [&](bool pen_down, float x, float y) {
      if (!pen_down) {  // Start a new line, coordinates just move not draw
        if (needs_glend) glEnd();
        glBegin(GL_LINE_STRIP);
        needs_glend = true;
      }
      axis_draw_planes(x, y, font_size, baseline_offset);
    };

    hershey::DrawTextHershey(pos_number_str, i, 0, hershey::TextAlign::kCenter, font_size, plot_fun);
    glEnd();
    // hershey::DrawTextHershey(pos_number_str, i, 0, hershey::TextAlign::kCenter, font_size, plot_fun);
    // if (needs_glend) glEnd();
    // needs_glend = false;
    // hershey::DrawTextHershey(neg_number_str, -i - prefix_offset, 0, hershey::TextAlign::kCenter,
    //                          font_size, plot_fun);
    // if (needs_glend) glEnd();
    // needs_glend = false;
  // }
}
