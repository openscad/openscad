/*
 *  OpenSCAD (www.openscad.org)
 *  Copyright (C) 2009-2011 Clifford Wolf <clifford@clifford.at> and
 *                          Marius Kintel <marius@kintel.net>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  As a special exception, you have permission to link this program
 *  with the CGAL library and distribute executables, as long as you
 *  follow the requirements of the GNU GPL in regard to all of the
 *  software in the executable aside from CGAL.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 *
 */

#include "linalg.h"
#include "GeometryUtils.h"
#include "genlang/genlang.h"
#include <Python.h>
#include <algorithm>
#include "pyopenscad.h"
#include "pyfunctions.h"
#include "pyconversion.h"
#include "primitives.h"
#include "pydata.h"
#include "PolySet.h"
#include "PolySetBuilder.h"
#include "PolySetUtils.h"
#include "GeometryEvaluator.h"
#ifdef ENABLE_LIBFIVE
#include "FrepNode.h"
#endif
#include "core/FreetypeRenderer.h"
#include "core/TextNode.h"
#include "core/PatchNode.h"
#include "geometry/nurbs/NurbsCage.h"
#include "geometry/polyhedron_orientation.h"
#include <Tree.h>

PyObject *python_edge(PyObject *self, PyObject *args, PyObject *kwargs)
{
  DECLARE_INSTANCE();
  auto node = std::make_shared<EdgeNode>(instance);

  char *kwlist[] = {"size", "center", NULL};
  double size = 1;

  PyObject *center = NULL;

  if (!PyArg_ParseTupleAndKeywords(args, kwargs, "|dO", kwlist, &size, &center)) {
    PyErr_SetString(PyExc_TypeError, "Error during parsing edge(size)");
    return NULL;
  }

  if (size < 0) {
    PyErr_SetString(PyExc_TypeError, "Edge Length must be positive");
    return NULL;
  }
  node->size = size;
  if (center == Py_False || center == NULL)
    ;
  else if (center == Py_True) {
    node->center = true;
  }
  return PyOpenSCADObjectFromNode(&PyOpenSCADType, node);
}

PyObject *python_marked(PyObject *self, PyObject *args, PyObject *kwargs)
{
  DECLARE_INSTANCE();
  auto node = std::make_shared<EdgeNode>(instance);

  char *kwlist[] = {"value", NULL};
  double value = 0.0;

  if (!PyArg_ParseTupleAndKeywords(args, kwargs, "d", kwlist, &value)) {
    PyErr_SetString(PyExc_TypeError, "Error during parsing marked(value)");
    return NULL;
  }
  return PyDataObjectFromValue(&PyDataType, value);
}

PyObject *python_cube(PyObject *self, PyObject *args, PyObject *kwargs)
{
  DECLARE_INSTANCE();
  auto node = std::make_shared<CubeNode>(instance);

  char *kwlist[] = {"size", "center", NULL};
  PyObject *size = NULL;

  PyObject *center = NULL;

  if (!PyArg_ParseTupleAndKeywords(args, kwargs, "|OO", kwlist, &size, &center)) {
    PyErr_SetString(PyExc_TypeError, "Error during parsing cube(size)");
    return NULL;
  }

  if (size != NULL && (size->ob_type == &PyDataType || PyUnicode_Check(size))) {
    // scalar marked size: cube(marked(10)) or cube("10")
    if (python_numberval(size, &(node->dim[0]), &(node->dragflags), 8)) {
      PyErr_SetString(PyExc_TypeError, "Invalid Cube dimensions");
      return NULL;
    }
    node->dim[1] = node->dim[2] = node->dim[0];
  } else if (size != NULL) {
    if (python_vectorval(size, 3, 3, &(node->dim[0]), &(node->dim[1]), &(node->dim[2]), nullptr,
                         &(node->dragflags))) {
      PyErr_SetString(PyExc_TypeError, "Invalid Cube dimensions");
      return NULL;
    }
  }
  if (node->dim[0] <= 0 || node->dim[1] <= 0 || node->dim[2] <= 0) {
    PyErr_SetString(PyExc_TypeError, "Cube Dimensions must be positive");
    return NULL;
  }
  for (int i = 0; i < 3; i++) node->center[i] = 1;
  if (center == Py_False || center == NULL)
    ;
  else if (center == Py_True) {
    for (int i = 0; i < 3; i++) node->center[i] = 0;
  } else if (PyUnicode_Check(center)) {
    std::string centerstr;
    if (!python_pyobject_to_utf8(center, centerstr, "cube() center")) {
      return NULL;
    }
    if (centerstr.size() != 3) {
      PyErr_SetString(PyExc_TypeError, "Center code must be exactly 3 characters");
      return NULL;
    }
    for (int i = 0; i < 3; i++) {
      switch (centerstr[i]) {
      case '|': node->center[i] = 0; break;
      case '0': node->center[i] = 0; break;
      case ' ': node->center[i] = 0; break;
      case '_': node->center[i] = 0; break;

      case '>': node->center[i] = -1; break;
      case ']': node->center[i] = -1; break;
      case ')': node->center[i] = -1; break;
      case '+': node->center[i] = -1; break;

      case '<': node->center[i] = 1; break;
      case '[': node->center[i] = 1; break;
      case '(': node->center[i] = 1; break;
      case '-': node->center[i] = 1; break;

      default:
        PyErr_SetString(PyExc_TypeError, "Center code chars not recognized, must be + - or 0");
        return NULL;
      }
    }
  } else {
    PyErr_SetString(PyExc_TypeError, "Unknown Value for center parameter");
    return NULL;
  }
  python_retrieve_pyname(node);
  return PyOpenSCADObjectFromNode(&PyOpenSCADType, node);
}

// Called from the geometry/CSG worker threads (see python_doublefunc() in
// pyopenscad.cc), so the GIL has to be acquired here explicitly.
int sphereCalcIndInt(PyObject *func, Vector3d& dir)
{
  dir.normalize();
  PyGILState_STATE gstate = PyGILState_Ensure();

  PyObject *dir_p = PyList_New(3);
  for (int i = 0; i < 3; i++) PyList_SetItem(dir_p, i, PyFloat_FromDouble(dir[i]));  // steals ref
  PyObject *args = PyTuple_Pack(1, dir_p);
  Py_DECREF(dir_p);
  PyObject *len_p = PyObject_CallObject(func, args);
  Py_DECREF(args);

  if (len_p == nullptr) {
    std::string errorstr;
    python_catch_error(errorstr);  // fetches and clears the pending exception
    LOG(message_group::Error, "Python sphere radius callback failed: %1$s", errorstr);
    PyGILState_Release(gstate);
    return 1;
  }
  double len = 0;
  int err = python_numberval(len_p, &len, nullptr, 0);
  Py_DECREF(len_p);
  if (err) {
    PyErr_Clear();
    LOG(message_group::Error, "Python sphere radius callback must return a number");
    PyGILState_Release(gstate);
    return 1;
  }
  PyGILState_Release(gstate);
  dir *= len;
  return 0;
}

int sphereCalcInd(PolySetBuilder& builder, std::vector<Vector3d>& vertices, PyObject *func, Vector3d dir)
{
  if (sphereCalcIndInt(func, dir)) return -1;  // TODO fix
  unsigned int ind = builder.vertexIndex(dir);
  if (ind == vertices.size()) vertices.push_back(dir);
  return ind;
}

class SphereEdgeDb
{
public:
  SphereEdgeDb(int a, int b)
  {
    ind1 = (a < b) ? a : b;
    ind2 = (a > b) ? a : b;
  }
  int ind1, ind2;
  int operator==(const SphereEdgeDb ref)
  {
    if (this->ind1 == ref.ind1 && this->ind2 == ref.ind2) return 1;
    return 0;
  }
};

unsigned int hash_value(const SphereEdgeDb& r)
{
  unsigned int i;
  i = r.ind1 | (r.ind2 << 16);
  return i;
}

int operator==(const SphereEdgeDb& t1, const SphereEdgeDb& t2)
{
  if (t1.ind1 == t2.ind1 && t1.ind2 == t2.ind2) return 1;
  return 0;
}

