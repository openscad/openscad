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

#include "core/primitives.h"

#include "geometry/Barcode1d.h"
#include "src/core/ColorUtil.h"
#include <algorithm>
#include <boost/assign/std/vector.hpp>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "core/Builtins.h"
#include "core/Children.h"
#include "core/ModuleInstantiation.h"
#include "core/Parameters.h"
#include "core/Value.h"
#include "core/module.h"
#include "core/node.h"
#include "geometry/Geometry.h"
#include "geometry/PolySet.h"
#include "geometry/Polygon2d.h"
#include "geometry/linalg.h"
#ifdef ENABLE_OCCT
#include "geometry/brep/BRepGeometry.h"
#endif
#include "geometry/nurbs/NurbsCage.h"
#include "geometry/nurbs/NurbsEvaluate.h"
#include "geometry/polyhedron_orientation.h"
#include "utils/calc.h"
#include "utils/degree_trig.h"
#include "utils/printutils.h"

using namespace boost::assign;  // bring 'operator+=()' into scope

template <class InsertIterator>
static void generate_circle(InsertIterator iter, double r, double z, double angle, int fragments)
{
  int fragments_div = fragments;
  if (angle < 360) {
    *(iter++) = {0, 0, z};
    fragments--;
    fragments_div -= 2;
  }
  for (int i = 0; i < fragments; ++i) {
    double phi = (angle * i) / fragments_div;
    *(iter++) = {r * cos_degrees(phi), r * sin_degrees(phi), z};
  }
}

std::unique_ptr<const Geometry> CubeNode::createGeometry() const
{
  if (this->dim[0] <= 0 || !std::isfinite(this->dim[0]) || this->dim[1] <= 0 ||
      !std::isfinite(this->dim[1]) || this->dim[2] <= 0 || !std::isfinite(this->dim[2])) {
    return PolySet::createEmpty();
  }

  double coord1[3], coord2[3], size;
  for (int i = 0; i < 3; i++) {
    switch (i) {
    case 0: size = this->dim[0]; break;
    case 1: size = this->dim[1]; break;
    case 2: size = this->dim[2]; break;
    }
    if (this->center[i] > 0) {
      coord1[i] = 0;
      coord2[i] = size;
    } else if (this->center[i] < 0) {
      coord1[i] = -size;
      coord2[i] = 0;
    } else {
      coord1[i] = -size / 2;
      coord2[i] = size / 2;
    }
  }
  auto ps = std::make_unique<PolySet>(3, /*convex*/ true);
  for (int i = 0; i < 8; i++) {
    ps->vertices.emplace_back(i & 1 ? coord2[0] : coord1[0], i & 2 ? coord2[1] : coord1[1],
                              i & 4 ? coord2[2] : coord1[2]);
  }
  ps->indices = {
    {4, 5, 7, 6},  // top
    {2, 3, 1, 0},  // bottom
    {0, 1, 5, 4},  // front
    {1, 3, 7, 5},  // right
    {3, 2, 6, 7},  // back
    {2, 0, 4, 6},  // left
  };

#ifdef ENABLE_OCCT
  return BRepUtils::attachExact(std::move(ps), ExactShape::box({coord1[0], coord1[1], coord1[2]},
                                                               {coord2[0], coord2[1], coord2[2]}));
#else
  return ps;
#endif
}

void CubeNode::dragBegin()
{
  for (int i = 0; i < 3; i++) dim_[i] = dim[i];
}

namespace {
constexpr double DRAG_TOL = 1e-3;    // vertex hit tolerance
constexpr double DRAG_MIN = 1e-2;    // smallest size/height after a drag
constexpr double DRAG_SNAP = 0.1;    // grid for lengths
constexpr double DRAG_SNAP_ANG = 1;  // grid for angles in degrees

DragMod makeDragMod(const std::string& name, int index, std::vector<int> arrinfo, double value)
{
  DragMod mod;
  mod.name = name;
  mod.index = index;
  mod.arrinfo = std::move(arrinfo);
  mod.value = value;
  return mod;
}

// face interval of a cube axis: center 1 -> [0,d], 0 -> [-d/2,d/2], -1 -> [-d,0]
void cubeAxisRange(int center, double d, double& lo, double& hi)
{
  lo = (center > 0) ? 0 : (center < 0 ? -d : -d / 2);
  hi = (center > 0) ? d : (center < 0 ? 0 : d / 2);
}
}  // namespace

std::shared_ptr<const Geometry> CubeNode::dragPoint(const Vector3d& pt, const Vector3d& newpt,
                                                    const Vector3d& dir, DragResult& result)
{
  // Fallback if dragBegin() was not called (e.g. external callers).
  if (dim_[0] == 0) dragBegin();
  if (!dragflags) return createGeometry();

  // The picked point must be a corner of *this* cube (in pre-drag size),
  // otherwise another object was hit and we must not touch the result.
  bool on_hi[3];
  for (int i = 0; i < 3; i++) {
    double lo, hi;
    cubeAxisRange(center[i], dim_[i], lo, hi);
    const bool at_lo = fabs(pt[i] - lo) < DRAG_TOL, at_hi = fabs(pt[i] - hi) < DRAG_TOL;
    if (!at_lo && !at_hi) return createGeometry();
    on_hi[i] = at_hi;
  }

  // Axes which can change: marked and the picked corner not on the fixed face
  // (e.g. the origin face of center=1). The corner moves only along those axes,
  // so follow the mouse ray on that line / plane instead of the screen plane.
  int mask = 0;
  for (int i = 0; i < 3; i++) {
    const bool movable = center[i] == 0 || (center[i] > 0) == on_hi[i];
    if (movable && (dragflags & ((1 << i) | 8))) mask |= 1 << i;
  }
  const Vector3d target = (dragflags & 8) ? newpt : dragConstrain(pt, newpt, dir, mask);

  // Size each axis would get from the mouse position, NAN if it cannot change.
  double cand[3];
  for (int i = 0; i < 3; i++) {
    cand[i] = NAN;
    if (!(mask & (1 << i))) continue;
    if (center[i] > 0) cand[i] = target[i];
    else if (center[i] < 0) cand[i] = -target[i];
    else cand[i] = 2 * fabs(target[i]);
  }

  std::vector<DragMod> mods;
  if (dragflags & 8) {
    // cube(marked(10)): one value for all edges, follow the axis moved most
    int best = -1;
    for (int i = 0; i < 3; i++) {
      if (std::isnan(cand[i])) continue;
      if (best < 0 || fabs(cand[i] - dim_[i]) > fabs(cand[best] - dim_[best])) best = i;
    }
    if (best < 0) return createGeometry();
    const double s = std::max(dragSnap(cand[best], DRAG_SNAP), DRAG_MIN);
    for (int i = 0; i < 3; i++) dim[i] = s;
    mods.push_back(makeDragMod("size", 0, {}, s));
  } else {
    for (int i = 0; i < 3; i++) {
      if (!(dragflags & (1 << i)) || std::isnan(cand[i])) continue;
      dim[i] = std::max(dragSnap(cand[i], DRAG_SNAP), DRAG_MIN);
      mods.push_back(makeDragMod("size", 0, {i}, dim[i]));
    }
  }
  if (mods.empty()) return createGeometry();

  Vector3d anchor;
  for (int i = 0; i < 3; i++) {
    double lo, hi;
    cubeAxisRange(center[i], dim[i], lo, hi);
    anchor[i] = on_hi[i] ? hi : lo;
  }
  result.modname = "cube";
  result.line = py_line;
  result.mods = mods;
  result.anchor = anchor;
  return createGeometry();
}

