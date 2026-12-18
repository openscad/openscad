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

#include <cstddef>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "core/CurveDiscretizer.h"
#include "core/ModuleInstantiation.h"
#include "core/node.h"
#include "geometry/Geometry.h"
#include "geometry/GeometryUtils.h"
#include "geometry/linalg.h"
#include "geometry/nurbs/NurbsPatch.h"
#include "geometry/nurbs/NurbsSpec.h"

PolySet organic_resample(const std::vector<Vector3d>& points, double max_mesh_size, double alpha = -1.0);
class PolySet;

class CubeNode : public LeafNode
{
public:
  CubeNode(std::shared_ptr<const ModuleInstantiation> mi) : LeafNode(std::move(mi)) {}
  std::string toString() const override
  {
    std::ostringstream stream;
    stream << "cube(size = [" << dim[0] << ", " << dim[1] << ", " << dim[2] << "], center = ";
    if (center[0] == center[1] && center[1] == center[2])
      stream << ((center[0] == 0) ? "true" : "false");
    else {
      stream << "\"";
      for (int i = 0; i < 3; i++) {
        if (center[i] < 0) stream << "-";
        if (center[i] == 0) stream << "|";
        if (center[i] > 0) stream << "+";
      }
      stream << "\"";
    }
    stream << ")";
    return stream.str();
  }
  std::string name() const override { return "cube"; }
  std::unique_ptr<const Geometry> createGeometry() const override;
  virtual std::shared_ptr<const Geometry> dragPoint(const Vector3d& pt, const Vector3d& delta,
                                                    const Vector3d& dir, DragResult& result) override;
  void dragBegin() override;

  double dim[3] = {1, 1, 1};
  // drag flags: bit 0..2 size[0..2] marked, bit 3 scalar size marked
  int dragflags = 0;
  double dim_[3] = {0, 0, 0};
  int center[3] = {1, 1, 1};  // -1 means negative side, 0 means centered, 1 means positive side
};

std::unique_ptr<const Geometry> sphereCreateFuncGeometry(void *funcptr, double fs, int n);

class SphereNode : public LeafNode
{
public:
  SphereNode(std::shared_ptr<const ModuleInstantiation> mi, CurveDiscretizer discretizer)
    : LeafNode(std::move(mi)), discretizer(std::move(discretizer))
  {
  }
  std::string toString() const override;
  std::string name() const override { return "sphere"; }
  std::unique_ptr<const Geometry> createGeometry() const override;
  virtual std::shared_ptr<const Geometry> dragPoint(const Vector3d& pt, const Vector3d& delta,
                                                    const Vector3d& dir, DragResult& result) override;

  CurveDiscretizer discretizer;
  double r = 1;
#ifdef ENABLE_PYTHON
  void *r_func = nullptr;
  std::string func_hash;
#endif
  void dragBegin() override { r_ = r; }
  double r_ = 0;      // radius at drag start
  int dragflags = 0;  // bit 0: r marked, bit 1: d marked
  // "orig": rings of latitude; "octa": subdivided octahedron, see createGeometryOcta()
  std::string style = "orig";

private:
  std::unique_ptr<PolySet> createGeometryOrig(int num_fragments) const;
  std::unique_ptr<PolySet> createGeometryOcta(int num_fragments) const;
};

// CylinderNode::dragflags: which python parameter was given as marked value
enum CylinderDragFlags {
  CYL_DRAG_R = 1,
  CYL_DRAG_H = 2,
  CYL_DRAG_R1 = 4,
  CYL_DRAG_R2 = 8,
  CYL_DRAG_D = 16,
  CYL_DRAG_D1 = 32,
  CYL_DRAG_D2 = 64,
  CYL_DRAG_ANGLE = 128,
};

class CylinderNode : public LeafNode
{
public:
  CylinderNode(std::shared_ptr<const ModuleInstantiation> mi, CurveDiscretizer discretizer)
    : LeafNode(std::move(mi)), discretizer(std::move(discretizer))
  {
  }
  std::string toString() const override;
  std::string name() const override { return "cylinder"; }
  std::unique_ptr<const Geometry> createGeometry() const override;
  virtual std::shared_ptr<const Geometry> dragPoint(const Vector3d& pt, const Vector3d& delta,
                                                    const Vector3d& dir, DragResult& result) override;

  CurveDiscretizer discretizer;
  double r1 = 1, r2 = 1, h = 1;
  double angle = 360;
  bool center = false;
  /// $fn was given at the call (not inherited): the polygon is intended, so the
  /// exact (STEP) geometry is the faceted solid too, not a round cylinder.
  bool explicitSegments = false;
  std::string cacheKeySuffix() const override { return faceted() ? "/*faceted*/" : ""; }
  bool faceted() const { return explicitSegments && discretizer.hasFixedSegmentCount(); }
  void dragBegin() override;
  double r1_ = 0, r2_ = 0, h_ = 0, angle_ = 360;  // values at drag start
  // drag flags, see the CYL_DRAG_* constants in primitives.cc
  int dragflags = 0;
};

class PolyhedronNode : public LeafNode
{
public:
  PolyhedronNode(std::shared_ptr<const ModuleInstantiation> mi) : LeafNode(std::move(mi)) {}
  std::string toString() const override;
  std::string name() const override { return "polyhedron"; }
  std::unique_ptr<const Geometry> createGeometry() const override;

  std::vector<Vector3d> points;
  std::vector<IndexedFace> faces;
  int convexity = 1;
  virtual std::shared_ptr<const Geometry> dragPoint(const Vector3d& pt, const Vector3d& delta,
                                                    const Vector3d& dir, DragResult& result) override;
  void dragBegin() override { points_ = points; }
  std::vector<Vector3d> points_;       // points at drag start
  std::vector<int> point_dragflags;    // per point: bit 0..2 x,y,z marked (empty = none)
  std::vector<int32_t> color_indices;  // when present, must be same size as faces
  std::vector<Color4f> colors;