std::unique_ptr<const Geometry> sphereCreateFuncGeometry(void *funcptr, double fs, int n)
{
  PyObject *func = (PyObject *)funcptr;
  std::unordered_map<SphereEdgeDb, int, boost::hash<SphereEdgeDb>> edges;

  PolySetBuilder builder;
  std::vector<Vector3d> vertices;

  int topind, botind, leftind, rightind, frontind, backind;
  leftind = sphereCalcInd(builder, vertices, func, Vector3d(-1, 0, 0));
  if (leftind < 0) return builder.build();
  rightind = sphereCalcInd(builder, vertices, func, Vector3d(1, 0, 0));
  frontind = sphereCalcInd(builder, vertices, func, Vector3d(0, -1, 0));
  backind = sphereCalcInd(builder, vertices, func, Vector3d(0, 1, 0));
  botind = sphereCalcInd(builder, vertices, func, Vector3d(0, 0, -1));
  topind = sphereCalcInd(builder, vertices, func, Vector3d(0, 0, 1));
  if (rightind < 0 || frontind < 0 || backind < 0 || botind < 0 || topind < 0) return builder.build();

  std::vector<IndexedTriangle> triangles;
  std::vector<IndexedTriangle> tri_new;
  tri_new.push_back(IndexedTriangle(leftind, frontind, topind));
  tri_new.push_back(IndexedTriangle(frontind, rightind, topind));
  tri_new.push_back(IndexedTriangle(rightind, backind, topind));
  tri_new.push_back(IndexedTriangle(backind, leftind, topind));
  tri_new.push_back(IndexedTriangle(leftind, botind, frontind));
  tri_new.push_back(IndexedTriangle(frontind, botind, rightind));
  tri_new.push_back(IndexedTriangle(rightind, botind, backind));
  tri_new.push_back(IndexedTriangle(backind, botind, leftind));

  int round = 0;
  unsigned int i1, i2, imid;
  Vector3d p1, p2, p3, pmin, pmax, pmid, pmid_test, dir1, dir2;
  double dist, ang, ang_test;
  do {
    triangles = tri_new;
    if (round == n) break;
    tri_new.clear();
    std::vector<int> midinds;
    for (const IndexedTriangle& tri : triangles) {
      int zeroang = 0;
      unsigned int midind = -1;
      for (int i = 0; i < 3; i++) {
        i1 = tri[i];
        i2 = tri[(i + 1) % 3];
        SphereEdgeDb edge(i1, i2);
        if (edges.count(edge) > 0) continue;
        dist = (vertices[i1] - vertices[i2]).norm();
        if (dist < fs) continue;
        p1 = vertices[i1];
        p2 = vertices[i2];
        pmin = p1;
        pmax = p2;
        pmid = (pmin + pmax) / 2;
        if (sphereCalcIndInt(func, pmid)) return builder.build();
        dir1 = (pmid - p1).normalized();
        dir2 = (p2 - pmid).normalized();
        ang = acos(dir1.dot(dir2));
        //	printf("ang=%g\n",ang*180/3.14);
        if (ang < 0.001) {
          zeroang++;
          continue;
        }
        do {
          pmid_test = (pmin + pmid) / 2;
          if (sphereCalcIndInt(func, pmid_test)) return builder.build();
          dir1 = (pmid_test - p1).normalized();
          dir2 = (p2 - pmid_test).normalized();
          ang_test = acos(dir1.dot(dir2));
          if (ang_test > ang) {
            pmax = pmid;
            ang = ang_test;
            pmid = pmid_test;
            if ((pmax - pmin).norm() > fs) continue;
          }

          pmid_test = (pmax + pmid) / 2;
          if (sphereCalcIndInt(func, pmid_test)) return builder.build();
          dir1 = (pmid_test - p1).normalized();
          dir2 = (p2 - pmid_test).normalized();
          ang_test = acos(dir1.dot(dir2));
          if (ang_test > ang) {
            pmin = pmid;
            ang = ang_test;
            pmid = pmid_test;
            if ((pmax - pmin).norm() > fs) continue;
          }
        } while (0);

        imid = builder.vertexIndex(pmid);
        if (imid == vertices.size()) vertices.push_back(pmid);
        edges[edge] = imid;
      }
      if (zeroang == 3) {
        p1 = vertices[tri[0]];
        p2 = vertices[tri[1]];
        p3 = vertices[tri[2]];
        pmid = (p1 + p2 + p3) / 3.0;
        if (sphereCalcIndInt(func, pmid)) return builder.build();
        Vector4d norm = calcTriangleNormal(vertices, {tri[0], tri[1], tri[2]});
        if (fabs(pmid.dot(norm.head<3>()) - norm[3]) > 1e-3) {
          midind = builder.vertexIndex(pmid);
          if (midind == vertices.size()) vertices.push_back(pmid);
        }
      }
      midinds.push_back(midind);
    }
    // create new triangles from split edges
    int ind = 0;
    for (const IndexedTriangle& tri : triangles) {
      int splitind[3];
      for (int i = 0; i < 3; i++) {
        SphereEdgeDb e(tri[i], tri[(i + 1) % 3]);
        splitind[i] = edges.count(e) > 0 ? edges[e] : -1;
      }

      if (midinds[ind] != -1) {
        for (int i = 0; i < 3; i++) {
          if (splitind[i] == -1) {
            tri_new.push_back(IndexedTriangle(tri[i], tri[(i + 1) % 3], midinds[ind]));
          } else {
            tri_new.push_back(IndexedTriangle(tri[i], splitind[i], midinds[ind]));
            tri_new.push_back(IndexedTriangle(splitind[i], tri[(i + 1) % 3], midinds[ind]));
          }
        }
        ind++;
        continue;
      }

      int bucket =
        ((splitind[0] != -1) ? 1 : 0) | ((splitind[1] != -1) ? 2 : 0) | ((splitind[2] != -1) ? 4 : 0);
      switch (bucket) {
      case 0: tri_new.push_back(IndexedTriangle(tri[0], tri[1], tri[2])); break;
      case 1:
        tri_new.push_back(IndexedTriangle(tri[0], splitind[0], tri[2]));
        tri_new.push_back(IndexedTriangle(tri[2], splitind[0], tri[1]));
        break;
      case 2:
        tri_new.push_back(IndexedTriangle(tri[1], splitind[1], tri[0]));
        tri_new.push_back(IndexedTriangle(tri[0], splitind[1], tri[2]));
        break;
      case 3:
        tri_new.push_back(IndexedTriangle(tri[0], splitind[0], tri[2]));
        tri_new.push_back(IndexedTriangle(splitind[0], splitind[1], tri[2]));
        tri_new.push_back(IndexedTriangle(splitind[0], tri[1], splitind[1]));
        break;
      case 4:
        tri_new.push_back(IndexedTriangle(tri[2], splitind[2], tri[1]));
        tri_new.push_back(IndexedTriangle(tri[1], splitind[2], tri[0]));
        break;
      case 5:
        tri_new.push_back(IndexedTriangle(tri[0], splitind[0], splitind[2]));
        tri_new.push_back(IndexedTriangle(splitind[0], tri[2], splitind[2]));
        tri_new.push_back(IndexedTriangle(splitind[0], tri[1], tri[2]));
        break;
      case 6:
        tri_new.push_back(IndexedTriangle(tri[0], tri[1], splitind[2]));
        tri_new.push_back(IndexedTriangle(tri[1], splitind[1], splitind[2]));
        tri_new.push_back(IndexedTriangle(splitind[1], tri[2], splitind[2]));
        break;
      case 7:
        tri_new.push_back(IndexedTriangle(splitind[2], tri[0], splitind[0]));
        tri_new.push_back(IndexedTriangle(splitind[0], tri[1], splitind[1]));
        tri_new.push_back(IndexedTriangle(splitind[1], tri[2], splitind[2]));
        tri_new.push_back(IndexedTriangle(splitind[0], splitind[1], splitind[2]));
        break;
      }
      ind++;
    }

    round++;
  } while (tri_new.size() != triangles.size());
  for (const IndexedTriangle& tri : tri_new) {
    builder.appendPolygon({tri[0], tri[1], tri[2]});
  }
  auto ps = builder.build();

  int done = 0;
  round = 0;
  do {
    done = 0;
    int error;
    auto edge_db = createEdgeDb(ps->indices, error);
    if (error)
      LOG(message_group::Warning,
          "Resulting sphere is not manifold anymore, further processing might be inaccurate");
    for (size_t i = 0; i < ps->indices.size(); i++) {
      auto& tri = ps->indices[i];
      if (tri[0] == tri[1] || tri[0] == tri[2] || tri[1] == tri[2]) continue;
      for (int j = 0; j < 3; j++) {
        int vi1 = tri[j];
        int vi2 = tri[(j + 1) % 3];
        double l1 = (ps->vertices[vi1] - ps->vertices[vi2]).norm();
        EdgeKey ek(tri[j], tri[(j + 1) % 3]);
        if (edge_db.count(ek) != 0) {
          auto ev = edge_db.at(ek);
          int face_o, pos_o;
          if (vi2 > vi1) {
            face_o = ev.faceb;
            pos_o = ev.posb;
          } else {
            face_o = ev.facea;
            pos_o = ev.posa;
          }
          if (face_o == -1 || pos_o == -1) continue;
          auto& tri_oth = ps->indices[face_o];
          double l2 = (ps->vertices[tri[(j + 2) % 3]] - ps->vertices[tri_oth[(pos_o + 2) % 3]]).norm();
          if (l2 < l1) {
            Vector3d norm = calcTriangleNormal(ps->vertices, tri).head<3>();
            Vector3d norm_oth = calcTriangleNormal(ps->vertices, tri_oth).head<3>();

            auto tri_ = tri;
            auto tri_oth_ = tri_oth;

            tri_[(j + 1) % 3] = tri_oth[(pos_o + 2) % 3];
            for (int k = 0; k < 3; k++)
              if (tri_oth[k] == vi1) tri_oth_[k] = tri[(j + 2) % 3];
            // reorganize

            Vector3d norm_ = calcTriangleNormal(ps->vertices, tri_).head<3>();
            Vector3d norm_oth_ = calcTriangleNormal(ps->vertices, tri_oth_).head<3>();

            if (norm.dot(norm_) > 0 && norm_oth.dot(norm_oth_) > 0) {
              tri = tri_;
              tri_oth = tri_oth_;

              for (int k = 0; k < 3; k++) {
                edge_db.erase(EdgeKey(tri[k], tri[(k + 1) % 3]));
                edge_db.erase(EdgeKey(tri_oth[k], tri_oth[(k + 1) % 3]));
              }
              done++;
              break;  // dont proceed with
            }
          }
        }
      }
    }
    for (size_t i = 0; i < ps->indices.size(); i++) {
      auto& tri = ps->indices[i];
      if (tri[0] == tri[1] && tri[0] == tri[2]) {
        ps->indices.erase(ps->indices.begin() + i);
        i--;
      }
    }
    round++;
  } while (done > 0);  //  && round < 3);

  return ps;
}

PyObject *python_sphere(PyObject *self, PyObject *args, PyObject *kwargs)
{
  DECLARE_INSTANCE();

  char *kwlist[] = {"r", "d", "style", NULL};
  double r = NAN;
  PyObject *rp = nullptr;
  double d = NAN;
  PyObject *dp = nullptr;
  const char *style = nullptr;

  double vr = 1;

  auto discretizer = CreateCurveDiscretizer(kwargs);
  auto node = std::make_shared<SphereNode>(instance, discretizer);
  if (!PyArg_ParseTupleAndKeywords(args, kwargs, "|OOs", kwlist, &rp, &dp, &style)) {
    PyErr_SetString(PyExc_TypeError, "Error during parsing sphere(r|d, style)");
    return NULL;
  }
  // d may be a marked value ("10", marked(10)) to make it draggable
  if (dp != nullptr && python_numberval(dp, &d, &(node->dragflags), 2)) {
    PyErr_SetString(PyExc_TypeError, "Error during parsing sphere(r|d, style)");
    return NULL;
  }
  if (rp != nullptr) {
    if (python_numberval(rp, &r, &(node->dragflags), 1)) {
      if (PyFunction_Check(rp)) {
        Py_INCREF(rp);  // kept alive by the node, evaluated later in a worker thread
        node->r_func = rp;
        node->func_hash = python_func_hash(rp);
      }
    }
  }
  if (!isnan(r)) {
    if (r <= 0) {
      PyErr_SetString(PyExc_TypeError, "Parameter r must be positive");
      return NULL;
    }
    vr = r;
    if (!isnan(d)) {
      PyErr_SetString(PyExc_TypeError, "Cant specify r and d at the same time for sphere");
      return NULL;
    }
  }
  if (!isnan(d)) {
    if (d <= 0) {
      PyErr_SetString(PyExc_TypeError, "Parameter d must be positive");
      return NULL;
    }
    vr = d / 2.0;
  }

  node->r = vr;

  if (style != nullptr) {
    if (strcmp(style, "orig") != 0 && strcmp(style, "octa") != 0) {
      PyErr_SetString(PyExc_TypeError,
                      "Unknown value for style parameter, must be \"orig\" or \"octa\"");
      return NULL;
    }
    node->style = style;
  }

  python_retrieve_pyname(node);
  return PyOpenSCADObjectFromNode(&PyOpenSCADType, node);
}