static std::shared_ptr<AbstractNode> builtin_cube(const std::shared_ptr<const ModuleInstantiation>& inst,
                                                  Arguments arguments)
{
  auto node = std::make_shared<CubeNode>(inst);

  Parameters parameters = Parameters::parse(std::move(arguments), inst->location(), {"size", "center"});

  const auto& size = parameters["size"];
  if (size.isDefined()) {
    bool converted = false;
    converted |= size.getDouble(node->dim[0]);
    converted |= size.getDouble(node->dim[1]);
    converted |= size.getDouble(node->dim[2]);
    converted |= size.getVec3(node->dim[0], node->dim[1], node->dim[2]);
    if (!converted) {
      LOG(message_group::Warning, inst->location(), parameters.documentRoot(),
          "Unable to convert cube(size=%1$s, ...) parameter to a number or a vec3 of numbers",
          size.toEchoStringNoThrow());
    } else if (OpenSCAD::rangeCheck) {
      bool ok = (node->dim[0] > 0) && (node->dim[1] > 0) && (node->dim[2] > 0);
      ok &= std::isfinite(node->dim[0]) && std::isfinite(node->dim[1]) && std::isfinite(node->dim[2]);
      if (!ok) {
        LOG(message_group::Warning, inst->location(), parameters.documentRoot(), "cube(size=%1$s, ...)",
            size.toEchoStringNoThrow());
      }
    }
  }
  if (parameters["center"].type() == Value::Type::BOOL) {
    bool cent = parameters["center"].toBool();
    for (int i = 0; i < 3; i++) node->center[i] = cent ? 0 : 1;
  }

  return node;
}

std::string SphereNode::toString() const
{
  std::ostringstream stream;
  stream << "sphere(" << discretizer;
#ifdef ENABLE_PYTHON
  if (r_func != nullptr) stream << ", r_func = " << this->func_hash;
  else
#endif
    stream << ", r = " << r << ", style = \"" << style << "\"";
  stream << ")";
  return stream.str();
}

/*
 * Octahedral sphere tessellation (style = "octa").
 *
 * Start from an octahedron whose six vertices are on the axis poles and
 * subdivide each of its eight triangular faces into n*n triangles, with
 * n = ceil(fragments / 4). Each of the three great circles in the coordinate
 * planes then is a regular polygon with 4*n segments whose vertices are
 * exactly those of circle()/cylinder() with the same number of fragments, so
 * the sphere fits cylinders on any axis without slivers. All vertices are on
 * the sphere, there is a vertex on each of the six poles and the mesh has the
 * full symmetry of the octahedron.
 *
 * Interior vertices are placed using the algorithm posted by Bram Cohen in
 * https://github.com/openscad/openscad/pull/6100#issuecomment-3229898933:
 * the vertex with barycentric index (i, j, k), i + j + k = n, of the octant
 * face is where the great-circle arcs joining the equally spaced edge points
 * at "constant i", "constant j" and "constant k" meet. The three arcs do not
 * pass exactly through one point, so the three pairwise intersections are
 * averaged and projected back onto the sphere. This keeps the three-fold
 * symmetry of each face and makes the edge lengths very even.
 *
 * Vertices are stored in rings around the z axis: ring 0 is the +z pole,
 * ring t (1 <= t <= n) has 4*t vertices, t per quadrant, starting on the
 * meridian at the +x side of the quadrant and going counterclockwise as seen
 * from +z. Ring n is the equator and rings n+1..2n mirror rings n-1..0.
 * Ring t starts at vertex index 1 + 2*t*(t-1), so the vertex at quadrant q
 * (0..3) and position s (0..t-1) is at 1 + 2*t*(t-1) + q*t + s; ring_start[]
 * below holds these offsets. Seen from +z (x right, y up) for n = 3 the top
 * hemisphere is
 *
 *                        16
 *                 17            15             ring 3 (equator): 13..24
 *                        7
 *            18     8         6     14         ring 2: 5..12
 *                        2
 *       19     9     3   0   1     5     13    ring 1: 1..4, pole: 0
 *                        4
 *            20    10        12     24
 *                       11
 *                 21            23
 *                        22
 *
 * Between ring t and ring t+1 each quadrant has t+1 triangles with their apex
 * on ring t and t triangles with their apex on ring t+1, see stitch() below.
 */
std::unique_ptr<PolySet> SphereNode::createGeometryOcta(int num_fragments) const
{
  const int n = std::max(1, (num_fragments + 3) / 4);  // subdivisions per octahedron edge
  const int fragments = 4 * n;                         // segments per equator

  // Angle of the m-th of the n equally spaced points along an octahedron edge,
  // computed as in generate_circle() so shared vertices are bit-identical.
  std::vector<double> cos_table(n + 1), sin_table(n + 1);
  for (int m = 0; m <= n; ++m) {
    const double phi = (360.0 * m) / fragments;
    cos_table[m] = cos_degrees(phi);
    sin_table[m] = sin_degrees(phi);
  }

  // Where the great circles through (a, b) and (c, d) intersect (on the side
  // of the sphere where the arcs are).
  const auto arc_intersection = [](const Vector3d& a, const Vector3d& b, const Vector3d& c,
                                   const Vector3d& d) -> Vector3d {
    return a.cross(b).cross(c.cross(d)).normalized();
  };

  // Interior points of the first octant on the unit sphere, indexed like ring t,
  // quadrant 0: octant[t][s] has barycentric index i = t - s, j = s, k = n - t.
  // The other seven octants are exact rotations/mirrors of these. Points on the
  // octahedron edges are not in this table, they are generated below.
  std::vector<std::vector<Vector3d>> octant(n);
  for (int t = 2; t < n; ++t) {
    octant[t].resize(t);
    const int k = n - t;
    for (int s = 1; s < t; ++s) {
      const int i = t - s;
      const int j = s;
      // Arc at constant k: joins the k-th point of the xz edge and of the yz edge.
      const Vector3d xz_k(cos_table[k], 0, sin_table[k]);
      const Vector3d yz_k(0, cos_table[k], sin_table[k]);
      // Arc at constant j: joins the j-th point of the xy edge and the (n-j)-th of the yz edge.
      const Vector3d xy_j(cos_table[j], sin_table[j], 0);
      const Vector3d yz_j(0, cos_table[n - j], sin_table[n - j]);
      // Arc at constant i: joins the (n-i)-th point of the xy edge and of the xz edge.
      const Vector3d xy_i(cos_table[n - i], sin_table[n - i], 0);
      const Vector3d xz_i(cos_table[n - i], 0, sin_table[n - i]);
      octant[t][s] =
        (arc_intersection(xz_k, yz_k, xy_j, yz_j) + arc_intersection(xz_k, yz_k, xy_i, xz_i) +
         arc_intersection(xy_j, yz_j, xy_i, xz_i))
          .normalized();
    }
  }

  auto polyset = std::make_unique<PolySet>(3, /*convex*/ true);
  polyset->vertices.reserve(4 * n * n + 2);
  polyset->indices.reserve(8 * n * n);

  std::vector<int> ring_start(2 * n + 1);
  for (int ring = 0; ring <= 2 * n; ++ring) {
    ring_start[ring] = static_cast<int>(polyset->vertices.size());
    const bool top = ring <= n;
    const int t = top ? ring : 2 * n - ring;  // rings away from the nearest pole
    const int k = n - t;                      // edge points away from the equator
    if (t == 0) {
      polyset->vertices.emplace_back(0, 0, top ? r : -r);
      continue;
    }
    for (int q = 0; q < 4; ++q) {
      for (int s = 0; s < t; ++s) {
        if (t == n) {
          // Equator: the vertices of circle(r) with the same number of fragments.
          const double phi = (360.0 * (q * n + s)) / fragments;
          polyset->vertices.emplace_back(r * cos_degrees(phi), r * sin_degrees(phi), 0);
        } else if (s == 0) {
          // Meridian in the xz plane (even q) or yz plane (odd q): the vertices
          // of that same circle rotated by rotate([90, 0, 0]) or rotate([90, 0, 90]).
          const int idx = top ? (q < 2 ? k : 2 * n - k) : (q < 2 ? 4 * n - k : 2 * n + k);
          const double phi = (360.0 * idx) / fragments;
          const double c = r * cos_degrees(phi);
          const double z = r * sin_degrees(phi);
          if (q % 2 == 0) {
            polyset->vertices.emplace_back(c, 0, z);
          } else {
            polyset->vertices.emplace_back(0, c, z);
          }
        } else {
          const Vector3d& p = octant[t][s];
          const double z = top ? p.z() : -p.z();
          switch (q) {
          case 0:  polyset->vertices.emplace_back(r * p.x(), r * p.y(), r * z); break;
          case 1:  polyset->vertices.emplace_back(-r * p.y(), r * p.x(), r * z); break;
          case 2:  polyset->vertices.emplace_back(-r * p.x(), -r * p.y(), r * z); break;
          default: polyset->vertices.emplace_back(r * p.y(), -r * p.x(), r * z); break;
          }
        }
      }
    }
  }
  assert(polyset->vertices.size() == static_cast<size_t>(4 * n * n + 2));

  // Triangulate the band between ring 'inner' (t vertices per quadrant) and the
  // adjacent ring 'outer' (t + 1 per quadrant). The triangles are wound
  // counterclockwise as seen from outside for the top hemisphere, and
  // 'mirrored' reverses that for the bottom one.
  const auto stitch = [&](int inner, int outer, int t, bool mirrored) {
    const int inner_count = 4 * t;
    const int outer_count = 4 * (t + 1);
    const auto inner_index = [&](int i) {
      return t == 0 ? ring_start[inner] : ring_start[inner] + i % inner_count;
    };
    const auto outer_index = [&](int i) { return ring_start[outer] + i % outer_count; };
    const auto add = [&](int a, int b, int c) {
      if (mirrored) {
        polyset->indices.push_back({a, c, b});
      } else {
        polyset->indices.push_back({a, b, c});
      }
    };
    for (int q = 0; q < 4; ++q) {
      for (int s = 0; s <= t; ++s) {
        const int i = q * t + s;
        const int o = q * (t + 1) + s;
        add(inner_index(i), outer_index(o), outer_index(o + 1));
        if (s < t) {
          add(inner_index(i), outer_index(o + 1), inner_index(i + 1));
        }
      }
    }
  };
  for (int t = 0; t < n; ++t) {
    stitch(t, t + 1, t, false);
    stitch(2 * n - t, 2 * n - t - 1, t, true);
  }
  assert(polyset->indices.size() == static_cast<size_t>(8 * n * n));

  return polyset;
}

