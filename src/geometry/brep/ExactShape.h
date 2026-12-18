#pragma once

#ifdef ENABLE_OCCT

#include <array>
#include <functional>
#include <iosfwd>
#include <memory>
#include <string>
#include <vector>

#include "core/enums.h"
#include "geometry/linalg.h"
#include "geometry/nurbs/NurbsCage.h"

class TopoDS_Shape;

/**
 * An exact (B-Rep) solid that is only computed when somebody asks for it.
 *
 * An ExactShape is a node in a small recipe tree: a primitive, a transformed
 * child, or a boolean of children. Building the tree is cheap and touches no
 * OpenCASCADE code; shape() evaluates the recipe on first use (thread safe),
 * caches the result and releases the recipe. Rendering and mesh exports never
 * call shape(), so they pay nothing for exact geometry.
 *
 * Nodes are immutable and shared between geometries (cache, copies), which is
 * why all factories return shared_ptr<const ExactShape>.
 */
class ExactShape
{
public:
  ~ExactShape();
  ExactShape(const ExactShape&) = delete;
  ExactShape& operator=(const ExactShape&) = delete;

  /// Sphere of radius r around the origin
  static std::shared_ptr<const ExactShape> sphere(double r);
  /// Axis aligned box between the corners p1 and p2
  static std::shared_ptr<const ExactShape> box(const Vector3d& p1, const Vector3d& p2);
  /// Cylinder/cone along +z from z1 to z2, radius r1 at z1 and r2 at z2 (either may be 0),
  /// restricted to the sector 0..angle degrees around +z (angle in (0, 360])
  static std::shared_ptr<const ExactShape> cylinder(double r1, double r2, double z1, double z2,
                                                    double angle);
  // --- 2D profiles: planar faces in the plane z = 0 -------------------------
  /// Disk of radius r around the origin, or the sector 0..angle degrees (angle in (0, 360])
  static std::shared_ptr<const ExactShape> circle2d(double r, double angle);
  /// Axis aligned rectangle between the corners p1 and p2
  static std::shared_ptr<const ExactShape> rect2d(const Vector2d& p1, const Vector2d& p2);
  /// Face(s) bounded by polygon outlines, as in a sanitized Polygon2d: counter-clockwise
  /// outlines are material, clockwise ones are holes of the smallest outline containing them.
  /// Exact for straight edges; the fallback for profiles without exact data.
  static std::shared_ptr<const ExactShape> polygons2d(std::vector<std::vector<Vector2d>> outlines);

  // --- sweeps of 2D profiles ---------------------------------------------------
  /**
   * Linear extrusion: profile (in the plane z = 0) is placed by placement, moved by base and
   * swept along height. scale != 1 shrinks/grows the top uniformly about the profile origin
   * (a ruled loft; 0 gives a point).
   */
  static std::shared_ptr<const ExactShape> prism(std::shared_ptr<const ExactShape> profile,
                                                 const Transform3d& placement, const Vector3d& base,
                                                 const Vector3d& height, double scale);
  /// Revolution of profile (x = radius, y = height) around +z, starting at start degrees from +x
  /// and sweeping angle degrees (negative: clockwise)
  static std::shared_ptr<const ExactShape> revolve(std::shared_ptr<const ExactShape> profile,
                                                   double start, double angle);

  /**
   * Closed solid bounded by planar polygons, e.g. a mesh whose faces are planar by
   * construction (a cylinder with explicit $fn). faces index into vertices; the
   * solid is oriented outwards whatever the winding. Fails if a face is not planar
   * or the faces do not close up.
   */
  static std::shared_ptr<const ExactShape> faceted(std::vector<Vector3d> vertices,
                                                   std::vector<std::vector<int>> faces);

  /**
   * Exact NURBS surface: one B-spline face per patch, sewn along common borders.
   * A closed result is a solid, an open one a shell. Fails (no shape) if a patch
   * cannot be represented, so the mesh is used instead.
   */
  static std::shared_ptr<const ExactShape> nurbsSurface(std::vector<nurbs::NurbsPatch> patches);
  /// Same for the limit surface of a NURBS cage; the patches are only extracted when the
  /// exact shape is needed (e.g. STEP export), at the given subdivision level
  static std::shared_ptr<const ExactShape> nurbsCage(nurbs::NurbsCage cage, int level);
  /// Faces of all children sewn into one surface/solid (concat()); nullptr unless all are sewable()
  static std::shared_ptr<const ExactShape> sewn(std::vector<std::shared_ptr<const ExactShape>> children);
  /// True for surfaces that concat() may sew: made by nurbsSurface()/sewn(), possibly transformed
  [[nodiscard]] bool sewable() const;