PyObject *python_cylinder(PyObject *self, PyObject *args, PyObject *kwargs)
{
  DECLARE_INSTANCE();

  char *kwlist[] = {"h", "r1", "r2", "center", "r", "d", "d1", "d2", "angle", NULL};
  PyObject *h_ = nullptr;
  PyObject *r_ = nullptr;
  double r1 = NAN;
  double r2 = NAN;
  double d = NAN;
  double d1 = NAN;
  double d2 = NAN;
  double angle = NAN;
  PyObject *r1_ = nullptr, *r2_ = nullptr, *d_ = nullptr, *d1_ = nullptr, *d2_ = nullptr,
           *angle_ = nullptr;

  PyObject *center = NULL;
  double vr1 = 1, vr2 = 1, vh = 1;

  // fn given at the call (not the global one) means the polygon is intended
  const bool explicitSegments =
    kwargs != nullptr && PyDict_Check(kwargs) && PyDict_GetItemString(kwargs, "fn") != nullptr;
  auto discretizer = CreateCurveDiscretizer(kwargs);
  if (!PyArg_ParseTupleAndKeywords(args, kwargs, "|OOOOOOOOO", kwlist, &h_, &r1_, &r2_, &center, &r_,
                                   &d_, &d1_, &d2_, &angle_)) {
    PyErr_SetString(PyExc_TypeError, "Error during parsing cylinder(h,r|r1+r2|d1+d2)");
    return NULL;
  }
  double r = NAN;
  double h = NAN;

  auto node = std::make_shared<CylinderNode>(instance, discretizer);
  node->explicitSegments = explicitSegments;
  python_numberval(r_, &r, &(node->dragflags), CYL_DRAG_R);
  python_numberval(h_, &h, &(node->dragflags), CYL_DRAG_H);
  // These used to be parsed as plain doubles; as objects they may also be
  // marked values ("10", marked(10)), which makes them draggable.
  const struct {
    PyObject *obj;
    double *val;
    int flag;
  } numeric_args[] = {{r1_, &r1, CYL_DRAG_R1}, {r2_, &r2, CYL_DRAG_R2},
                      {d_, &d, CYL_DRAG_D},    {d1_, &d1, CYL_DRAG_D1},
                      {d2_, &d2, CYL_DRAG_D2}, {angle_, &angle, CYL_DRAG_ANGLE}};
  for (const auto& arg : numeric_args) {
    if (arg.obj != nullptr && python_numberval(arg.obj, arg.val, &(node->dragflags), arg.flag)) {
      PyErr_SetString(PyExc_TypeError, "Error during parsing cylinder(h,r|r1+r2|d1+d2)");
      return NULL;
    }
  }

  if (h <= 0) {
    PyErr_SetString(PyExc_TypeError, "Cylinder height must be positive");
    return NULL;
  }
  vh = h;

  if (!isnan(d) && d <= 0) {
    PyErr_SetString(PyExc_TypeError, "Cylinder d must be positive");
    return NULL;
  }
  if (!isnan(r1) && r1 < 0) {
    PyErr_SetString(PyExc_TypeError, "Cylinder r1 must not be negative");
    return NULL;
  }
  if (!isnan(r2) && r2 < 0) {
    PyErr_SetString(PyExc_TypeError, "Cylinder r2 must not be negative");
    return NULL;
  }
  if (!isnan(d1) && d1 < 0) {
    PyErr_SetString(PyExc_TypeError, "Cylinder d1 must not be negative");
    return NULL;
  }
  if (!isnan(d2) && d2 < 0) {
    PyErr_SetString(PyExc_TypeError, "Cylinder d2 must not be negative");
    return NULL;
  }

  if (!isnan(r1) && !isnan(r2)) {
    vr1 = r1;
    vr2 = r2;
  } else if (!isnan(r1) && isnan(r2)) {
    vr1 = r1;
    vr2 = r1;
  } else if (!isnan(d1) && !isnan(d2)) {
    vr1 = d1 / 2.0;
    vr2 = d2 / 2.0;
  } else if (!isnan(r)) {
    vr1 = r;
    vr2 = r;
  } else if (!isnan(d)) {
    vr1 = d / 2.0;
    vr2 = d / 2.0;
  }

  if (!isnan(angle)) node->angle = angle;

  node->r1 = vr1;
  node->r2 = vr2;
  node->h = vh;

  if (center == Py_True) node->center = 1;
  else if (center == Py_False || center == NULL) node->center = 0;
  else {
    PyErr_SetString(PyExc_TypeError, "Unknown Value for center parameter");
    return NULL;
  }

  python_retrieve_pyname(node);
  return PyOpenSCADObjectFromNode(&PyOpenSCADType, node);
}

// Sharpness of a NURBS crease: number >= 0, "sharp" or "smooth".
static bool python_nurbs_sharpness(PyObject *value, double& result, const char *what)
{
  if (PyUnicode_Check(value)) {
    const std::string str = PyUnicode_AsUTF8(value);
    if (str == "sharp") {
      result = NurbsSpec::SHARP;
      return true;
    }
    if (str == "smooth") {
      result = 0.0;
      return true;
    }
  } else if (!PyBool_Check(value) && python_numberval(value, &result, nullptr, 0) == 0 &&
             result >= 0.0) {
    return true;
  }
  PyErr_Format(PyExc_ValueError, "nurbs: %s must be a number >= 0, \"sharp\" or \"smooth\"", what);
  return false;
}

static bool python_nurbs_index(PyObject *value, int& result, const char *what)
{
  long index;
  if (PyBool_Check(value) || python_indexval(value, &index)) {
    PyErr_Format(PyExc_ValueError, "nurbs: %s must be an integer", what);
    return false;
  }
  result = static_cast<int>(index);
  return true;
}

// Parse the nurbs={...} dict of polyhedron(). Only non-default values need to
// be given. Returns false with a Python exception set.
static bool python_parse_nurbs(PyObject *dict, NurbsSpec& spec)
{
  if (!PyDict_Check(dict)) {
    PyErr_SetString(PyExc_TypeError, "nurbs must be a dict");
    return false;
  }
  PyObject *key, *value;
  Py_ssize_t pos = 0;
  while (PyDict_Next(dict, &pos, &key, &value)) {
    if (!PyUnicode_Check(key)) {
      PyErr_SetString(PyExc_TypeError, "nurbs keys must be strings");
      return false;
    }
    const std::string name = PyUnicode_AsUTF8(key);
    if (name == "degree") {
      if (!python_nurbs_index(value, spec.degree, "degree")) return false;
    } else if (name == "level") {
      if (!python_nurbs_index(value, spec.level, "level")) return false;
    } else if (name == "default_crease") {
      if (!python_nurbs_sharpness(value, spec.default_crease, "default_crease")) return false;
    } else if (name == "exact") {
      if (!PyBool_Check(value)) {
        PyErr_SetString(PyExc_ValueError, "nurbs: exact must be True or False");
        return false;
      }
      spec.exact = (value == Py_True);
    } else if (name == "crease") {
      if (!PyDict_Check(value)) {
        PyErr_SetString(PyExc_ValueError, "nurbs: crease must be a dict {(i, j): sharpness}");
        return false;
      }
      PyObject *ekey, *evalue;
      Py_ssize_t epos = 0;
      while (PyDict_Next(value, &epos, &ekey, &evalue)) {
        int a, b;
        if (!python_is_sequence(ekey) || PySequence_Size(ekey) != 2) {
          PyErr_SetString(PyExc_ValueError, "nurbs: crease keys must be vertex index pairs (i, j)");
          return false;
        }
        PyObjectUniquePtr ia(PySequence_GetItem(ekey, 0), &PyObjectDeleter);
        PyObjectUniquePtr ib(PySequence_GetItem(ekey, 1), &PyObjectDeleter);
        if (!python_nurbs_index(ia.get(), a, "crease vertex") ||
            !python_nurbs_index(ib.get(), b, "crease vertex"))
          return false;
        double s;
        if (!python_nurbs_sharpness(evalue, s, "crease")) return false;
        spec.crease[NurbsSpec::edgeKey(a, b)] = s;
      }
    } else if (name == "weight") {
      if (!PyDict_Check(value)) {
        PyErr_SetString(PyExc_ValueError, "nurbs: weight must be a dict {i: weight}");
        return false;
      }
      PyObject *wkey, *wvalue;
      Py_ssize_t wpos = 0;
      while (PyDict_Next(value, &wpos, &wkey, &wvalue)) {
        int v;
        double w;
        if (!python_nurbs_index(wkey, v, "weight vertex")) return false;
        if (PyBool_Check(wvalue) || python_numberval(wvalue, &w, nullptr, 0)) {
          PyErr_SetString(PyExc_ValueError, "nurbs: weight must be a number");
          return false;
        }
        spec.weight[v] = w;
      }
    } else if (name == "corner") {
      if (!python_is_sequence(value)) {
        PyErr_SetString(PyExc_ValueError, "nurbs: corner must be a list of vertex indices");
        return false;
      }
      Py_ssize_t n = PySequence_Size(value);
      for (Py_ssize_t i = 0; i < n; i++) {
        PyObjectUniquePtr item(PySequence_GetItem(value, i), &PyObjectDeleter);
        int v;
        if (!python_nurbs_index(item.get(), v, "corner vertex")) return false;
        spec.corner.push_back(v);
      }
      std::sort(spec.corner.begin(), spec.corner.end());
      spec.corner.erase(std::unique(spec.corner.begin(), spec.corner.end()), spec.corner.end());
    } else {
      PyErr_Format(PyExc_ValueError,
                   "nurbs: unknown key '%s' (allowed: degree, level, default_crease, crease, weight, "
                   "corner, exact)",
                   name.c_str());
      return false;
    }
  }
  return true;
}