  // Optional NURBS attributes: when set, points/faces are the control cage of
  // a smooth (subdivision / NURBS) surface instead of the final geometry.
  std::shared_ptr<const NurbsSpec> nurbs;
  // Set by nurbs_surface(): points/faces are its tessellation, the patch is the
  // exact surface (attached as B-spline face when exact geometry is on).
  std::shared_ptr<const nurbs::NurbsPatch> nurbs_patch;
  // Python polyhedron(): keep a closed polyhedron whose faces are all the
  // other way round (e.g. from mesh()) instead of building it inside out.
  // The SCAD language keeps the OpenSCAD behaviour.
  bool fix_orientation = false;
  // fn/fa/fs at creation time, used to derive the NURBS mesh level when nurbs->level == 0
  std::optional<CurveDiscretizer> discretizer;

private:
  int nurbsMeshLevel(double maxEdgeLength) const;
};

class OrganicNode : public LeafNode
{
public:
  OrganicNode(std::shared_ptr<const ModuleInstantiation> mi) : LeafNode(std::move(mi)) {}
  std::string toString() const override;
  std::string name() const override { return "polyhedron"; }
  std::unique_ptr<const Geometry> createGeometry() const override;

  std::vector<Vector3d> points;
  double d;
};

class EdgeNode : public LeafNode
{
public:
  EdgeNode(std::shared_ptr<const ModuleInstantiation> mi) : LeafNode(std::move(mi)) {}
  std::string toString() const override
  {
    std::ostringstream stream;
    stream << "edge(size = " << size << ", center = " << (center ? "true" : "false") << ")";
    return stream.str();
  }
  std::string name() const override { return "edge"; }
  std::unique_ptr<const Geometry> createGeometry() const override;

  double size = 1;
  bool center = false;
};

class SquareNode : public LeafNode
{
public:
  SquareNode(std::shared_ptr<const ModuleInstantiation> mi) : LeafNode(std::move(mi)) {}
  std::string toString() const override
  {
    std::ostringstream stream;
    stream << "square(size = [" << x << ", " << y << "], center = " << (center ? "true" : "false")
           << ")";
    return stream.str();
  }
  std::string name() const override { return "square"; }
  std::unique_ptr<const Geometry> createGeometry() const override;

  double x = 1, y = 1;
  bool center = false;
};

class CircleNode : public LeafNode
{
public:
  CircleNode(std::shared_ptr<const ModuleInstantiation> mi, CurveDiscretizer discretizer)
    : LeafNode(std::move(mi)), discretizer(std::move(discretizer))
  {
  }
  std::string toString() const override;
  std::string name() const override { return "circle"; }
  std::unique_ptr<const Geometry> createGeometry() const override;

  /// $fn was given at the call (not inherited): the polygon is intended, so the
  /// exact profile is the polygon too, not a round disk.
  bool explicitSegments = false;
  std::string cacheKeySuffix() const override { return faceted() ? "/*faceted*/" : ""; }
  bool faceted() const { return explicitSegments && discretizer.hasFixedSegmentCount(); }
  CurveDiscretizer discretizer;
  double r = 1;
  double angle = 360;
};

class PolygonNode : public LeafNode
{
public:
  PolygonNode(std::shared_ptr<const ModuleInstantiation> mi, CurveDiscretizer discretizer)
    : LeafNode(std::move(mi)), discretizer(std::move(discretizer))
  {
  }
  std::string toString() const override;
  std::string name() const override { return "polygon"; }
  std::unique_ptr<const Geometry> createGeometry() const override;

  std::vector<Vector3d> points;
  std::vector<std::vector<size_t>> paths;
  int convexity = 1;
  VectorOfVector2d createGeometry_sub(const std::vector<Vector3d>& points,
                                      const std::vector<size_t>& path) const;
  CurveDiscretizer discretizer;
};

class PolylineNode : public LeafNode
{
public:
  PolylineNode(std::shared_ptr<const ModuleInstantiation> mi, CurveDiscretizer discretizer)
    : LeafNode(std::move(mi)), discretizer(std::move(discretizer))
  {
  }
  std::string toString() const override;
  std::string name() const override { return "polyline"; }
  std::unique_ptr<const Geometry> createGeometry() const override;

  std::vector<Vector3d> points;
  CurveDiscretizer discretizer;
};

class SplineNode : public LeafNode
{
public:
  SplineNode(std::shared_ptr<const ModuleInstantiation> mi) : LeafNode(std::move(mi)) {}
  std::string toString() const override;
  std::string name() const override { return "spline"; }
  std::vector<Vector2d> draw_arc(int fn, const Vector2d& tang1, double l1, const Vector2d& tang2,
                                 double l2, const Vector2d& cornerpt) const;
  std::unique_ptr<const Geometry> createGeometry() const override;

  std::vector<Vector2d> points;
  double fn, fa, fs;
};

class SheetNode : public LeafNode
{
public:
  VISITABLE();
  SheetNode(std::shared_ptr<const ModuleInstantiation> mi) : LeafNode(std::move(mi)) {}
  std::string toString() const override;
  std::string name() const override { return "sheet"; }
#ifdef ENABLE_PYTHON
  void *func = nullptr;
  std::string func_hash;
#endif
  double imin, imax, jmin, jmax;
  bool ispan, jspan;
  int convexity{1};
  std::unique_ptr<const Geometry> createGeometry() const override;
  double fs;
};