// The original sphere: rings of latitude, offset by half a step so there are
// no vertices on the poles, and none on the equator either (only on the x and y
// axes, when num_fragments is 4i+2).
std::unique_ptr<PolySet> SphereNode::createGeometryOrig(int num_fragments) const
{
  auto num_rings = (num_fragments + 1) / 2;
  // Uncomment the following three lines to enable experimental sphere
  // tessellation
  //  if (num_rings % 2 == 0) num_rings++; // To ensure that the middle ring is at
  //  phi == 0 degrees

  auto polyset = std::make_unique<PolySet>(3, /*convex*/ true);
  polyset->vertices.reserve(num_rings * num_fragments);

  // double offset = 0.5 * ((fragments / 2) % 2);
  for (auto i = 0; i < num_rings; ++i) {
    //                double phi = (180.0 * (i + offset)) / (fragments/2);
    const double phi = (180.0 * (i + 0.5)) / num_rings;
    const double radius = r * sin_degrees(phi);
    generate_circle(std::back_inserter(polyset->vertices), radius, r * cos_degrees(phi), 360.0,
                    num_fragments);
  }

  polyset->indices.push_back({});
  for (int i = 0; i < num_fragments; ++i) {
    polyset->indices.back().push_back(i);
  }

  for (auto i = 0; i < num_rings - 1; ++i) {
    for (auto r = 0; r < num_fragments; ++r) {
      polyset->indices.push_back({
        i * num_fragments + (r + 1) % num_fragments,
        i * num_fragments + r,
        (i + 1) * num_fragments + r,
        (i + 1) * num_fragments + (r + 1) % num_fragments,
      });
    }
  }

  polyset->indices.push_back({});
  for (int i = 0; i < num_fragments; ++i) {
    polyset->indices.back().push_back(num_rings * num_fragments - i - 1);
  }

  return polyset;
}

std::unique_ptr<const Geometry> SphereNode::createGeometry() const
{
  if (this->r <= 0 || !std::isfinite(this->r)) {
    return PolySet::createEmpty();
  }

  const int num_fragments = discretizer.getCircularSegmentCount(r).value_or(3);
#ifdef ENABLE_PYTHON
  if (this->r_func != nullptr) {
    double fs = discretizer.getMinimalEdgeLength();
    return sphereCreateFuncGeometry(this->r_func, fs, num_fragments);
  }
#endif

  auto mesh = (style == "octa") ? createGeometryOcta(num_fragments) : createGeometryOrig(num_fragments);
#ifdef ENABLE_OCCT
  // Keep the classic tessellation as the mesh, so results stay bit-identical,
  // and carry the exact sphere along for consumers that want it (STEP export).
  return BRepUtils::attachExact(std::move(mesh), ExactShape::sphere(r));
#else
  return mesh;
#endif
}

std::shared_ptr<const Geometry> SphereNode::dragPoint(const Vector3d& pt, const Vector3d& newpt,
                                                      const Vector3d& dir, DragResult& result)
{
  if (r_ == 0) dragBegin();
#ifdef ENABLE_PYTHON
  if (r_func != nullptr) return createGeometry();  // radius given as function
#endif
  if (!(dragflags & 3)) return createGeometry();
  // only react on vertices of this sphere
  if (fabs(pt.norm() - r_) > DRAG_TOL * std::max(1.0, r_)) return createGeometry();
  if (newpt.norm() < DRAG_MIN) return createGeometry();

  r = std::max(dragSnap(newpt.norm(), DRAG_SNAP / 2), DRAG_MIN);
  result.mods.clear();
  if (dragflags & 1) result.mods.push_back(makeDragMod("r", 0, {}, r));
  else result.mods.push_back(makeDragMod("d", 1, {}, 2 * r));
  result.modname = "sphere";
  result.line = py_line;
  result.anchor = pt.normalized() * r;
  return createGeometry();
}

static std::shared_ptr<AbstractNode> builtin_sphere(
  const std::shared_ptr<const ModuleInstantiation>& inst, Arguments arguments)
{
  Parameters parameters =
    Parameters::parse(std::move(arguments), inst->location(), {"r"}, {"d", "style"});
  parameters.set_caller("sphere");

  auto node = std::make_shared<SphereNode>(inst, CurveDiscretizer(parameters, inst->location()));

  std::string dr_var;
  const auto r = parameters.lookupRadius(dr_var, "d", "r");
  if (r) {
    node->r = r->toDouble();
  }

  (void)parameters.valid("style", Value::Type::STRING);
  const std::string style = parameters.get("style", node->style);
  if (style == "orig" || style == "octa") {
    node->style = style;
  } else {
    LOG(message_group::Warning, inst->location(), parameters.documentRoot(),
        "sphere(style=\"%1$s\") is not \"orig\" or \"octa\", using \"%2$s\"", style, node->style);
  }

  return node;
}

std::string CylinderNode::toString() const
{
  std::ostringstream stream;
  stream << "cylinder(" << discretizer << ", h = " << h << ", r1 = " << r1 << ", r2 = " << r2;
  if (angle != 360) stream << ", angle = " << angle;
  stream << ", center = " << (center ? "true" : "false") << ")";
  return stream.str();
}