PyObject *python_polyhedron(PyObject *self, PyObject *args, PyObject *kwargs)
{
  DECLARE_INSTANCE();
  auto node = std::make_shared<PolyhedronNode>(instance);
  node->fix_orientation = true;
  // fn/fa/fs only matter with nurbs=, they set the automatic mesh level
  node->discretizer = CreateCurveDiscretizer(kwargs);

  char *kwlist[] = {"points", "faces", "convexity", "triangles", "colors", "nurbs", NULL};
  PyObject *points = NULL;
  PyObject *faces = NULL;
  int convexity = 2;
  PyObject *triangles = NULL;
  PyObject *colors = NULL;
  PyObject *nurbs = NULL;

  PyObject *element;
  Vector3d point;

  // Accept lists, tuples or NumPy arrays for every array-like argument, so
  // the parse format is plain `O` and the type is validated below.
  if (!PyArg_ParseTupleAndKeywords(args, kwargs, "OO|iOOO", kwlist, &points, &faces, &convexity,
                                   &triangles, &colors, &nurbs)) {
    PyErr_SetString(
      PyExc_TypeError,
      "Error during parsing polyhedron(points, faces, convexity, triangles, colors, nurbs)");
    return NULL;
  }

  if (points != NULL && python_is_sequence(points)) {
    // Accept a list/tuple/NumPy array of coordinates; each point must have
    // exactly 3 components for a polyhedron.
    PyObject *seq = PySequence_Fast(points, "expected a list of coordinates");
    if (seq == NULL) {
      PyErr_SetString(PyExc_TypeError, "Polyhedron Points must be a list of coordinates");
      return NULL;
    }
    Py_ssize_t npoints = PySequence_Fast_GET_SIZE(seq);
    if (npoints == 0) {
      Py_DECREF(seq);
      PyErr_SetString(PyExc_TypeError, "There must at least be one point in the polyhedron");
      return NULL;
    }
    for (Py_ssize_t i = 0; i < npoints; i++) {
      element = PySequence_Fast_GET_ITEM(seq, i);
      int pointflags = 0;  // marked coordinates make the vertex draggable
      if (!python_is_sequence(element) ||
          python_vectorval(element, 3, 3, &point[0], &point[1], &point[2], nullptr, &pointflags)) {
        Py_DECREF(seq);
        PyErr_SetString(PyExc_TypeError, "Coordinate must exactly contain 3 numbers");
        return NULL;
      }
      node->points.push_back(point);
      node->point_dragflags.push_back(pointflags);
    }
    Py_DECREF(seq);
  } else {
    PyErr_SetString(PyExc_TypeError, "Polyhedron Points must be a list of coordinates");
    return NULL;
  }

  if (triangles != NULL) {
    faces = triangles;
    //	LOG(message_group::Deprecated, inst->location(), parameters.documentRoot(),
    //"polyhedron(triangles=[]) will be removed in future releases. Use polyhedron(faces=[]) instead.");
  }

  if (faces != NULL && python_is_sequence(faces)) {
    PyObject *seq = PySequence_Fast(faces, "expected a list of faces");
    if (seq == NULL) {
      PyErr_SetString(PyExc_TypeError, "Polyhedron faces must be a list of indices");
      return NULL;
    }
    Py_ssize_t nfaces = PySequence_Fast_GET_SIZE(seq);
    if (nfaces == 0) {
      Py_DECREF(seq);
      PyErr_SetString(PyExc_TypeError, "must specify at least 1 face");
      return NULL;
    }
    for (Py_ssize_t i = 0; i < nfaces; i++) {
      element = PySequence_Fast_GET_ITEM(seq, i);
      if (python_is_sequence(element)) {
        PyObject *fseq = PySequence_Fast(element, "expected a list of indices");
        if (fseq == NULL) {
          Py_DECREF(seq);
          PyErr_SetString(PyExc_TypeError, "Polyhedron Face must be a list of indices");
          return NULL;
        }
        IndexedFace face;
        Py_ssize_t nind = PySequence_Fast_GET_SIZE(fseq);
        for (Py_ssize_t j = 0; j < nind; j++) {
          long pointIndex;
          if (python_indexval(PySequence_Fast_GET_ITEM(fseq, j), &pointIndex)) {
            Py_DECREF(fseq);
            Py_DECREF(seq);
            PyErr_SetString(PyExc_TypeError, "Polyhedron Point Index must be an integer");
            return NULL;
          }
          if (pointIndex < 0 || pointIndex >= static_cast<long>(node->points.size())) {
            Py_DECREF(fseq);
            Py_DECREF(seq);
            PyErr_SetString(PyExc_TypeError, "Polyhedron Point Index out of range");
            return NULL;
          }
          face.push_back(pointIndex);
        }
        Py_DECREF(fseq);
        if (face.size() >= 3) {
          node->faces.push_back(std::move(face));
        } else {
          Py_DECREF(seq);
          PyErr_SetString(PyExc_TypeError, "Polyhedron Face must specify at least 3 indices");
          return NULL;
        }

      } else {
        Py_DECREF(seq);
        PyErr_SetString(PyExc_TypeError, "Polyhedron Face must be a list of indices");
        return NULL;
      }
    }
    Py_DECREF(seq);
  } else {
    PyErr_SetString(PyExc_TypeError, "Polyhedron faces must be a list of indices");
    return NULL;
  }

  if (colors != NULL && python_is_sequence(colors)) {
    PyObject *seq = PySequence_Fast(colors, "expected a list of colors");
    if (seq == NULL) {
      PyErr_SetString(PyExc_TypeError, "Face Color must be a list with 3 values");
      return NULL;
    }
    if ((size_t)PySequence_Fast_GET_SIZE(seq) != node->faces.size()) {
      Py_DECREF(seq);
      PyErr_SetString(PyExc_TypeError, "when specified must match number of faces");
      return NULL;
    }
    for (Py_ssize_t i = 0; i < PySequence_Fast_GET_SIZE(seq); i++) {
      element = PySequence_Fast_GET_ITEM(seq, i);
      // python_vectorval() writes doubles; Vector4f stores floats.
      double r, g, b;
      if (python_is_sequence(element) &&
          python_vectorval(element, 3, 3, &r, &g, &b, nullptr, nullptr) == 0) {
        Vector4f color(r, g, b, 1.0);
        int colind = -1;
        int ind = 0;
        for (auto& c : node->colors) {
          if (c == color) {
            colind = ind;
            break;
          }
          ind++;
        }
        if (colind == -1) {
          colind = node->colors.size();
          node->colors.push_back(color);
        }
        node->color_indices.push_back(colind);
      } else {
        Py_DECREF(seq);
        PyErr_SetString(PyExc_TypeError, "Face Color must be a list with 3 values");
        return NULL;
      }
    }
    Py_DECREF(seq);
  }

  node->convexity = convexity;
  if (node->convexity < 1) node->convexity = 1;

  if (nurbs != NULL && nurbs != Py_None) {
    nurbs::NurbsCage cage;
    if (!python_parse_nurbs(nurbs, cage.spec)) return NULL;
    cage.points = node->points;
    for (const auto& face : node->faces) cage.faces.emplace_back(face.begin(), face.end());
    const std::string error = nurbs::validate(cage);
    if (!error.empty()) {
      PyErr_SetString(PyExc_ValueError, error.c_str());
      return NULL;
    }
    const nurbs::CageAnalysis analysis = nurbs::analyze(cage);
    if (!analysis.isExact()) {
      if (cage.spec.exact) {
        PyErr_SetString(PyExc_ValueError, ("nurbs: exact=True, but " + analysis.summary()).c_str());
        return NULL;
      }
      LOG(message_group::NONE, "polyhedron: %1$s", analysis.summary());
    }
    node->nurbs = std::make_shared<const NurbsSpec>(std::move(cage.spec));
  }

  python_retrieve_pyname(node);
  return PyOpenSCADObjectFromNode(&PyOpenSCADType, node);
}

// ---- nurbs_surface() / nurbs_patches() ----

static bool python_nurbs_number(PyObject *obj, double& value, const char *what)
{
  if (PyBool_Check(obj) || python_numberval(obj, &value, nullptr, 0)) {
    PyErr_Format(PyExc_ValueError, "nurbs_surface: %s must contain numbers", what);
    return false;
  }
  return true;
}

static bool python_nurbs_list(PyObject *obj, std::vector<double>& out, const char *what)
{
  if (!python_is_sequence(obj)) {
    PyErr_Format(PyExc_ValueError, "nurbs_surface: %s must be a list", what);
    return false;
  }
  const Py_ssize_t n = PySequence_Size(obj);
  for (Py_ssize_t i = 0; i < n; i++) {
    PyObjectUniquePtr item(PySequence_GetItem(obj, i), &PyObjectDeleter);
    double v;
    if (!python_nurbs_number(item.get(), v, what)) return false;
    out.push_back(v);
  }
  return true;
}

// int or (int, int)
static bool python_nurbs_pair(PyObject *obj, int& a, int& b, const char *what)
{
  long v;
  if (!PyBool_Check(obj) && !python_indexval(obj, &v)) {
    a = b = static_cast<int>(v);
    return true;
  }
  std::vector<double> pair;
  if (python_is_sequence(obj) && PySequence_Size(obj) == 2 && python_nurbs_list(obj, pair, what)) {
    a = static_cast<int>(pair[0]);
    b = static_cast<int>(pair[1]);
    return true;
  }
  PyErr_Clear();
  PyErr_Format(PyExc_ValueError, "nurbs_surface: %s must be an integer or a pair of integers", what);
  return false;
}

PyObject *python_nurbs_surface(PyObject *self, PyObject *args, PyObject *kwargs)
{
  DECLARE_INSTANCE();
  char *kwlist[] = {"ctrl",     "weights", "knots_u", "knots_v", "degree",
                    "segments", "face",    "exact",   NULL};
  PyObject *ctrl = NULL, *weights = NULL, *knots_u = NULL, *knots_v = NULL;
  PyObject *degree = NULL, *segments = NULL, *face = NULL, *exact = NULL;
  if (!PyArg_ParseTupleAndKeywords(args, kwargs, "O|OOOOOOO", kwlist, &ctrl, &weights, &knots_u,
                                   &knots_v, &degree, &segments, &face, &exact)) {
    PyErr_SetString(
      PyExc_TypeError,
      "Error during parsing nurbs_surface(ctrl, weights, knots_u, knots_v, degree, segments)");
    return NULL;
  }
  (void)face;  // accepted so that nurbs_surface(**patch) works
  (void)exact;

  nurbs::NurbsPatch patch;
  if (!python_is_sequence(ctrl)) {
    PyErr_SetString(PyExc_ValueError, "nurbs_surface: ctrl must be a list of rows of points");
    return NULL;
  }
  const Py_ssize_t n = PySequence_Size(ctrl);
  for (Py_ssize_t i = 0; i < n; i++) {
    PyObjectUniquePtr row(PySequence_GetItem(ctrl, i), &PyObjectDeleter);
    if (!python_is_sequence(row.get())) {
      PyErr_SetString(PyExc_ValueError, "nurbs_surface: ctrl must be a list of rows of points");
      return NULL;
    }
    std::vector<Vector3d> pts;
    const Py_ssize_t m = PySequence_Size(row.get());
    for (Py_ssize_t j = 0; j < m; j++) {
      PyObjectUniquePtr pt(PySequence_GetItem(row.get(), j), &PyObjectDeleter);
      std::vector<double> xyz;
      if (!python_nurbs_list(pt.get(), xyz, "ctrl") || xyz.size() != 3) {
        PyErr_Clear();
        PyErr_SetString(PyExc_ValueError, "nurbs_surface: every control point needs 3 coordinates");
        return NULL;
      }
      pts.emplace_back(xyz[0], xyz[1], xyz[2]);
    }
    patch.ctrl.push_back(std::move(pts));
  }
  const int rows = static_cast<int>(patch.ctrl.size());
  const int cols = rows > 0 ? static_cast<int>(patch.ctrl[0].size()) : 0;

  patch.degree_u = patch.degree_v = 3;
  if (degree != NULL && !python_nurbs_pair(degree, patch.degree_u, patch.degree_v, "degree"))
    return NULL;
  if (degree == NULL) {  // default: cubic, or lower if there are not enough points
    patch.degree_u = std::min(3, std::max(1, rows - 1));
    patch.degree_v = std::min(3, std::max(1, cols - 1));
  }
  int seg_u = 8, seg_v = 8;
  if (segments != NULL && !python_nurbs_pair(segments, seg_u, seg_v, "segments")) return NULL;

  if (weights != NULL && weights != Py_None) {
    if (!python_is_sequence(weights)) {
      PyErr_SetString(PyExc_ValueError, "nurbs_surface: weights must have the shape of ctrl");
      return NULL;
    }
    const Py_ssize_t wn = PySequence_Size(weights);
    for (Py_ssize_t i = 0; i < wn; i++) {
      PyObjectUniquePtr row(PySequence_GetItem(weights, i), &PyObjectDeleter);
      std::vector<double> w;
      if (!python_nurbs_list(row.get(), w, "weights")) return NULL;
      patch.weights.push_back(std::move(w));
    }
  } else {
    patch.weights.assign(rows, std::vector<double>(cols, 1.0));
  }
  if (knots_u != NULL && knots_u != Py_None) {
    if (!python_nurbs_list(knots_u, patch.knots_u, "knots_u")) return NULL;
  } else {
    patch.knots_u = nurbs::clampedKnots(rows, patch.degree_u);
  }
  if (knots_v != NULL && knots_v != Py_None) {
    if (!python_nurbs_list(knots_v, patch.knots_v, "knots_v")) return NULL;
  } else {
    patch.knots_v = nurbs::clampedKnots(cols, patch.degree_v);
  }

  const std::string error = nurbs::validate(patch);
  if (!error.empty()) {
    PyErr_SetString(PyExc_ValueError, error.c_str());
    return NULL;
  }

  std::vector<Vector3d> points;
  std::vector<std::vector<int>> faces;
  nurbs::tessellate(patch, seg_u, seg_v, points, faces);

  auto node = std::make_shared<PolyhedronNode>(instance);
  node->points = std::move(points);
  for (const auto& f : faces) node->faces.emplace_back(f.begin(), f.end());
  node->convexity = 2;
  node->nurbs_patch = std::make_shared<const nurbs::NurbsPatch>(std::move(patch));
  python_retrieve_pyname(node);
  return PyOpenSCADObjectFromNode(&PyOpenSCADType, node);
}