  /// An already computed solid, e.g. read from a STEP file
  static std::shared_ptr<const ExactShape> fromShape(const TopoDS_Shape& shape);
  /// child transformed by mat
  static std::shared_ptr<const ExactShape> transformed(std::shared_ptr<const ExactShape> child,
                                                       const Transform3d& mat);
  /// UNION, DIFFERENCE (first minus all others) or INTERSECTION of children; nullptr for other ops
  static std::shared_ptr<const ExactShape> boolean(
    OpenSCADOperator op, std::vector<std::shared_ptr<const ExactShape>> children);

  /// The exact solid, computed on first call. nullptr if OpenCASCADE could not build it
  /// (a warning is logged once in that case).
  [[nodiscard]] const TopoDS_Shape *shape() const;

private:
  friend struct ExactShapeFactory;
  struct Impl;
  explicit ExactShape(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
};

namespace ExactShapeUtils {
/**
 * Split closed (periodic) faces such as a full sphere or cylinder into several
 * non-closed faces. Used as a fallback for STEP export: on a closed surface a
 * single boundary loop is ambiguous, and when the loop runs through a pole
 * (e.g. a sphere centered on the edge of a plate) OCCT's STEP translation keeps
 * the wrong side of it. Returns shape unchanged if splitting fails.
 */
TopoDS_Shape splitClosedFaces(const TopoDS_Shape& shape);

/**
 * Read a STEP file with OpenCASCADE's reader (units converted to mm).
 * Returns false and sets error if the file cannot be read or holds no geometry.
 */
bool readStep(const std::string& filename, TopoDS_Shape& shape, std::string& error);

/// Length of the diagonal of the bounding box of shape (0 if empty)
double boundingDiagonal(const TopoDS_Shape& shape);

/// Number of faces in shape
int faceCount(const TopoDS_Shape& shape);

/// Faces of shape counted by surface type, e.g. "9 planar, 3 cylindrical, 1 spherical"
/// (types in a fixed order, absent types left out)
std::string faceTypeSummary(const TopoDS_Shape& shape);

/// Number of solids in shape and their total volume
void solidInfo(const TopoDS_Shape& shape, int& solids, double& volume);

/// A triangle mesh of a shape. Triangles are oriented counter-clockwise seen from
/// outside, like OpenSCAD's PolySets.
struct Triangulation {
  std::vector<Vector3d> vertices;
  std::vector<std::array<int, 3>> triangles;
};

/**
 * Triangulate shape with BRepMesh. linearDeflection is the maximum chord distance
 * in mm, angularDeflection the maximum angle between adjacent segments in radians.
 */
bool triangulate(const TopoDS_Shape& shape, double linearDeflection, double angularDeflection,
                 Triangulation& result);

// --- STEP files -------------------------------------------------------------------
// These keep all OpenCASCADE headers inside ExactShape.cc. Newer OCCT versions pull
// in OCCT's class Message from many headers, which clashes with OpenSCAD's struct
// Message (utils/printutils.h); no file may see both.

struct StepImport {
  std::shared_ptr<const ExactShape> exact;  ///< the solids, if the file holds any
  Triangulation mesh;                       ///< triangles of all faces (not welded)
  std::string error;                        ///< why the import failed
};

/**
 * Read a STEP file and triangulate it. segmentsFor(r) gives the number of segments
 * of a full circle of radius r; the mesh is as fine as such a circle the size of the
 * model. Returns false with result.error set if the file cannot be read or meshed.
 */
bool importStep(const std::string& filename, const std::function<int(double)>& segmentsFor,
                StepImport& result);

struct StepWriteOptions {
  std::string title;       ///< product name
  std::string sourceFile;  ///< FILE_NAME in the header
  std::string creator;     ///< originating system
};

struct StepWriteResult {
  bool ok = false;      ///< the file was written to the stream and passed the self check
  std::string report;   ///< e.g. "1 solid, 4 faces (3 planar, 1 spherical)"
  std::string warning;  ///< why nothing was written
};

/**
 * Write solids (all of them computed) as one STEP file to output. The file is read
 * back and its volume compared with the solids; on a mismatch it is written again
 * with closed faces split, and if that fails too nothing is written.
 */
StepWriteResult writeStep(const std::vector<std::shared_ptr<const ExactShape>>& solids,
                          std::ostream& output, const StepWriteOptions& options);
}  // namespace ExactShapeUtils

#endif  // ENABLE_OCCT