std::unique_ptr<const Geometry> CylinderNode::createGeometry() const
{
  if (this->h <= 0 || !std::isfinite(this->h) || this->r1 < 0 || !std::isfinite(this->r1) ||
      this->r2 < 0 || !std::isfinite(this->r2) || (this->r1 <= 0 && this->r2 <= 0) ||
      (this->angle <= 0 || this->angle > 360)) {
    return PolySet::createEmpty();
  }

  int num_fragments =
    discretizer.getCircularSegmentCount(std::fmax(this->r1, this->r2), 360.0).value_or(3);

  if (this->angle < 360) num_fragments++;
  double z1, z2;
  if (this->center) {
    z1 = -this->h / 2;
    z2 = +this->h / 2;
  } else {
    z1 = 0;
    z2 = this->h;
  }

  bool cone = (r2 == 0.0);
  bool inverted_cone = (r1 == 0.0);

  auto polyset = std::make_unique<PolySet>(3, /*convex*/ true);
  polyset->vertices.reserve((cone || inverted_cone) ? num_fragments + 1 : 2 * num_fragments);

  if (inverted_cone) {
    polyset->vertices.emplace_back(0.0, 0.0, z1);
  } else {
    generate_circle(std::back_inserter(polyset->vertices), r1, z1, this->angle, num_fragments);
  }
  if (cone) {
    polyset->vertices.emplace_back(0.0, 0.0, z2);
  } else {
    generate_circle(std::back_inserter(polyset->vertices), r2, z2, this->angle, num_fragments);
  }

  for (int i = 0; i < num_fragments; ++i) {
    int j = (i + 1) % num_fragments;
    if (cone) polyset->indices.push_back({i, j, num_fragments});
    else if (inverted_cone) polyset->indices.push_back({0, j + 1, i + 1});
    else polyset->indices.push_back({i, j, j + num_fragments, i + num_fragments});
  }

  if (!inverted_cone) {
    polyset->indices.push_back({});
    for (int i = 0; i < num_fragments; ++i) {
      polyset->indices.back().push_back(num_fragments - i - 1);
    }
  }
  if (!cone) {
    polyset->indices.push_back({});
    int offset = inverted_cone ? 1 : num_fragments;
    for (int i = 0; i < num_fragments; ++i) {
      polyset->indices.back().push_back(offset + i);
    }
  }

#ifdef ENABLE_OCCT
  // An explicit $fn asks for this polygonal prism/pyramid: its exact solid is the mesh itself.
  if (faceted()) return BRepUtils::attachFacetedExact(std::move(polyset));
  return BRepUtils::attachExact(std::move(polyset), ExactShape::cylinder(r1, r2, z1, z2, this->angle));
#else
  return polyset;
#endif
}

void CylinderNode::dragBegin()
{
  r1_ = r1;
  r2_ = r2;
  h_ = h;
  angle_ = angle;
}

/*!
  Which parameter changes depends on the grabbed vertex:
  - a vertex of the bottom ring:  r1 / d1, else r / d
  - a vertex of the top ring:     r2 / d2, else r / d
  - top face (center=false) or any face (center=true): h
  - the vertex at the end of the arc of a partial cylinder: angle
 */
std::shared_ptr<const Geometry> CylinderNode::dragPoint(const Vector3d& pt, const Vector3d& newpt,
                                                        const Vector3d& dir, DragResult& result)
{
  if (h_ == 0) dragBegin();
  if (!dragflags) return createGeometry();

  const double tol = DRAG_TOL * std::max(1.0, std::max(h_, std::max(r1_, r2_)));
  const double z1 = center ? -h_ / 2 : 0, z2 = center ? h_ / 2 : h_;
  const bool on_bottom = fabs(pt[2] - z1) < tol, on_top = fabs(pt[2] - z2) < tol;
  if (!on_bottom && !on_top) return createGeometry();
  const double rho = Vector2d(pt[0], pt[1]).norm();
  const double ring_r = on_top ? r2_ : r1_;
  const bool on_ring = fabs(rho - ring_r) < tol && ring_r > 0;
  if (!on_ring && rho > tol) return createGeometry();  // not a vertex of this cylinder

  std::vector<DragMod> mods;
  // The grabbed vertex moves vertically for h and horizontally for r and angle.
  // Follow the mouse ray on that line / plane, not in the screen plane.
  const Vector3d zaxis(0, 0, 1);
  Vector3d hpt, rpt;
  if (!dragRayLine(newpt, dir, pt, zaxis, hpt)) hpt = newpt;
  if (!dragRayPlane(newpt, dir, pt, zaxis, rpt)) rpt = newpt;

  // height
  if (dragflags & CYL_DRAG_H) {
    double newh = NAN;
    if (center) newh = 2 * fabs(hpt[2]);
    else if (on_top) newh = hpt[2];
    if (!std::isnan(newh)) {
      h = std::max(dragSnap(newh, DRAG_SNAP), DRAG_MIN);
      mods.push_back(makeDragMod("h", 0, {}, h));
    }
  }

  // opening angle: grab the vertex at the end of the arc
  bool angle_dragged = false;
  if (on_ring && (dragflags & CYL_DRAG_ANGLE) && angle_ < 360) {
    const double phi = atan2(pt[1], pt[0]) * 180 / M_PI;
    double phi_pos = phi < 0 ? phi + 360 : phi;
    if (fabs(phi_pos - angle_) * M_PI / 180 * ring_r < tol) {
      double newang = atan2(rpt[1], rpt[0]) * 180 / M_PI;
      if (newang <= 0) newang += 360;
      angle = std::clamp(dragSnap(newang, DRAG_SNAP_ANG), DRAG_SNAP_ANG, 360.0);
      mods.push_back(makeDragMod("angle", 8, {}, angle));
      angle_dragged = true;
    }
  }

  // radius
  if (on_ring && !angle_dragged) {
    const double newr = std::max(dragSnap(Vector2d(rpt[0], rpt[1]).norm(), DRAG_SNAP / 2), 0.0);
    if (on_bottom && (dragflags & CYL_DRAG_R1)) {
      r1 = newr;
      mods.push_back(makeDragMod("r1", 1, {}, newr));
    } else if (on_bottom && (dragflags & CYL_DRAG_D1)) {
      r1 = newr;
      mods.push_back(makeDragMod("d1", 6, {}, 2 * newr));
    } else if (on_top && (dragflags & CYL_DRAG_R2)) {
      r2 = newr;
      mods.push_back(makeDragMod("r2", 2, {}, newr));
    } else if (on_top && (dragflags & CYL_DRAG_D2)) {
      r2 = newr;
      mods.push_back(makeDragMod("d2", 7, {}, 2 * newr));
    } else if (dragflags & CYL_DRAG_R) {
      r1 = r2 = newr;
      mods.push_back(makeDragMod("r", 4, {}, newr));
    } else if (dragflags & CYL_DRAG_D) {
      r1 = r2 = newr;
      mods.push_back(makeDragMod("d", 5, {}, 2 * newr));
    }
    if (r1 <= 0 && r2 <= 0) {  // keep at least one radius
      if (on_bottom) r1 = DRAG_SNAP / 2;
      else r2 = DRAG_SNAP / 2;
      mods.back().value = mods.back().name[0] == 'd' ? DRAG_SNAP : DRAG_SNAP / 2;
    }
  }
  if (mods.empty()) return createGeometry();

  // new position of the grabbed vertex
  const double nz1 = center ? -h / 2 : 0, nz2 = center ? h / 2 : h;
  Vector3d anchor(0, 0, on_top ? nz2 : nz1);
  if (on_ring) {
    const double nr = on_top ? r2 : r1;
    const double a = angle_dragged ? angle * M_PI / 180 : atan2(pt[1], pt[0]);
    anchor[0] = nr * cos(a);
    anchor[1] = nr * sin(a);
  }
  result.modname = "cylinder";
  result.line = py_line;
  result.mods = mods;
  result.anchor = anchor;
  return createGeometry();
}

/// True if the module call names the argument itself, e.g. cylinder(5, $fn = 6),
/// rather than inheriting it from an enclosing scope.
static bool hasCallArgument(const ModuleInstantiation& inst, const std::string& name)
{
  for (const auto& arg : inst.arguments) {
    if (arg && arg->getName() == name) return true;
  }
  return false;
}