static PyObject *python_nurbs_patches_core(PyObject *obj, int level, int segments)
{
  PyObject *dummydict = nullptr;
  std::shared_ptr<AbstractNode> anode = PyOpenSCADObjectToNode(obj, &dummydict);
  auto poly = std::dynamic_pointer_cast<PolyhedronNode>(anode);
  if (!poly || !poly->nurbs) {
    PyErr_SetString(
      PyExc_TypeError,
      "nurbs_patches: object must be a polyhedron created with nurbs= (no transformations)");
    return NULL;
  }
  nurbs::NurbsCage cage;
  cage.points = poly->points;
  for (const auto& face : poly->faces) cage.faces.emplace_back(face.begin(), face.end());
  if (polyhedron_inside_out(cage.points, cage.faces)) {  // same as PolyhedronNode::createGeometry
    for (auto& face : cage.faces) std::reverse(face.begin(), face.end());
  }
  cage.spec = *poly->nurbs;
  if (level <= 0) level = cage.spec.level > 0 ? cage.spec.level : 2;

  const std::vector<nurbs::NurbsPatch> patches = nurbs::extractPatches(cage, level);

  auto floatList = [](const std::vector<double>& v) {
    PyObject *list = PyList_New(v.size());
    for (size_t i = 0; i < v.size(); i++) PyList_SetItem(list, i, PyFloat_FromDouble(v[i]));
    return list;
  };
  PyObject *result = PyList_New(patches.size());
  for (size_t k = 0; k < patches.size(); k++) {
    const nurbs::NurbsPatch& p = patches[k];
    PyObject *ctrl = PyList_New(p.ctrl.size());
    PyObject *weights = PyList_New(p.ctrl.size());
    for (size_t i = 0; i < p.ctrl.size(); i++) {
      PyObject *row = PyList_New(p.ctrl[i].size());
      for (size_t j = 0; j < p.ctrl[i].size(); j++) {
        const Vector3d& c = p.ctrl[i][j];
        PyList_SetItem(row, j, floatList({c[0], c[1], c[2]}));
      }
      PyList_SetItem(ctrl, i, row);
      PyList_SetItem(weights, i, floatList(p.weights[i]));
    }
    PyObject *dict = PyDict_New();
    auto set = [&](const char *key, PyObject *value) {
      PyDict_SetItemString(dict, key, value);
      Py_DECREF(value);
    };
    set("face", PyLong_FromLong(p.face));
    set("degree", Py_BuildValue("(ii)", p.degree_u, p.degree_v));
    set("ctrl", ctrl);
    set("weights", weights);
    set("knots_u", floatList(p.knots_u));
    set("knots_v", floatList(p.knots_v));
    set("exact", PyBool_FromLong(p.exact));
    set("segments", PyLong_FromLong(segments));
    PyList_SetItem(result, k, dict);
  }
  return result;
}

PyObject *python_nurbs_patches(PyObject *self, PyObject *args, PyObject *kwargs)
{
  char *kwlist[] = {"obj", "level", "segments", NULL};
  PyObject *obj = NULL;
  int level = 0, segments = 8;
  if (!PyArg_ParseTupleAndKeywords(args, kwargs, "O|ii", kwlist, &obj, &level, &segments)) {
    PyErr_SetString(PyExc_TypeError, "Error during parsing nurbs_patches(obj, level, segments)");
    return NULL;
  }
  return python_nurbs_patches_core(obj, level, segments);
}

PyObject *python_oo_nurbs_patches(PyObject *obj, PyObject *args, PyObject *kwargs)
{
  char *kwlist[] = {"level", "segments", NULL};
  int level = 0, segments = 8;
  if (!PyArg_ParseTupleAndKeywords(args, kwargs, "|ii", kwlist, &level, &segments)) {
    PyErr_SetString(PyExc_TypeError, "Error during parsing nurbs_patches(level, segments)");
    return NULL;
  }
  return python_nurbs_patches_core(obj, level, segments);
}

#ifdef ENABLE_LIBFIVE
PyObject *python_frep(PyObject *self, PyObject *args, PyObject *kwargs)
{
  DECLARE_INSTANCE();
  auto node = std::make_shared<FrepNode>(instance);
  PyObject *expression = NULL;
  PyObject *bmin = NULL, *bmax = NULL;
  double res = 10;

  char *kwlist[] = {"exp", "min", "max", "res", NULL};

  if (!PyArg_ParseTupleAndKeywords(args, kwargs, "OOO|d", kwlist, &expression, &bmin, &bmax, &res))
    return NULL;

  python_vectorval(bmin, 3, 3, &(node->x1), &(node->y1), &(node->z1));
  python_vectorval(bmax, 3, 3, &(node->x2), &(node->y2), &(node->z2));
  node->res = res;

  if (expression->ob_type == &PyDataType) {
    node->expression = expression;
  } else if (expression->ob_type == &PyFunction_Type) {
    node->expression = expression;
  } else {
    PyErr_SetString(PyExc_TypeError, "Unknown frep expression type\n");
    return NULL;
  }

  python_retrieve_pyname(node);
  return PyOpenSCADObjectFromNode(&PyOpenSCADType, node);
}

PyObject *python_ifrep(PyObject *self, PyObject *args, PyObject *kwargs)
{
  DECLARE_INSTANCE();
  PyObject *object = NULL;
  PyObject *dummydict = nullptr;

  char *kwlist[] = {"obj", nullptr};
  std::shared_ptr<AbstractNode> child;

  if (!PyArg_ParseTupleAndKeywords(args, kwargs, "O!", kwlist, &PyOpenSCADType, &object)) return NULL;

  child = PyOpenSCADObjectToNodeMulti(object, &dummydict);
  auto dummydict_owner = py_owned(dummydict);
  if (child == nullptr) return propagate_or_typeerror("Invalid type for Object in ifrep");

  // Evaluate the whole subtree (CSG, transformations, ...), like mesh() does,
  // so any 3D solid can be converted, not only primitives.
  Tree tree(child, "");
  GeometryEvaluator geomevaluator(tree);
  std::shared_ptr<const Geometry> geom = geomevaluator.evaluateGeometry(*tree.root(), true);
  if (PyErr_Occurred()) return nullptr;
  std::shared_ptr<const PolySet> ps = PolySetUtils::getGeometryAsPolySet(geom);
  if (ps == nullptr || ps->getDimension() != 3) {
    PyErr_SetString(PyExc_TypeError, "ifrep() expects a 3D solid");
    return nullptr;
  }

  return ifrep(ps);
}

#endif

PyObject *python_square(PyObject *self, PyObject *args, PyObject *kwargs)
{
  DECLARE_INSTANCE();
  auto node = std::make_shared<SquareNode>(instance);

  char *kwlist[] = {"dim", "center", NULL};
  PyObject *dim = NULL;

  PyObject *center = NULL;
  double z = NAN;

  if (!PyArg_ParseTupleAndKeywords(args, kwargs, "|OO", kwlist, &dim, &center)) {
    PyErr_SetString(PyExc_TypeError, "Error during parsing square(dim)");
    return NULL;
  }
  if (dim != NULL) {
    if (python_vectorval(dim, 2, 2, &(node->x), &(node->y), &z)) {
      PyErr_SetString(PyExc_TypeError, "Invalid Square dimensions");
      return NULL;
    }
  }
  if (center == Py_True) node->center = 1;
  else if (center == Py_False || center == NULL) node->center = 0;
  else {
    PyErr_SetString(PyExc_TypeError, "Unknown Value for center parameter");
    return NULL;
  }

  python_retrieve_pyname(node);
  return PyOpenSCADObjectFromNode(&PyOpenSCADType, node);
}

PyObject *python_circle(PyObject *self, PyObject *args, PyObject *kwargs)
{
  DECLARE_INSTANCE();

  char *kwlist[] = {"r", "d", "angle", NULL};
  double r = NAN;
  double d = NAN;
  double angle = NAN;
  double vr = 1;

  // fn given at the call (not the global one) means the polygon is intended
  const bool explicitSegments =
    kwargs != nullptr && PyDict_Check(kwargs) && PyDict_GetItemString(kwargs, "fn") != nullptr;
  auto discretizer = CreateCurveDiscretizer(kwargs);
  if (!PyArg_ParseTupleAndKeywords(args, kwargs, "|ddd", kwlist, &r, &d, &angle)) {
    PyErr_SetString(PyExc_TypeError, "Error during parsing circle(r|d)");
    return NULL;
  }

  if (!isnan(r)) {
    if (r <= 0) {
      PyErr_SetString(PyExc_TypeError, "Parameter r must be positive");
      return NULL;
    }
    vr = r;
    if (!isnan(d)) {
      PyErr_SetString(PyExc_TypeError, "Cant specify r and d at the same time for circle");
      return NULL;
    }
  }
  if (!isnan(d)) {
    if (d <= 0) {
      PyErr_SetString(PyExc_TypeError, "Parameter d must be positive");
      return NULL;
    }
    vr = d / 2.0;
  }

  auto node = std::make_shared<CircleNode>(instance, discretizer);
  node->explicitSegments = explicitSegments;

  if (!isnan(angle)) node->angle = angle;

  node->r = vr;

  python_retrieve_pyname(node);
  return PyOpenSCADObjectFromNode(&PyOpenSCADType, node);
}

PyObject *python_polygon(PyObject *self, PyObject *args, PyObject *kwargs)
{
  DECLARE_INSTANCE();
  auto node = std::make_shared<PolygonNode>(instance, CreateCurveDiscretizer(kwargs));

  char *kwlist[] = {"points", "paths", "convexity", NULL};
  PyObject *pypoints = NULL;
  PyObject *pypaths = NULL;
  int convexity = 2;

  // Accept lists, tuples or NumPy arrays; type is validated by
  // python_to2dvarpointlist() / python_to2dintlist() below.
  if (!PyArg_ParseTupleAndKeywords(args, kwargs, "O|Oi", kwlist, &pypoints, &pypaths, &convexity)) {
    PyErr_SetString(PyExc_TypeError, "Error during parsing polygon(points,paths)");
    return NULL;
  }

  std::vector<Vector3d> points = python_to2dvarpointlist(pypoints);
  if (points.size() == 0) {
    return NULL;
  }

  node->points = points;

  std::vector<std::vector<size_t>> paths = python_to2dintlist(pypaths);
  if (PyErr_Occurred()) return NULL;
  node->paths = paths;

  node->convexity = convexity;
  if (node->convexity < 1) node->convexity = 1;

  python_retrieve_pyname(node);
  return PyOpenSCADObjectFromNode(&PyOpenSCADType, node);
}

PyObject *python_polyline(PyObject *self, PyObject *args, PyObject *kwargs)
{
  DECLARE_INSTANCE();
  auto node = std::make_shared<PolylineNode>(instance, CreateCurveDiscretizer(kwargs));

  char *kwlist[] = {"points", NULL};
  PyObject *pypoints = NULL;

  if (!PyArg_ParseTupleAndKeywords(args, kwargs, "O", kwlist, &pypoints)) {
    PyErr_SetString(PyExc_TypeError, "Error during parsing polyline(points,paths)");
    return NULL;
  }

  std::vector<Vector3d> points = python_to2dvarpointlist(pypoints);
  if (points.size() == 0) {
    return NULL;
  }

  node->points = points;

  python_retrieve_pyname(node);
  return PyOpenSCADObjectFromNode(&PyOpenSCADType, node);
}

PyObject *python_spline(PyObject *self, PyObject *args, PyObject *kwargs)
{
  DECLARE_INSTANCE();
  auto node = std::make_shared<SplineNode>(instance);

  char *kwlist[] = {"points", "fn", "fa", "fs", NULL};
  PyObject *points = NULL;
  double fn = 0, fa = 0, fs = 0;

  if (!PyArg_ParseTupleAndKeywords(args, kwargs, "O|ddd", kwlist, &points, &fn, &fa, &fs)) {
    PyErr_SetString(PyExc_TypeError, "Error during parsing spline(points)");
    return NULL;
  }

  if (points != NULL && python_is_sequence(points)) {
    PyObject *seq = PySequence_Fast(points, "expected a list of coordinates");
    if (seq == NULL) {
      PyErr_SetString(PyExc_TypeError, "Polygon points must be a list of coordinates");
      return NULL;
    }
    Py_ssize_t npoints = PySequence_Fast_GET_SIZE(seq);
    if (npoints == 0) {
      Py_DECREF(seq);
      PyErr_SetString(PyExc_TypeError, "There must at least be one point in the polygon");
      return NULL;
    }
    for (Py_ssize_t i = 0; i < npoints; i++) {
      PyObject *element = PySequence_Fast_GET_ITEM(seq, i);
      double x, y;
      if (!python_is_sequence(element) ||
          python_vectorval(element, 2, 2, &x, &y, nullptr, nullptr, nullptr)) {
        Py_DECREF(seq);
        PyErr_SetString(PyExc_TypeError, "Coordinate must exactly contain 2 numbers");
        return NULL;
      }
      node->points.push_back(Vector2d(x, y));
    }
    Py_DECREF(seq);
  } else {
    PyErr_SetString(PyExc_TypeError, "Polygon points must be a list of coordinates");
    return NULL;
  }
  node->fn = fn;
  node->fa = fa;
  node->fs = fs;

  python_retrieve_pyname(node);
  return PyOpenSCADObjectFromNode(&PyOpenSCADType, node);
}

std::optional<std::string> to_optional_string(const char *ptr)
{
  if (ptr != nullptr) {
    return std::string(ptr);
  }
  return {};
}

PyObject *python_text(PyObject *self, PyObject *args, PyObject *kwargs)
{
  DECLARE_INSTANCE();
  char *kwlist[] = {"text",     "size",   "font",   "spacing", "direction",
                    "language", "script", "halign", "valign",  NULL};

  double size = 1.0, spacing = 1.0;

  const char *text = "", *font = NULL, *direction = "ltr", *language = "en", *script = "latin",
             *valign = "baseline", *halign = "left";

  auto discretizer = CreateCurveDiscretizer(kwargs);
  if (!PyArg_ParseTupleAndKeywords(args, kwargs, "s|dsdsssss", kwlist, &text, &size, &font, &spacing,
                                   &direction, &language, &script, &halign, &valign)) {
    PyErr_SetString(PyExc_TypeError, "Error during parsing text(string, ...))");
    return NULL;
  }

  auto node = std::make_shared<TextNode>(
    instance, FreetypeRenderer::Params(FreetypeRenderer::Params::ParamsOptions{
                .curve_discretizer = std::make_shared<CurveDiscretizer>(discretizer),
                .size = size,
                .spacing = spacing,
                .text = to_optional_string(text),
                .font = to_optional_string(font),
                .direction = to_optional_string(direction),
                .language = to_optional_string(language),
                .script = to_optional_string(script),
                .halign = to_optional_string(halign),
                .valign = to_optional_string(valign),
                .loc = instance->location(),
              }));

  node->params.detect_properties();

  return PyOpenSCADObjectFromNode(&PyOpenSCADType, node);
}

PyObject *python_textmetrics(PyObject *self, PyObject *args, PyObject *kwargs)
{
  DECLARE_INSTANCE();
  char *kwlist[] = {"text",     "size",   "font",   "spacing", "direction",
                    "language", "script", "halign", "valign",  NULL};

  double size = 1.0, spacing = 1.0;

  const char *text = "", *font = NULL, *direction = "ltr", *language = "en", *script = "latin",
             *valign = "baseline", *halign = "left";

  if (!PyArg_ParseTupleAndKeywords(args, kwargs, "s|dsdsssss", kwlist, &text, &size, &font, &spacing,
                                   &direction, &language, &script, &valign, &halign)) {
    PyErr_SetString(PyExc_TypeError, "Error during parsing textmetrics");
    return NULL;
  }

  FreetypeRenderer::Params ftparams(FreetypeRenderer::Params::ParamsOptions{
    .curve_discretizer = {},
    .size = size,
    .spacing = spacing,
    .text = to_optional_string(text),
    .font = to_optional_string(font),
    .direction = to_optional_string(direction),
    .language = to_optional_string(language),
    .script = to_optional_string(script),
    .halign = to_optional_string(halign),
    .valign = to_optional_string(valign),
    .loc = instance->location(),
  });

  FreetypeRenderer::TextMetrics metrics(ftparams);
  if (!metrics.ok) {
    PyErr_SetString(PyExc_TypeError, "Invalid Metric");
    return NULL;
  }
  PyObject *offset = PyList_New(2);
  PyList_SetItem(offset, 0, PyFloat_FromDouble(metrics.x_offset));
  PyList_SetItem(offset, 1, PyFloat_FromDouble(metrics.y_offset));

  PyObject *advance = PyList_New(2);
  PyList_SetItem(advance, 0, PyFloat_FromDouble(metrics.advance_x));
  PyList_SetItem(advance, 1, PyFloat_FromDouble(metrics.advance_y));

  PyObject *position = PyList_New(2);
  PyList_SetItem(position, 0, PyFloat_FromDouble(metrics.bbox_x));
  PyList_SetItem(position, 1, PyFloat_FromDouble(metrics.bbox_y));

  PyObject *dims = PyList_New(2);
  PyList_SetItem(dims, 0, PyFloat_FromDouble(metrics.bbox_w));
  PyList_SetItem(dims, 1, PyFloat_FromDouble(metrics.bbox_h));

  PyObject *dict;
  dict = PyDict_New();
  PyDict_SetItemString(dict, "ascent", PyFloat_FromDouble(metrics.ascent));
  PyDict_SetItemString(dict, "descent", PyFloat_FromDouble(metrics.descent));
  PyDict_SetItemString(dict, "offset", offset);
  PyDict_SetItemString(dict, "advance", advance);
  PyDict_SetItemString(dict, "position", position);
  PyDict_SetItemString(dict, "size", dims);
  return (PyObject *)dict;
}

int sheetCalcIndInt(PyObject *func, double i, double j, Vector3d& pos)
{
  PyGILState_STATE gstate = PyGILState_Ensure();

  PyObject *iobj = PyFloat_FromDouble(i);
  PyObject *jobj = PyFloat_FromDouble(j);
  PyObject *args = PyTuple_Pack(2, iobj, jobj);
  Py_DECREF(iobj);
  Py_DECREF(jobj);

  PyObject *pos_p = PyObject_CallObject(func, args);
  Py_DECREF(args);

  if (pos_p == nullptr) {
    std::string errorstr;
    python_catch_error(errorstr);
    PyErr_SetString(PyExc_TypeError, errorstr.c_str());
    LOG(message_group::Error, errorstr.c_str());
    PyGILState_Release(gstate);
    return 1;
  }
  int result = python_vectorval(pos_p, 3, 3, &pos[0], &pos[1], &pos[2], nullptr, nullptr);
  Py_DECREF(pos_p);
  PyGILState_Release(gstate);
  return result;
}

int sheetCalcInd(PolySetBuilder& builder, std::vector<Vector3d>& vertices, std::vector<double>& istore,
                 std::vector<double>& jstore, PyObject *func, double i, double j)
{
  Vector3d pos;
  if (sheetCalcIndInt(func, i, j, pos)) return -1;
  //  printf("pos %g/%g/%g\n", pos[0], pos[1], pos[2]);
  unsigned int ind = builder.vertexIndex(pos);
  if (ind == vertices.size()) {
    vertices.push_back(pos);
    istore.push_back(i);
    jstore.push_back(j);
  }
  return ind;
}