static std::shared_ptr<AbstractNode> builtin_cylinder(
  const std::shared_ptr<const ModuleInstantiation>& inst, Arguments arguments)
{
  Parameters parameters =
    Parameters::parse(std::move(arguments), inst->location(), {"h", "r1", "r2", "center", "angle"},
                      {"r", "d", "d1", "d2"});
  parameters.set_caller("cylinder");

  auto node = std::make_shared<CylinderNode>(inst, CurveDiscretizer(parameters, inst->location()));
  node->explicitSegments = hasCallArgument(*inst, "$fn");
  if (parameters["h"].type() == Value::Type::NUMBER) {
    node->h = parameters["h"].toDouble();
  }

  std::string dr_var;
  std::string dr1_var;
  std::string dr2_var;
  auto r = parameters.lookupRadius(dr_var, "d", "r");
  auto r1 = parameters.lookupRadius(dr1_var, "d1", "r1", false);
  auto r2 = parameters.lookupRadius(dr2_var, "d2", "r2", false);
  if (r && (r1 || r2)) {
    LOG(message_group::Warning, inst->location(), parameters.documentRoot(),
        "Cylinder arguments ambiguous: both %1$s and %2$s specified", quoteVar(dr_var),
        quoteVar(r1 ? dr1_var : dr2_var));
  }

  if (r) {
    node->r1 = r->toDouble();
    node->r2 = r->toDouble();
  }
  if (r1) {
    node->r1 = r1->toDouble();
  }
  if (r2) {
    node->r2 = r2->toDouble();
  }

  if (OpenSCAD::rangeCheck) {
    if (node->h <= 0 || !std::isfinite(node->h)) {
      LOG(message_group::Warning, inst->location(), parameters.documentRoot(), "cylinder(h=%1$s, ...)",
          parameters["h"].toEchoStringNoThrow());
    }

    // r==0 has already been covered by lookupRadius.
    if (!r && node->r1 == 0 && node->r2 == 0) {
      LOG(message_group::Warning, inst->location(), parameters.documentRoot(),
          "cylinder(%1$s=%2$s, %3$s=%4$s, ...): cannot both be zero", dr1_var,
          parameters[dr1_var].toEchoStringNoThrow(), dr2_var, parameters[dr2_var].toEchoStringNoThrow());
    }
  }

  if (parameters["center"].type() == Value::Type::BOOL) {
    node->center = parameters["center"].toBool();
  }

  return node;
}

std::string PolyhedronNode::toString() const
{
  std::ostringstream stream;
  stream << "polyhedron(points = [";
  bool firstPoint = true;
  for (const auto& point : this->points) {
    if (firstPoint) {
      firstPoint = false;
    } else {
      stream << ", ";
    }
    stream << "[" << point[0] << ", " << point[1] << ", " << point[2] << "]";
  }
  stream << "], faces = [";
  bool firstFace = true;
  for (const auto& face : this->faces) {
    if (firstFace) {
      firstFace = false;
    } else {
      stream << ", ";
    }
    stream << "[";
    bool firstIndex = true;
    for (const auto& index : face) {
      if (firstIndex) {
        firstIndex = false;
      } else {
        stream << ", ";
      }
      stream << index;
    }
    stream << "]";
  }
  if (this->colors.size() > 0) {
    stream << "], colors = [";
    bool firstColor = true;
    for (const auto& color : this->colors) {
      if (firstColor) {
        firstColor = false;
      } else {
        stream << ", ";
      }
      stream << "[" << color.r() << ", " << color.g() << ", " << color.b() << "]";
    }
  }

  if (this->color_indices.size() > 0) {
    stream << "], color_indices = [";
    bool firstColInd = true;
    for (const auto& colind : this->color_indices) {
      if (firstColInd) {
        firstColInd = false;
      } else {
        stream << ", ";
      }

      stream << colind;
    }
  }
  stream << "], convexity = " << this->convexity;
  if (this->nurbs) {
    stream << ", nurbs = " << this->nurbs->toString();
    if (this->nurbs->level == 0 && this->discretizer) stream << ", " << *this->discretizer;
  }
  if (this->nurbs_patch) stream << ", nurbs_patch = " << nurbs::toString(*this->nurbs_patch);
  if (this->fix_orientation && !this->nurbs && polyhedron_inside_out(this->points, this->faces)) {
    stream << ", orientation = \"reversed\"";
  }
  stream << ")";
  return stream.str();
}

int PolyhedronNode::nurbsMeshLevel(double maxEdgeLength) const
{
  if (this->nurbs->level > 0) return this->nurbs->level;
  // Treat the longest cage edge like a quarter circle: fn/fa/fs give the
  // wanted number of segments, each subdivision step doubles them.
  int segments = 8;
  if (this->discretizer) {
    segments = this->discretizer->getCircularSegmentCount(maxEdgeLength, 90.0).value_or(segments);
  }
  int level = 1;
  while ((1 << level) < segments && level < 6) level++;
  // A semi-sharp crease of sharpness s squeezes the rounding into a band of
  // roughly 2^-s of the edge, so it needs about s extra levels to look round.
  double maxSemiSharp = std::isinf(this->nurbs->default_crease) ? 0.0 : this->nurbs->default_crease;
  for (const auto& [key, s] : this->nurbs->crease) {
    if (!std::isinf(s)) maxSemiSharp = std::max(maxSemiSharp, s);
  }
  level = std::min(6, level + static_cast<int>(std::ceil(maxSemiSharp)));
  // Keep the mesh at a sane size for big cages.
  const double maxFaces = 2e6;
  while (level > 1 && static_cast<double>(this->faces.size()) * (1 << (2 * level)) > maxFaces) level--;
  return level;
}

std::unique_ptr<const Geometry> PolyhedronNode::createGeometry() const
{
  if (this->nurbs) {
    nurbs::NurbsCage cage;
    cage.points = this->points;
    cage.faces.reserve(this->faces.size());
    for (const auto& face : this->faces) cage.faces.emplace_back(face.begin(), face.end());
    // a cage wound the other way round (e.g. from mesh()) is turned around
    if (polyhedron_inside_out(cage.points, cage.faces)) {
      for (auto& face : cage.faces) std::reverse(face.begin(), face.end());
    }
    cage.spec = *this->nurbs;
    const std::string error = nurbs::validate(cage);
    if (!error.empty()) {
      LOG(message_group::Error, "polyhedron: %1$s", error);
      return PolySet::createEmpty();
    }
    NurbsEvalOptions options;
    options.level = nurbsMeshLevel(nurbs::maxEdgeLength(cage));
    options.convexity = this->convexity;
    options.colors = this->colors;
    options.color_indices = this->color_indices;
    return nurbs_evaluate(cage, options);
  }

  auto p = PolySet::createEmpty();
  p->setConvexity(this->convexity);
  p->vertices = this->points;
  p->indices = this->faces;
  // polyhedron() faces are clockwise seen from outside. A closed polyhedron
  // given completely the other way round (e.g. faces from mesh()) is kept as
  // it is instead of being turned inside out.
  const bool flip = !(this->fix_orientation && polyhedron_inside_out(this->points, this->faces));
  bool is_triangular = true;
  for (auto& poly : p->indices) {
    if (flip) std::reverse(poly.begin(), poly.end());
    if (is_triangular && poly.size() > 3) {
      is_triangular = false;
    }
  }
  p->setTriangular(is_triangular);
  p->colors = this->colors;
  p->color_indices = this->color_indices;
#ifdef ENABLE_OCCT
  if (this->nurbs_patch) {
    return BRepUtils::attachExact(std::move(p), ExactShape::nurbsSurface({*this->nurbs_patch}));
  }
  // Every face becomes an exact planar face, so a polyhedron does not turn a
  // model with round parts back into a mesh.
  return BRepUtils::attachFacetedExact(std::move(p));
#else
  return p;
#endif
}