std::unique_ptr<const Geometry> sheetCreateFuncGeometry(void *funcptr, double imin, double imax,
                                                        double jmin, double jmax, double fs, bool ispan,
                                                        bool jspan)
{
  PyObject *func = (PyObject *)funcptr;
  std::unordered_map<SphereEdgeDb, int, boost::hash<SphereEdgeDb>> edges;

  PolySetBuilder builder;
  std::vector<Vector3d> vertices;
  std::vector<double> istore;
  std::vector<double> jstore;
  //
  int ind11, ind21, ind12, ind22;

  ind11 = sheetCalcInd(builder, vertices, istore, jstore, func, imin, jmin);
  ind12 = sheetCalcInd(builder, vertices, istore, jstore, func, imin, jmax);
  ind21 = sheetCalcInd(builder, vertices, istore, jstore, func, imax, jmin);
  ind22 = sheetCalcInd(builder, vertices, istore, jstore, func, imax, jmax);
  if (ind11 < 0 || ind12 < 0 || ind21 < 0 || ind22 < 0) return builder.build();

  std::vector<IndexedTriangle> triangles;
  std::vector<IndexedTriangle> tri_new;
  tri_new.push_back(IndexedTriangle(ind11, ind21, ind22));
  tri_new.push_back(IndexedTriangle(ind11, ind22, ind12));
  int round = 0;
  unsigned int i1, i2, imid;
  Vector3d p1, p2, p3, pmin, pmax, pmid, pmid_test, dir1, dir2;
  double dist, ang;
  do {
    triangles = tri_new;
    if (round >= 15) break;  // emergency stop for non-continous models
    tri_new.clear();
    std::vector<int> midinds;
    for (const IndexedTriangle& tri : triangles) {
      int zeroang = 0;
      unsigned int midind = -1;
      for (int i = 0; i < 3; i++) {
        i1 = tri[i];
        i2 = tri[(i + 1) % 3];
        SphereEdgeDb edge(i1, i2);
        if (edges.count(edge) > 0) continue;
        dist = (vertices[i1] - vertices[i2]).norm();
        if (dist < fs && round > 2) continue;
        p1 = vertices[i1];
        p2 = vertices[i2];
        double i_mid = (istore[i1] + istore[i2]) / 2.0;
        double j_mid = (jstore[i1] + jstore[i2]) / 2.0;
        if (sheetCalcIndInt(func, i_mid, j_mid, pmid)) return builder.build();
        dir1 = (pmid - p1).normalized();
        dir2 = (p2 - pmid).normalized();
        ang = acos(dir1.dot(dir2));
        imid = builder.vertexIndex(pmid);
        if (imid == vertices.size()) {
          vertices.push_back(pmid);
          istore.push_back(i_mid);
          jstore.push_back(j_mid);
        }
        if (ang < 0.001 && round > 2) {
          zeroang++;
          continue;
        }
        edges[edge] = imid;
      }
      if (zeroang == 3) {
        p1 = vertices[tri[0]];
        p2 = vertices[tri[1]];
        p3 = vertices[tri[2]];
        double i_mid = (istore[tri[0]] + istore[tri[1]] + istore[tri[2]]) / 3.0;
        double j_mid = (jstore[tri[0]] + jstore[tri[1]] + jstore[tri[2]]) / 3.0;

        if (sheetCalcIndInt(func, i_mid, j_mid, pmid)) return builder.build();
        Vector4d norm = calcTriangleNormal(vertices, {tri[0], tri[1], tri[2]});
        if (fabs(pmid.dot(norm.head<3>()) - norm[3]) > 1e-3) {
          midind = builder.vertexIndex(pmid);
          if (midind == vertices.size()) {
            vertices.push_back(pmid);
            istore.push_back(i_mid);
            jstore.push_back(j_mid);
          }
        }
      }
      midinds.push_back(midind);
    }
    // create new triangles from split edges
    int ind = 0;
    for (const IndexedTriangle& tri : triangles) {
      int splitind[3];
      for (int i = 0; i < 3; i++) {
        SphereEdgeDb e(tri[i], tri[(i + 1) % 3]);
        splitind[i] = edges.count(e) > 0 ? edges[e] : -1;
      }

      if (midinds[ind] != -1) {
        for (int i = 0; i < 3; i++) {
          if (splitind[i] == -1) {
            tri_new.push_back(IndexedTriangle(tri[i], tri[(i + 1) % 3], midinds[ind]));
          } else {
            tri_new.push_back(IndexedTriangle(tri[i], splitind[i], midinds[ind]));
            tri_new.push_back(IndexedTriangle(splitind[i], tri[(i + 1) % 3], midinds[ind]));
          }
        }
        ind++;
        continue;
      }

      int bucket =
        ((splitind[0] != -1) ? 1 : 0) | ((splitind[1] != -1) ? 2 : 0) | ((splitind[2] != -1) ? 4 : 0);
      switch (bucket) {
      case 0: tri_new.push_back(IndexedTriangle(tri[0], tri[1], tri[2])); break;
      case 1:
        tri_new.push_back(IndexedTriangle(tri[0], splitind[0], tri[2]));
        tri_new.push_back(IndexedTriangle(tri[2], splitind[0], tri[1]));
        break;
      case 2:
        tri_new.push_back(IndexedTriangle(tri[1], splitind[1], tri[0]));
        tri_new.push_back(IndexedTriangle(tri[0], splitind[1], tri[2]));
        break;
      case 3:
        tri_new.push_back(IndexedTriangle(tri[0], splitind[0], tri[2]));
        tri_new.push_back(IndexedTriangle(splitind[0], splitind[1], tri[2]));
        tri_new.push_back(IndexedTriangle(splitind[0], tri[1], splitind[1]));
        break;
      case 4:
        tri_new.push_back(IndexedTriangle(tri[2], splitind[2], tri[1]));
        tri_new.push_back(IndexedTriangle(tri[1], splitind[2], tri[0]));
        break;
      case 5:
        tri_new.push_back(IndexedTriangle(tri[0], splitind[0], splitind[2]));
        tri_new.push_back(IndexedTriangle(splitind[0], tri[2], splitind[2]));
        tri_new.push_back(IndexedTriangle(splitind[0], tri[1], tri[2]));
        break;
      case 6:
        tri_new.push_back(IndexedTriangle(tri[0], tri[1], splitind[2]));
        tri_new.push_back(IndexedTriangle(tri[1], splitind[1], splitind[2]));
        tri_new.push_back(IndexedTriangle(splitind[1], tri[2], splitind[2]));
        break;
      case 7:
        tri_new.push_back(IndexedTriangle(splitind[2], tri[0], splitind[0]));
        tri_new.push_back(IndexedTriangle(splitind[0], tri[1], splitind[1]));
        tri_new.push_back(IndexedTriangle(splitind[1], tri[2], splitind[2]));
        tri_new.push_back(IndexedTriangle(splitind[0], splitind[1], splitind[2]));
        break;
      }
      ind++;
    }

    round++;
  } while (tri_new.size() != triangles.size());

  // create point mapping
  std::vector<int> mapping;
  for (int i = 0; i < istore.size(); i++) mapping.push_back(i);

  // now sewing ispan together
  if (ispan) {
    // collect low and high points
    intList minList, maxList;
    for (int i = 0; i < istore.size(); i++) {
      if (istore[i] == imin) minList.push_back(i);
      if (istore[i] == imax) maxList.push_back(i);
    }

    // now sort the list for acending jstore
    std::sort(minList.begin(), minList.end(),
              [jstore](const int& a, const int& b) { return jstore[a] < jstore[b]; });
    std::sort(maxList.begin(), maxList.end(),
              [jstore](const int& a, const int& b) { return jstore[a] < jstore[b]; });

    // pair up min with max
    int minptr = 0, minlen = minList.size();
    int maxptr = 0, maxlen = minList.size();
    while (minptr < minlen && maxptr < maxlen) {  // if one hit the end, no matches meaningful
      double diff = jstore[minList[minptr]] - jstore[maxList[maxptr]];
      if (fabs(diff) < 1e-6) {
        int tgt = maxList[maxptr++];
        int src = mapping[minList[minptr++]];
        vertices[src] = (vertices[tgt] + vertices[src]) / 2.0;
        mapping[tgt] = src;
      } else if (diff > 0) maxptr++;
      else minptr++;
    }
  }

  if (jspan) {
    // collect low and high points
    intList minList, maxList;
    for (int i = 0; i < jstore.size(); i++) {
      if (jstore[i] == jmin) minList.push_back(i);
      if (jstore[i] == jmax) maxList.push_back(i);
    }

    // now sort the list for acending jstore
    std::sort(minList.begin(), minList.end(),
              [istore](const int& a, const int& b) { return istore[a] < istore[b]; });
    std::sort(maxList.begin(), maxList.end(),
              [istore](const int& a, const int& b) { return istore[a] < istore[b]; });

    // pair up min with max
    int minptr = 0, minlen = minList.size();
    int maxptr = 0, maxlen = minList.size();
    while (minptr < minlen && maxptr < maxlen) {  // if one hit the end, no matches meaningful
      double diff = istore[minList[minptr]] - istore[maxList[maxptr]];
      if (fabs(diff) < 1e-6) {
        int tgt = maxList[maxptr++];
        int src = mapping[minList[minptr++]];
        vertices[src] = (vertices[tgt] + vertices[src]) / 2.0;
        mapping[tgt] = src;
      } else if (diff > 0) maxptr++;
      else minptr++;
    }
  }

  for (const IndexedTriangle& tri : tri_new) {
    builder.appendPolygon({mapping[tri[0]], mapping[tri[1]], mapping[tri[2]]});
  }
  return builder.build();
}

PyObject *python_sheet_core(PyObject *func, double imin, double imax, double jmin, double jmax,
                            double fs, PyObject *ispan, PyObject *jspan)
{
  DECLARE_INSTANCE();
  auto node = std::make_shared<SheetNode>(instance);
  node->func = (void *)func;
  Py_INCREF(func);
  node->func_hash = python_func_hash(func);  // neu
  node->imin = imin;
  node->imax = imax;
  node->jmin = jmin;
  node->jmax = jmax;
  node->fs = fs;
  node->ispan = (ispan == Py_True) ? true : false;
  node->jspan = (jspan == Py_True) ? true : false;

  return PyOpenSCADObjectFromNode(&PyOpenSCADType, node);
}

PyObject *python_sheet(PyObject *self, PyObject *args, PyObject *kwargs)
{
  char *kwlist[] = {"func", "imin", "imax", "jmin", "jmax", "fs", "iclose", "jclose", NULL};
  PyObject *func = NULL;
  double imin, imax, jmin, jmax;
  PyObject *ispan = nullptr, *jspan = nullptr;
  double fs = 1.0;
  if (!PyArg_ParseTupleAndKeywords(args, kwargs, "Odddd|dOO", kwlist, &func, &imin, &imax, &jmin, &jmax,
                                   &fs, &ispan, &jspan)) {
    PyErr_SetString(PyExc_TypeError, "Error during parsing sheet(func, imin, imax, jmin, jmax)");
    return NULL;
  }
  if (func->ob_type != &PyFunction_Type) {
    PyErr_SetString(PyExc_TypeError, "must specify a function");
    return NULL;
  }

  return python_sheet_core(func, imin, imax, jmin, jmax, fs, ispan, jspan);
}