std::shared_ptr<const Geometry> PolyhedronNode::dragPoint(const Vector3d& pt, const Vector3d& newpt,
                                                          const Vector3d& dir, DragResult& result)
{
  if (point_dragflags.empty()) return createGeometry();
  if (points_.size() != points.size()) dragBegin();

  // grabbed vertex = first point at pt that has a marked coordinate
  for (size_t i = 0; i < points_.size() && i < point_dragflags.size(); i++) {
    const int flags = point_dragflags[i];
    if (!flags || (points_[i] - pt).norm() > DRAG_TOL) continue;
    std::vector<DragMod> mods;
    const Vector3d target = dragConstrain(points_[i], newpt, dir, flags);
    for (int k = 0; k < 3; k++) {
      if (!(flags & (1 << k))) continue;
      points[i][k] = dragSnap(target[k], DRAG_SNAP);
      mods.push_back(makeDragMod("points", 0, {static_cast<int>(i), k}, points[i][k]));
    }
    result.modname = "polyhedron";
    result.line = py_line;
    result.mods = mods;
    result.anchor = points[i];
    break;
  }
  return createGeometry();
}

static std::shared_ptr<AbstractNode> builtin_polyhedron(
  const std::shared_ptr<const ModuleInstantiation>& inst, Arguments arguments)
{
  auto node = std::make_shared<PolyhedronNode>(inst);

  Parameters parameters =
    Parameters::parse(std::move(arguments), inst->location(), {"points", "faces", "convexity"});

  if (parameters["points"].type() != Value::Type::VECTOR) {
    LOG(message_group::Warning, inst->location(), parameters.documentRoot(),
        "Unable to convert points = %1$s to a vector of coordinates",
        parameters["points"].toEchoStringNoThrow());
    return node;
  }
  node->points.reserve(parameters["points"].toVector().size());
  for (const Value& pointValue : parameters["points"].toVector()) {
    Vector3d point;
    if (!pointValue.getVec3(point[0], point[1], point[2], 0.0) || !std::isfinite(point[0]) ||
        !std::isfinite(point[1]) || !std::isfinite(point[2])) {
      LOG(message_group::Warning, inst->location(), parameters.documentRoot(),
          "Unable to convert points[%1$d] = %2$s to a vec3 of numbers", node->points.size(),
          pointValue.toEchoStringNoThrow());
      node->points.push_back({0, 0, 0});
    } else {
      node->points.push_back(point);
    }
  }

  const Value *faces = &parameters["faces"];
  if (faces->type() != Value::Type::VECTOR) {
    LOG(message_group::Warning, inst->location(), parameters.documentRoot(),
        "Unable to convert faces = %1$s to a vector of vector of point indices",
        faces->toEchoStringNoThrow());
    return node;
  }
  size_t faceIndex = 0;
  node->faces.reserve(faces->toVector().size());
  for (const Value& faceValue : faces->toVector()) {
    if (faceValue.type() != Value::Type::VECTOR) {
      LOG(message_group::Warning, inst->location(), parameters.documentRoot(),
          "Unable to convert faces[%1$d] = %2$s to a vector of numbers", faceIndex,
          faceValue.toEchoStringNoThrow());
    } else {
      size_t pointIndexIndex = 0;
      IndexedFace face;
      for (const Value& pointIndexValue : faceValue.toVector()) {
        if (pointIndexValue.type() != Value::Type::NUMBER) {
          LOG(message_group::Warning, inst->location(), parameters.documentRoot(),
              "Unable to convert faces[%1$d][%2$d] = %3$s to a number", faceIndex, pointIndexIndex,
              pointIndexValue.toEchoStringNoThrow());
        } else {
          auto pointIndex = (size_t)pointIndexValue.toDouble();
          if (pointIndex < node->points.size()) {
            face.push_back(pointIndex);
          } else {
            LOG(message_group::Warning, inst->location(), parameters.documentRoot(),
                "Point index %1$d is out of bounds (from faces[%2$d][%3$d])", pointIndex, faceIndex,
                pointIndexIndex);
          }
        }
        pointIndexIndex++;
      }
      // FIXME: Print an error message if < 3 vertices are specified
      if (face.size() >= 3) {
        node->faces.push_back(std::move(face));
      }
    }
    faceIndex++;
  }

  node->convexity = (int)parameters["convexity"].toDouble();
  if (node->convexity < 1) node->convexity = 1;

  return node;
}

std::string OrganicNode::toString() const
{
  std::ostringstream stream;
  stream << "organic(points = [";
  bool firstPoint = true;
  for (const auto& point : this->points) {
    if (firstPoint) {
      firstPoint = false;
    } else {
      stream << ", ";
    }
    stream << "[" << point[0] << ", " << point[1] << ", " << point[2] << "]";
  }
  stream << "d=[" << d << ");";
  return stream.str();
}

std::unique_ptr<const Geometry> OrganicNode::createGeometry() const
{
  PolySet res = organic_resample(points, d);
  return std::make_unique<const PolySet>(res);
}

std::unique_ptr<const Geometry> EdgeNode::createGeometry() const
{
  if (this->size <= 0) return std::make_unique<Polygon2d>();

  double beg = 0;
  double end = size;
  if (center) {
    beg = -size / 2;
    end = size / 2;
  } else {
    beg = 0;
    end = size;
  }

  Edge1d e(beg, end);
  Barcode1d b(e);
  return std::make_unique<Barcode1d>(b);
}

std::unique_ptr<const Geometry> SquareNode::createGeometry() const
{
  if (this->x <= 0 || !std::isfinite(this->x) || this->y <= 0 || !std::isfinite(this->y)) {
    return std::make_unique<Polygon2d>();
  }

  Vector2d v1(0, 0);
  Vector2d v2(this->x, this->y);
  if (this->center) {
    v1 -= Vector2d(this->x / 2, this->y / 2);
    v2 -= Vector2d(this->x / 2, this->y / 2);
  }

  Outline2d o;
  o.vertices = {v1, {v2[0], v1[1]}, v2, {v1[0], v2[1]}};
#ifdef ENABLE_OCCT
  return BRepUtils::attachExact2D(std::make_unique<Polygon2d>(o), ExactShape::rect2d(v1, v2));
#else
  return std::make_unique<Polygon2d>(o);
#endif
}

static std::shared_ptr<AbstractNode> builtin_square(
  const std::shared_ptr<const ModuleInstantiation>& inst, Arguments arguments)
{
  auto node = std::make_shared<SquareNode>(inst);

  Parameters parameters = Parameters::parse(std::move(arguments), inst->location(), {"size", "center"});

  const auto& size = parameters["size"];
  if (size.isDefined()) {
    bool converted = false;
    converted |= size.getDouble(node->x);
    converted |= size.getDouble(node->y);
    converted |= size.getVec2(node->x, node->y);
    if (!converted) {
      LOG(message_group::Warning, inst->location(), parameters.documentRoot(),
          "Unable to convert square(size=%1$s, ...) parameter to a number or a vec2 of numbers",
          size.toEchoStringNoThrow());
    } else if (OpenSCAD::rangeCheck) {
      bool ok = true;
      ok &= (node->x > 0) && (node->y > 0);
      ok &= std::isfinite(node->x) && std::isfinite(node->y);
      if (!ok) {
        LOG(message_group::Warning, inst->location(), parameters.documentRoot(),
            "square(size=%1$s, ...)", size.toEchoStringNoThrow());
      }
    }
  }
  if (parameters["center"].type() == Value::Type::BOOL) {
    node->center = parameters["center"].toBool();
  }

  return node;
}

std::string CircleNode::toString() const
{
  std::ostringstream stream;
  stream << "circle(" << discretizer << ", r = " << r;
  if (angle != 360) stream << ", angle = " << angle;
  stream << ")";
  return stream.str();
}