PyObject *python_organic(PyObject *obj, PyObject *args, PyObject *kwargs)
{
  DECLARE_INSTANCE();
  auto node = std::make_shared<OrganicNode>(instance);
  char *kwlist[] = {"pts", "r", nullptr};
  double d = NAN;
  PyObject *points = nullptr;
  Vector3d point;
  if (!PyArg_ParseTupleAndKeywords(args, kwargs, "Od", kwlist, &points, &d)) {
    PyErr_SetString(PyExc_TypeError, "Error during parsing oragnic(ptlist,d)");
    return NULL;
  }
  if (points != NULL && PyList_Check(points)) {
    if (PyList_Size(points) == 0) {
      PyErr_SetString(PyExc_TypeError, "There must at least be one point in the polyhedron");
      return NULL;
    }
    for (Py_ssize_t i = 0; i < PyList_Size(points); i++) {
      PyObject *element = PyList_GetItem(points, i);
      if (PyList_Check(element) && PyList_Size(element) == 3) {
        point[0] = PyFloat_AsDouble(PyList_GetItem(element, 0));
        point[1] = PyFloat_AsDouble(PyList_GetItem(element, 1));
        point[2] = PyFloat_AsDouble(PyList_GetItem(element, 2));
        node->points.push_back(point);
      } else {
        PyErr_SetString(PyExc_TypeError, "Coordinate must exactly contain 3 numbers");
        return NULL;
      }
    }
  } else {
    PyErr_SetString(PyExc_TypeError, "Organic Points must be a list of coordinates");
    return NULL;
  }
  node->d = d;
  return PyOpenSCADObjectFromNode(&PyOpenSCADType, node);
}

// 'out' gets the 3D world coordinates of 'shape_obj''s outline (via its
// cumulative transform). 'out_normal' gets, in parallel, per point, the
// shape's tangent/departure direction - simply the 2D plane's face
// normal, rotated into world coordinates (trans.linear() * (0,0,1)) and
// normalized. For a flat 2D shape this is the same vector at every
// boundary point; patch() later uses it as the tangent for the cubic
// blend between two rings (see geometry/patch.h/.cc).
// 'want_normal' controls whether a tangent is computed at all - see the
// caller python_patch_parse_ring(). When false, 'out_normal' stays
// completely empty for this ring, and patch() is guaranteed to fall back
// to the old, purely linear/barycentric behavior for it. This matters:
// a 2D shape's plane normal is only a sensible patching tangent when the
// surface is really meant to "leave" perpendicular to that plane (e.g. a
// pipe stub on a flange). For an ordinary cone/funnel made from two
// unrotated circle()s, both rings' plane normal is simply (0,0,1) - that
// is NOT the direction the cone's wall actually runs in, and would
// wrongly bow an otherwise-straight wall ("pimple"). That's why tangent
// evaluation is strictly opt-in (see 'use_tangents' in python_patch())
// rather than automatically attached to every shape.
static bool python_patch_ring_from_shape(PyObject *shape_obj, std::vector<Vector3d>& out,
                                         std::vector<Vector3d>& out_normal, bool want_normal)
{
  PyObject *dummydict = nullptr;
  std::shared_ptr<AbstractNode> child = PyOpenSCADObjectToNodeMulti(shape_obj, &dummydict);
  auto dummydict_owner = py_owned(dummydict);
  if (child == nullptr) return false;

  Tree tree(child, "");
  GeometryEvaluator geomevaluator(tree);
  std::shared_ptr<const Geometry> geom = geomevaluator.evaluateGeometry(*tree.root(), true);
  if (PyErr_Occurred()) return false;  // in case the evaluation itself already set a Python exception

  auto poly2d = std::dynamic_pointer_cast<const Polygon2d>(geom);
  if (poly2d == nullptr) {
    PyErr_SetString(PyExc_TypeError, "patch(): object is not a 2D shape.");
    return false;
  }

  const auto outlines = poly2d->untransformedOutlines();
  if (outlines.size() != 1 || outlines[0].vertices.size() < 3) {
    PyErr_SetString(PyExc_TypeError,
                    "patch(): 2D-shape must exactly have one outline with at least 3 points.");

    return false;
  }
  Transform3d trans = poly2d->getTransform3d();
  const auto& outline = outlines[0];

  out.reserve(out.size() + outline.vertices.size());
  for (const auto& v : outline.vertices) {
    out.push_back(trans * Vector3d(v[0], v[1], 0));
  }

  if (!want_normal) return true;

  Vector3d normal = trans.linear() * Vector3d(0, 0, 1);
  double nlen = normal.norm();
  normal = (nlen > 1e-12) ? (normal / nlen) : Vector3d(0, 0, 1);

  out_normal.reserve(out_normal.size() + outline.vertices.size());
  for (size_t i = 0; i < outline.vertices.size(); i++) out_normal.push_back(normal);
  return true;
}

// Helper: a list of [x,y,z] points OR a 2D shape object -> std::vector<Vector3d>.
// 'out_normal' is filled ONLY when 'ring_obj' is a 2D shape AND
// 'want_normal' is true (see python_patch_ring_from_shape() above); in
// all other cases (point list, or a shape without use_tangents=True) it
// stays empty, i.e. patch() is guaranteed to fall back to the old,
// purely linear behavior for this boundary.
static bool python_patch_parse_ring(PyObject *ring_obj, std::vector<Vector3d>& out,
                                    std::vector<Vector3d>& out_normal, bool want_normal)
{
  // New: accept a PyOpenSCAD 2D object directly (its outline is used)
  if (PyObject_IsInstance(ring_obj, reinterpret_cast<PyObject *>(&PyOpenSCADType))) {
    return python_patch_ring_from_shape(ring_obj, out, out_normal, want_normal);
  }

  // Previous behavior: a list of [x,y,z] points - no tangents.
  out = python_to2dvarpointlist(ring_obj);
  return true;
}

PyObject *python_patch(PyObject *self, PyObject *args, PyObject *kwargs)
{
  DECLARE_INSTANCE();

  // Order deliberately chosen so the two truly important arguments (the
  // geometry: 'outer' and 'holes') come first; everything else
  // (projection, grid resolution, displacement, curvature) is optional
  // and has a sensible default. 'proj' and 'displacement' remain
  // addressable by keyword at any time regardless
  // (patch(outer, proj=myProj, ...)), even though 'holes' comes before them.
  char *kwlist[] = {"outer", "holes", "proj", "grid_spacing_uv", "displacement", "use_tangents", NULL};
  PyObject *outer_obj = nullptr;
  PyObject *holes_obj = nullptr;
  PyObject *proj_obj = nullptr;
  double grid_spacing_uv = 1.0;
  PyObject *displacement_obj = nullptr;
  PyObject *use_tangents_obj = nullptr;

  // 'proj' is OPTIONAL: omitted or None -> patch() determines the
  // projection automatically itself (see computeAutoProj() in
  // geometry/patch.cc - distinguishes "tube between two ports" from
  // "perforated panel in one plane"). An explicitly given proj always
  // wins and is used unchanged.
  if (!PyArg_ParseTupleAndKeywords(args, kwargs, "O|OOdOO", kwlist, &outer_obj, &holes_obj, &proj_obj,
                                   &grid_spacing_uv, &displacement_obj, &use_tangents_obj)) {
    PyErr_SetString(PyExc_TypeError,
                    "Error during parsing patch(outer, holes=None, proj=None, grid_spacing_uv=1.0, "
                    "displacement=None, use_tangents=False)");
    return nullptr;
  }

  // Only when the caller EXPLICITLY passes use_tangents=True is a tangent
  // derived from the plane normal for shape boundary objects at all (see
  // python_patch_ring_from_shape()), enabling the cubic curvature.
  // Default (no argument, or False) = exactly the old, purely linear
  // behavior - even when outer/holes are 2D shapes. This keeps e.g. a
  // simple cone made from two circle()s untouched.
  const bool use_tangents = (use_tangents_obj == Py_True);

  if (proj_obj != nullptr && proj_obj != Py_None && proj_obj->ob_type != &PyFunction_Type) {
    PyErr_SetString(PyExc_TypeError,
                    "patch(): proj must be a function, None, or omitted (for "
                    "automatic projection).");
    return nullptr;
  }
  if (displacement_obj != nullptr && displacement_obj != Py_None &&
      displacement_obj->ob_type != &PyFunction_Type) {
    PyErr_SetString(PyExc_TypeError, "patch(): displacement must be a function, None, or omitted.");
    return nullptr;
  }

  auto node = std::make_shared<PatchNode>(instance);
  node->use_tangents = use_tangents;

  if (!python_patch_parse_ring(outer_obj, node->outer, node->outer_normal, use_tangents) ||
      node->outer.size() < 3) {
    PyErr_SetString(PyExc_TypeError, "patch(): outer must be a list of at least 3 [x,y,z] points.");
    return nullptr;
  }

  if (holes_obj != nullptr && holes_obj != Py_None) {
    if (!python_is_sequence(holes_obj)) {
      PyErr_SetString(PyExc_TypeError, "patch(): holes must be a list of point lists.");
      return nullptr;
    }
    PyObject *holeseq = PySequence_Fast(holes_obj, "expected a list of rings");
    if (holeseq == nullptr) return nullptr;
    Py_ssize_t nholes = PySequence_Fast_GET_SIZE(holeseq);
    for (Py_ssize_t i = 0; i < nholes; i++) {
      std::vector<Vector3d> hole;
      std::vector<Vector3d> hole_normal;
      if (!python_patch_parse_ring(PySequence_Fast_GET_ITEM(holeseq, i), hole, hole_normal,
                                   use_tangents)) {
        Py_DECREF(holeseq);
        PyErr_SetString(PyExc_TypeError, "patch(): each hole must be a list of [x,y,z] points.");
        return nullptr;
      }
      if (hole.size() < 3) {
        Py_DECREF(holeseq);
        PyErr_SetString(PyExc_TypeError, "patch(): each hole must contain at least 3 [x,y,z] points.");
        return nullptr;
      }
      node->holes.push_back(std::move(hole));
      node->holes_normal.push_back(std::move(hole_normal));
    }
    Py_DECREF(holeseq);
  }

  node->grid_spacing_uv = grid_spacing_uv;

  if (proj_obj != nullptr && proj_obj != Py_None) {
    Py_INCREF(proj_obj);
    node->proj_func = (void *)proj_obj;
    node->proj_func_hash = python_func_hash(proj_obj);
  } else {
    node->proj_func_hash = "auto";
  }

  if (displacement_obj != nullptr && displacement_obj != Py_None) {
    Py_INCREF(displacement_obj);
    node->displacement_func = (void *)displacement_obj;
    node->displacement_func_hash = python_func_hash(displacement_obj);
  } else {
    node->displacement_func_hash = "none";
  }

  return PyOpenSCADObjectFromNode(&PyOpenSCADType, node);
}