std::unique_ptr<const Geometry> CircleNode::createGeometry() const
{
  if (this->r <= 0 || !std::isfinite(this->r) || angle <= 0 || angle > 360.0) {
    return std::make_unique<Polygon2d>();
  }

  int fragments = discretizer.getCircularSegmentCount(this->r, this->angle).value_or(3);
  Outline2d o;
  int fragments_div = fragments;
  if (this->angle < 360.0) {
    o.vertices.resize(fragments + 1);
    o.vertices[fragments] = {0, 0};
    fragments_div--;
  } else o.vertices.resize(fragments);
  for (int i = 0; i < fragments; ++i) {
    double phi = (this->angle * i) / fragments_div;
    o.vertices[i] = {this->r * cos_degrees(phi), this->r * sin_degrees(phi)};
  }
#ifdef ENABLE_OCCT
  // An explicit $fn asks for this polygon; without an exact disk the outline is used as profile.
  if (faceted()) return std::make_unique<Polygon2d>(o);
  return BRepUtils::attachExact2D(std::make_unique<Polygon2d>(o),
                                  ExactShape::circle2d(this->r, this->angle));
#else
  return std::make_unique<Polygon2d>(o);
#endif
}

static std::shared_ptr<AbstractNode> builtin_circle(
  const std::shared_ptr<const ModuleInstantiation>& inst, Arguments arguments)
{
  Parameters parameters =
    Parameters::parse(std::move(arguments), inst->location(), {"r"}, {"d", "angle"});
  parameters.set_caller("circle");
  auto node = std::make_shared<CircleNode>(inst, CurveDiscretizer(parameters, inst->location()));
  node->explicitSegments = hasCallArgument(*inst, "$fn");

  std::string dr_var;
  const auto r = parameters.lookupRadius(dr_var, "d", "r");
  if (r) {
    node->r = r->toDouble();
  }

  return node;
}

std::string PolygonNode::toString() const
{
  std::ostringstream stream;
  stream << "polygon(points = [";
  bool firstPoint = true;
  for (const auto& point : this->points) {
    if (firstPoint) {
      firstPoint = false;
    } else {
      stream << ", ";
    }
    stream << "[" << point[0] << ", " << point[1];
    if (point[2] != 0) stream << ", " << point[2];
    stream << "]";
  }
  stream << "], paths = ";
  if (this->paths.empty()) {
    stream << "undef";
  } else {
    stream << "[";
    bool firstPath = true;
    for (const auto& path : this->paths) {
      if (firstPath) {
        firstPath = false;
      } else {
        stream << ", ";
      }
      stream << "[";
      bool firstIndex = true;
      for (const auto& index : path) {
        if (firstIndex) {
          firstIndex = false;
        } else {
          stream << ", ";
        }
        stream << index;
      }
      stream << "]";
    }
    stream << "]";
  }
  stream << ", convexity = " << this->convexity << ", " << discretizer << ")";
  return stream.str();
}

VectorOfVector2d PolygonNode::createGeometry_sub(const std::vector<Vector3d>& points,
                                                 const std::vector<size_t>& path) const
{
  VectorOfVector2d result;
  int n = path.size();
  for (int i = 0; i < n; i++) {
    const auto& ptprev = points[path[(i + n - 1) % n]];
    const auto& ptcur = points[path[i]];
    const auto& ptnext = points[path[(i + 1) % n]];
    if (ptcur[2] == 0) result.push_back(ptcur.head<2>());  // normal point without radius
    else {
      double r = ptcur[2];  // do the corner calculations
      Vector3d dir1 = ptcur - ptprev;
      dir1[2] = 0;
      Vector3d dir2 = ptnext - ptcur;
      dir2[2] = 0;
      Vector3d cr = dir1.cross(dir2);
      Vector3d n1 = Vector3d(-dir1[1], dir1[0], 0).normalized();
      Vector3d n2 = Vector3d(-dir2[1], dir2[0], 0).normalized();
      if (cr[2] < 0) {
        n1 = -n1;
        n2 = -n2;
      }  // concave corner
      Vector3d res;
      linsystem(dir1, cr, dir2, ptnext + n2 * r - ptprev - n1 * r, res, nullptr);
      Vector3d st = ptprev + dir1 * res[0];
      st[2] = 0;
      Vector3d cent = st + r * n1;
      Vector3d en = cent - r * n2;
      double ang_st = atan2(-n1[1], -n1[0]);
      double ang_en = atan2(-n2[1], -n2[0]);
      result.push_back(st.head<2>());
      if (ang_en - ang_st > M_PI) ang_en -= 2 * M_PI;
      if (ang_st - ang_en > M_PI) ang_st -= 2 * M_PI;

      int segs = this->discretizer.getCircularSegmentCountAlt(r, ang_en - ang_st).value_or(3);
      for (int j = 0; j < segs; j++) {
        double ang = ang_st + (ang_en - ang_st) * (j + 1) / (segs + 1);
        result.push_back(Vector2d(cent[0] + r * cos(ang), cent[1] + r * sin(ang)));
      }
      result.push_back(en.head<2>());
    }
  }  // for
  return result;
}
extern bool pythonMainModuleInitialized;
std::unique_ptr<const Geometry> PolygonNode::createGeometry() const
{
  auto p = std::make_unique<Polygon2d>();
  if (this->paths.empty() && this->points.size() > 2) {
    Outline2d outline;
    std::vector<size_t> path;
    for (size_t i = 0; i < this->points.size(); i++) path.push_back(i);
    outline.vertices = createGeometry_sub(this->points, path);
    p->addOutline(outline);
  } else {
    bool positive = true;  // First outline is positive
    for (const auto& path : this->paths) {
      Outline2d outline;
      outline.positive = positive;
      outline.vertices = createGeometry_sub(this->points, path);
      p->addOutline(outline);
      positive = false;  // Subsequent outlines are holes
    }
  }
  if (p->outlines().size() > 0) {
    p->setConvexity(convexity);
  }
  return p;
}

std::string PolylineNode::toString() const
{
  std::ostringstream stream;
  stream << "polyline(points = [";
  bool firstPoint = true;
  for (const auto& point : this->points) {
    if (firstPoint) {
      firstPoint = false;
    } else {
      stream << ", ";
    }
    stream << "[" << point[0] << ", " << point[1];
    if (point[2] != 0) stream << ", " << point[2];
    stream << "]";
  }
  stream << "])";
  return stream.str();
}

std::unique_ptr<const Geometry> PolylineNode::createGeometry() const
{
  bool is_3d = false;
  for (const auto& pt : points) {
    if (pt[2] != 0) is_3d = true;
  }
  if (!is_3d) {
    auto p = std::make_unique<Polygon2d>();
    Outline2d outline;
    std::vector<size_t> path;
    for (const auto& pt : points) outline.vertices.push_back(pt.head<2>());
    outline.color = *OpenSCAD::parse_color("#ff0000ff");
    p->addPolyline(outline);
    return p;
  } else {
    auto p = std::make_unique<PolySet>(3, /*convex*/ true);
    p->polylines.push_back(points);
    return p;
  }
}

std::string SplineNode::toString() const
{
  std::ostringstream stream;
  stream << "polygon(points = [";
  bool firstPoint = true;
  for (const auto& point : this->points) {
    if (firstPoint) {
      firstPoint = false;
    } else {
      stream << ", ";
    }
    stream << "[" << point[0] << ", " << point[1] << "]";
  }
  stream << "], fn = " << this->fn << "fa = " << this->fa << ", fs = " << this->fs << ")";
  return stream.str();
}

std::vector<Vector2d> SplineNode::draw_arc(int fn, const Vector2d& tang1, double l1,
                                           const Vector2d& tang2, double l2,
                                           const Vector2d& cornerpt) const
{
  std::vector<Vector2d> result;
  if (fn == 1) result.push_back(cornerpt);
  else {
    // estimate ellipsis circumfence
    double l = (l1 - l2) / (l1 + l2);
    double circ = (l1 + l2) * M_PI * (1 + (3 * l * l) / (10 + sqrt(4 - 3 * l * l)));
    Vector2d vx = -tang1 * (l1 - circ / (8 * fn));
    Vector2d vy = tang2 * (l2 - circ / (8 * fn));
    //        printf("i=%d vx %g/%g vy %g/%g\n",i,vx[0], vx[1], vy[0], vy[1]);
    for (int j = 0; j <= fn - 1; j++) {
      double ang = M_PI / 2.0 * j / (fn - 1);
      Vector2d pt = cornerpt + vx * (1 - sin(ang)) + vy * (1 - cos(ang));
      result.push_back(pt);
    }
  }
  return result;
}
std::unique_ptr<const Geometry> SplineNode::createGeometry() const
{
  auto p = std::make_unique<Polygon2d>();
  Outline2d result;
  Vector3d dirz(0, 0, 1);
  Vector3d res;

  std::vector<Vector3d> tangent;
  int n = this->points.size();
  for (int i = 0; i < n; i++) {
    Vector2d dir = (this->points[(i + 1) % n] - this->points[(i + n - 1) % n]).normalized();
    tangent.push_back(Vector3d(dir[0], dir[1], 0));
  }
  for (int i = 0; i < n; i++) {
    // point at corner
    int fn = 1;
    if (this->fn > 0 && this->fn > fn) fn = this->fn;
    if (this->fa > 0 && 90.0 / this->fa > fn) fn = 90.0 / this->fa;

    bool convex = true;
    Vector2d diff = this->points[(i + 1) % n] - this->points[i];
    if (linsystem(tangent[i], tangent[(i + 1) % n], dirz, Vector3d(diff[0], diff[1], 0), res, nullptr))
      convex = false;
    if (res[0] < -1e-6 || res[1] < -1e-6) convex = false;
    if (convex) {
      Vector2d cornerpt = this->points[i] + res[0] * tangent[i].head<2>();
      auto pts =
        draw_arc(fn, tangent[i].head<2>(), res[0], tangent[(i + 1) % n].head<2>(), res[1], cornerpt);
      for (const Vector2d& pt : pts) result.vertices.push_back(pt);

    } else {
      // create midpoint
      Vector2d midpt = (this->points[i] + this->points[(i + 1) % n]) / 2.0;
      Vector2d dir = (this->points[(i + 1) % n] - this->points[i]).normalized();

      // Mid tangent
      Vector2d midtang = (tangent[i] + tangent[(i + 1) % n]).normalized().head<2>().normalized();

      // flip mid tangent
      double l = midtang.dot(dir);
      midtang = 2 * dir * l - midtang;

      Vector2d diff = midpt - this->points[i];

      // 1st arc
      if (linsystem(tangent[i], Vector3d(midtang[0], midtang[1], 0), dirz, Vector3d(diff[0], diff[1], 0),
                    res, nullptr))
        printf("prog errr\n");
      Vector2d cornerpt1 = this->points[i] + res[0] * tangent[i].head<2>();
      auto pts = draw_arc(fn, tangent[i].head<2>(), res[0], midtang, res[1], cornerpt1);
      for (const Vector2d& pt : pts) result.vertices.push_back(pt);

      // 2nd arc
      if (linsystem(Vector3d(midtang[0], midtang[1], 0), tangent[(i + 1) % n], dirz,
                    Vector3d(diff[0], diff[1], 0), res, nullptr))
        printf("prog errr\n");
      Vector2d cornerpt2 = this->points[(i + 1) % n] - res[1] * tangent[(i + 1) % n].head<2>();
      auto pts2 = draw_arc(fn, midtang, res[0], tangent[(i + 1) % n].head<2>(), res[1], cornerpt2);
      for (const Vector2d& pt : pts2) result.vertices.push_back(pt);

      //      result.vertices.push_back(this->points[i]); // Debug pt
    }
  }
  p->addOutline(result);
  return p;
}

static std::shared_ptr<AbstractNode> builtin_polygon(
  const std::shared_ptr<const ModuleInstantiation>& inst, Arguments arguments)
{
  auto node = std::make_shared<PolygonNode>(inst, CurveDiscretizer(3));

  Parameters parameters =
    Parameters::parse(std::move(arguments), inst->location(), {"points", "paths", "convexity"});

  if (parameters["points"].type() != Value::Type::VECTOR) {
    LOG(message_group::Warning, inst->location(), parameters.documentRoot(),
        "Unable to convert points = %1$s to a vector of coordinates",
        parameters["points"].toEchoStringNoThrow());
    return node;
  }
  for (const Value& pointValue : parameters["points"].toVector()) {
    Vector3d point(0, 0, 0);
    if (!pointValue.getVec2(point[0], point[1]) || !std::isfinite(point[0]) ||
        !std::isfinite(point[1])) {
      LOG(message_group::Warning, inst->location(), parameters.documentRoot(),
          "Unable to convert points[%1$d] = %2$s to a vec2 of numbers", node->points.size(),
          pointValue.toEchoStringNoThrow());
      node->points.push_back({0, 0, 0});
    } else {
      node->points.push_back(point);
    }
  }

  if (parameters["paths"].type() == Value::Type::VECTOR) {
    size_t pathIndex = 0;
    for (const Value& pathValue : parameters["paths"].toVector()) {
      if (pathValue.type() != Value::Type::VECTOR) {
        LOG(message_group::Warning, inst->location(), parameters.documentRoot(),
            "Unable to convert paths[%1$d] = %2$s to a vector of numbers", pathIndex,
            pathValue.toEchoStringNoThrow());
      } else {
        size_t pointIndexIndex = 0;
        std::vector<size_t> path;
        for (const Value& pointIndexValue : pathValue.toVector()) {
          if (pointIndexValue.type() != Value::Type::NUMBER) {
            LOG(message_group::Warning, inst->location(), parameters.documentRoot(),
                "Unable to convert paths[%1$d][%2$d] = %3$s to a number", pathIndex, pointIndexIndex,
                pointIndexValue.toEchoStringNoThrow());
          } else {
            auto pointIndex = (size_t)pointIndexValue.toDouble();
            if (pointIndex < node->points.size()) {
              path.push_back(pointIndex);
            } else {
              LOG(message_group::Warning, inst->location(), parameters.documentRoot(),
                  "Point index %1$d is out of bounds (from paths[%2$d][%3$d])", pointIndex, pathIndex,
                  pointIndexIndex);
            }
          }
          pointIndexIndex++;
        }
        node->paths.push_back(std::move(path));
      }
      pathIndex++;
    }
  } else if (parameters["paths"].type() != Value::Type::UNDEFINED) {
    LOG(message_group::Warning, inst->location(), parameters.documentRoot(),
        "Unable to convert paths = %1$s to a vector of vector of point indices",
        parameters["paths"].toEchoStringNoThrow());
    return node;
  }

  node->convexity = (int)parameters["convexity"].toDouble();
  if (node->convexity < 1) node->convexity = 1;

  return node;
}

void register_builtin_primitives()
{
  Builtins::init("cube", new BuiltinModule(builtin_cube),
                 {
                   "cube(size)",
                   "cube([width, depth, height])",
                   "cube([width, depth, height], center = true)",
                 });

  Builtins::init("sphere", new BuiltinModule(builtin_sphere),
                 {
                   "sphere(radius)",
                   "sphere(r = radius)",
                   "sphere(d = diameter)",
                   "sphere(r = radius, style = \"octa\")",
                 });

  Builtins::init("cylinder", new BuiltinModule(builtin_cylinder),
                 {
                   "cylinder(h, r1, r2)",
                   "cylinder(h = height, r = radius, center = true)",
                   "cylinder(h = height, r1 = bottom, r2 = top, center = true)",
                   "cylinder(h = height, d = diameter, center = true)",
                   "cylinder(h = height, d1 = bottom, d2 = top, center = true)",
                 });

  Builtins::init("polyhedron", new BuiltinModule(builtin_polyhedron),
                 {
                   "polyhedron(points, faces, convexity)",
                 });

  Builtins::init("square", new BuiltinModule(builtin_square),
                 {
                   "square(size, center = true)",
                   "square([width,height], center = true)",
                 });

  Builtins::init("circle", new BuiltinModule(builtin_circle),
                 {
                   "circle(radius)",
                   "circle(r = radius)",
                   "circle(d = diameter)",
                 });

  Builtins::init("polygon", new BuiltinModule(builtin_polygon),
                 {
                   "polygon([points])",
                   "polygon([points], [paths])",
                 });
}
