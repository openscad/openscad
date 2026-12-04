#ifdef ENABLE_OCCT

#include "geometry/brep/BRepGeometry.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <array>
#include <cmath>
#include <filesystem>
#include <map>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <boost/functional/hash.hpp>

#include <BRep_Builder.hxx>
#include <IFSelect_ReturnStatus.hxx>
#include <Interface_Static.hxx>
#include <APIHeaderSection_MakeHeader.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <STEPControl_Reader.hxx>
#include <STEPControl_Writer.hxx>
#include <Standard_Failure.hxx>
#include <TCollection_HAsciiString.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Shape.hxx>

#include "Feature.h"
#include "core/AST.h"
#include "core/CurveDiscretizer.h"
#include "core/LinearExtrudeNode.h"
#include "core/RotateExtrudeNode.h"
#include "geometry/Geometry.h"
#include "geometry/PolySetBuilder.h"
#include "geometry/PolySetUtils.h"
#include "io/export.h"
#include "utils/printutils.h"
#ifdef ENABLE_MANIFOLD
#include "geometry/brep/BRepManifoldGeometry.h"
#endif

namespace {

/// Collect the exact shapes of geom (evaluating them). Fails if any non-empty part
/// has no exact solid, or if OpenCASCADE could not compute it.
bool collectShapes(const std::shared_ptr<const Geometry>& geom,
                   std::vector<const TopoDS_Shape *>& shapes, bool& anyExact)
{
  if (!geom || geom->isEmpty()) return true;
  if (const auto list = std::dynamic_pointer_cast<const GeometryList>(geom)) {
    bool ok = true;
    for (const auto& item : list->flatten()) {
      ok &= collectShapes(item.second, shapes, anyExact);
    }
    return ok;
  }
  if (const auto exact = BRepUtils::exactOf(geom.get())) {
    anyExact = true;
    if (const TopoDS_Shape *s = exact->shape()) {
      shapes.push_back(s);
      return true;
    }
  }
  return false;
}

double volumeOf(const TopoDS_Shape& shape)
{
  GProp_GProps props;
  BRepGProp::VolumeProperties(shape, props);
  return props.Mass();
}

/// Read the written file back and compare its volume with the solid it was made
/// from. OCCT's STEP writer can silently drop parts of a solid in degenerate
/// configurations (see ExactShape::genericAxes()); a mesh export is better than
/// an exact file that is wrong.
enum class Roundtrip { Ok, Mismatch, Unreadable };

/// Read the written file back and compare its volume with the solid it was made
/// from. OCCT's STEP translation can silently keep the wrong side of a face in
/// degenerate configurations (see ExactShapeUtils::splitClosedFaces()).
Roundtrip checkRoundtrip(const TopoDS_Shape& shape, const std::string& file, double& actual)
{
  STEPControl_Reader reader;
  if (reader.ReadFile(file.c_str()) != IFSelect_RetDone || reader.TransferRoots() == 0) {
    return Roundtrip::Unreadable;
  }
  const double expected = volumeOf(shape);
  actual = volumeOf(reader.OneShape());
  return std::abs(actual - expected) <= 1e-6 * std::max(1.0, std::abs(expected)) ? Roundtrip::Ok
                                                                                 : Roundtrip::Mismatch;
}

bool writeStepFile(const TopoDS_Shape& shape, const std::string& file, const ExportInfo& exportInfo)
{
  STEPControl_Writer writer;
  Interface_Static::SetCVal("write.step.schema", "AP214IS");
  Interface_Static::SetCVal("write.step.unit", "MM");
  if (!exportInfo.title.empty()) {
    Interface_Static::SetCVal("write.step.product.name", exportInfo.title.c_str());
  }
  if (writer.Transfer(shape, STEPControl_AsIs) != IFSelect_RetDone) return false;

  // Same header as the faceted exporter instead of OCCT's "Open CASCADE Model"
  APIHeaderSection_MakeHeader header(writer.Model());
  header.SetDescriptionValue(1, new TCollection_HAsciiString("PythonSCAD Model"));
  header.SetName(new TCollection_HAsciiString(exportInfo.sourceFilePath.c_str()));
  header.SetAuthorValue(1, new TCollection_HAsciiString(""));
  header.SetOrganizationValue(1, new TCollection_HAsciiString(""));
  header.SetOriginatingSystem(new TCollection_HAsciiString(EXPORT_CREATOR));

  return writer.Write(file.c_str()) == IFSelect_RetDone;
}

/// Write shape as STEP and verify the file by reading it back. If the check fails,
/// retry once with closed faces split; if that fails too, return false so the
/// caller exports the mesh instead of an exact file that is wrong.
/// OCCT's STEP writer only writes to a file name (stream output appeared in 7.7),
/// so go through a temporary file to stay compatible with older distro packages.
bool writeStepToStream(const TopoDS_Shape& shape, std::ostream& output, const ExportInfo& exportInfo)
{
  static std::atomic<unsigned> counter{0};
  std::error_code ec;
  const auto tmpdir = std::filesystem::temp_directory_path(ec);
  if (ec) return false;
  const auto tmpfile =
    tmpdir / ("pythonscad-" + std::to_string(std::hash<std::string>{}(exportInfo.sourceFilePath)) + "-" +
              std::to_string(counter++) + ".step");

  bool ok = false;
  try {
    const double expected = volumeOf(shape);
    double actual = expected;
    Roundtrip result = Roundtrip::Unreadable;
    TopoDS_Shape written;
    bool split = false;
    for (int attempt = 0; attempt < 2 && result != Roundtrip::Ok; ++attempt) {
      const TopoDS_Shape candidate = attempt == 0 ? shape : ExactShapeUtils::splitClosedFaces(shape);
      if (!writeStepFile(candidate, tmpfile.string(), exportInfo)) break;
      result = checkRoundtrip(candidate, tmpfile.string(), actual);
      written = candidate;
      split = attempt > 0;
    }
    if (result == Roundtrip::Ok) {
      std::ifstream in(tmpfile, std::ios::binary);
      output << in.rdbuf();
      ok = in.good() || in.eof();
      if (ok) {
        int solids = 0;
        double volume = 0;
        ExactShapeUtils::solidInfo(written, solids, volume);
        const int faces = ExactShapeUtils::faceCount(written);
        LOG("STEP export: exact (B-Rep): %1$d solid%2$s, %3$d face%4$s (%5$s)%6$s", solids,
            solids == 1 ? "" : "s", faces, faces == 1 ? "" : "s",
            ExactShapeUtils::faceTypeSummary(written), split ? ", closed faces split" : "");
      }
    } else if (result == Roundtrip::Mismatch) {
      LOG(
        message_group::Warning,
        "STEP export: exact file failed the self check (volume %1$.6g instead of %2$.6g), exporting as "
        "mesh",
        actual, expected);
    } else {
      LOG(message_group::Warning,
          "STEP export: exact file could not be written or read back, exporting as mesh");
    }
  } catch (const Standard_Failure& e) {
    LOG(message_group::Error, "STEP export failed: %1$s",
        e.GetMessageString() ? e.GetMessageString() : "unknown error");
    ok = false;
  }
  std::filesystem::remove(tmpfile, ec);
  return ok;
}

}  // namespace

BRepGeometry::BRepGeometry(PolySet mesh, std::shared_ptr<const ExactShape> exact)
  : PolySet(std::move(mesh)), exact_(std::move(exact))
{
  fingerprint_ = meshFingerprint();
}

std::unique_ptr<Geometry> BRepGeometry::copy() const
{
  return std::make_unique<BRepGeometry>(*this);
}

size_t BRepGeometry::memsize() const
{
  return PolySet::memsize() + sizeof(*this) - sizeof(PolySet);
}

std::string BRepGeometry::dump() const
{
  std::ostringstream out;
  out << "BRepGeometry:\n exact solid: " << (exactShape() ? "yes" : "no") << "\n" << PolySet::dump();
  return out.str();
}

void BRepGeometry::transform(const Transform3d& mat)
{
  // Only follow the transform with the solid if it still describes this mesh.
  auto exact = exactShape();
  PolySet::transform(mat);
  exact_ = ExactShape::transformed(std::move(exact), mat);
  fingerprint_ = meshFingerprint();
}

std::shared_ptr<const ExactShape> BRepGeometry::exactShape() const
{
  if (!exact_ || meshFingerprint() != fingerprint_) return nullptr;
  return exact_;
}

size_t BRepGeometry::meshFingerprint() const
{
  size_t seed = vertices.size();
  for (const auto& v : vertices) {
    boost::hash_combine(seed, v[0]);
    boost::hash_combine(seed, v[1]);
    boost::hash_combine(seed, v[2]);
  }
  boost::hash_combine(seed, indices.size());
  for (const auto& face : indices) {
    for (const auto idx : face) boost::hash_combine(seed, idx);
  }
  return seed;
}

ExactPolygon2d::ExactPolygon2d(Polygon2d polygon, std::shared_ptr<const ExactShape> exact)
  : Polygon2d(std::move(polygon)), exact_(std::move(exact))
{
  fingerprint_ = outlineFingerprint();
}

std::unique_ptr<Geometry> ExactPolygon2d::copy() const
{
  return std::make_unique<ExactPolygon2d>(*this);
}

size_t ExactPolygon2d::memsize() const
{
  return Polygon2d::memsize() + sizeof(*this) - sizeof(Polygon2d);
}

std::shared_ptr<const ExactShape> ExactPolygon2d::exactShape() const
{
  if (!exact_ || outlineFingerprint() != fingerprint_) return nullptr;
  return exact_;
}

void ExactPolygon2d::setExact(std::shared_ptr<const ExactShape> exact)
{
  exact_ = std::move(exact);
  fingerprint_ = outlineFingerprint();
}

size_t ExactPolygon2d::outlineFingerprint() const
{
  size_t seed = untransformedOutlines().size();
  for (const auto& o : untransformedOutlines()) {
    boost::hash_combine(seed, o.vertices.size());
    for (const auto& v : o.vertices) {
      boost::hash_combine(seed, v[0]);
      boost::hash_combine(seed, v[1]);
    }
  }
  return seed;
}

namespace BRepUtils {

void logWarning(const std::string& msg)
{
  LOG(message_group::Warning, "%1$s", msg);
}

bool enabled()
{
  return Feature::ExperimentalOcct.is_enabled();
}

std::unique_ptr<const Geometry> attachExact(std::unique_ptr<PolySet> mesh,
                                            std::shared_ptr<const ExactShape> exact)
{
  if (!enabled() || !mesh || !exact || mesh->isEmpty()) return mesh;
  return std::make_unique<BRepGeometry>(std::move(*mesh), std::move(exact));
}

namespace {

/// Faces with more corners than this make an exact solid too slow to build (sewing);
/// such meshes stay mesh-only and are exported segmented.
constexpr size_t kMaxFacetedFaces = 20000;

bool isPlanar(const PolySet& mesh, const IndexedFace& face, double tolerance)
{
  if (face.size() <= 3) return true;
  // Newell normal: robust for concave polygons
  Vector3d normal = Vector3d::Zero();
  for (size_t i = 0; i < face.size(); ++i) {
    const Vector3d& a = mesh.vertices[face[i]];
    const Vector3d& b = mesh.vertices[face[(i + 1) % face.size()]];
    normal += Vector3d((a[1] - b[1]) * (a[2] + b[2]), (a[2] - b[2]) * (a[0] + b[0]),
                       (a[0] - b[0]) * (a[1] + b[1]));
  }
  if (normal.norm() == 0) return false;
  normal.normalize();
  const Vector3d& origin = mesh.vertices[face[0]];
  for (const int idx : face) {
    if (std::fabs(normal.dot(mesh.vertices[idx] - origin)) > tolerance) return false;
  }
  return true;
}

}  // namespace

std::unique_ptr<const Geometry> attachFacetedExact(std::unique_ptr<PolySet> mesh)
{
  if (!enabled() || !mesh || mesh->isEmpty() || mesh->indices.size() > kMaxFacetedFaces) return mesh;
  for (const auto& face : mesh->indices) {
    for (const int idx : face) {
      if (idx < 0 || idx >= static_cast<int>(mesh->vertices.size())) return mesh;
    }
  }
  double size = 1;
  for (const auto& v : mesh->vertices) size = std::max(size, v.cwiseAbs().maxCoeff());

  // Planar faces stay whole; a non-planar face (e.g. a twisted quad) has no unique
  // surface, so it is split into triangles exactly like the mesh tessellation does.
  std::vector<std::vector<int>> faces;
  faces.reserve(mesh->indices.size());
  PolySet nonPlanar(3);
  nonPlanar.vertices = mesh->vertices;
  for (const auto& face : mesh->indices) {
    if (isPlanar(*mesh, face, 1e-7 * size)) faces.emplace_back(face.begin(), face.end());
    else nonPlanar.indices.push_back(face);
  }
  if (!nonPlanar.indices.empty()) {
    const auto triangles = PolySetUtils::tessellate_faces(nonPlanar);
    // tessellate_faces may renumber vertices: map them back by position
    std::map<std::array<double, 3>, int> index;
    for (size_t i = 0; i < mesh->vertices.size(); ++i) {
      const auto& v = mesh->vertices[i];
      index.emplace(std::array<double, 3>{v[0], v[1], v[2]}, static_cast<int>(i));
    }
    for (const auto& tri : triangles->indices) {
      std::vector<int> face;
      for (const int idx : tri) {
        const auto& v = triangles->vertices[idx];
        const auto it = index.find({v[0], v[1], v[2]});
        if (it == index.end()) return mesh;  // tessellation added a vertex: give up on exact
        face.push_back(it->second);
      }
      faces.push_back(std::move(face));
    }
  }
  auto exact = ExactShape::faceted(mesh->vertices, std::move(faces));
  return attachExact(std::move(mesh), std::move(exact));
}

std::shared_ptr<const ExactShape> exactOf(const Geometry *geom)
{
  const auto *carrier = dynamic_cast<const ExactCarrier *>(geom);
  return carrier ? carrier->exactShape() : nullptr;
}

namespace {

std::shared_ptr<const Geometry> wrap(const std::shared_ptr<const Geometry>& geom,
                                     std::shared_ptr<const ExactShape> exact)
{
  if (!geom || !exact || dynamic_cast<const ExactCarrier *>(geom.get())) return geom;
#ifdef ENABLE_MANIFOLD
  if (const auto *mani = dynamic_cast<const ManifoldGeometry *>(geom.get())) {
    return std::make_shared<const BRepManifoldGeometry>(*mani, std::move(exact));
  }
#endif
  if (const auto *ps = dynamic_cast<const PolySet *>(geom.get())) {
    return std::make_shared<const BRepGeometry>(*ps, std::move(exact));
  }
  return geom;  // e.g. CGAL Nef polyhedra: no exact companion (yet)
}

}  // namespace

std::shared_ptr<const Geometry> carryExact(const Geometry& src,
                                           std::shared_ptr<const Geometry> converted)
{
  return wrap(converted, exactOf(&src));
}

std::shared_ptr<const PolySet> carryExact(const Geometry& src, std::shared_ptr<const PolySet> converted)
{
  return std::static_pointer_cast<const PolySet>(wrap(converted, exactOf(&src)));
}

std::shared_ptr<const Geometry> attachBoolean(OpenSCADOperator op, const Geometry::Geometries& children,
                                              std::shared_ptr<const Geometry> result)
{
  if (!enabled() || !result || result->isEmpty()) return result;
  if (op != OpenSCADOperator::UNION && op != OpenSCADOperator::DIFFERENCE &&
      op != OpenSCADOperator::INTERSECTION) {
    return result;
  }

  // Same child semantics as the mesh booleans: union and difference ignore empty
  // children (except an empty first child of a difference, which empties the
  // result), intersection with an empty child is empty.
  std::vector<std::shared_ptr<const ExactShape>> exactChildren;
  bool first = true;
  for (const auto& item : children) {
    const Geometry *g = item.second.get();
    const bool empty = g == nullptr || g->isEmpty();
    if (empty) {
      if (op == OpenSCADOperator::INTERSECTION) return result;
      if (op == OpenSCADOperator::DIFFERENCE && first) return result;
      first = false;
      continue;
    }
    first = false;
    auto exact = exactOf(g);
    if (!exact) return result;  // a mesh-only child: the result is mesh-only too
    exactChildren.push_back(std::move(exact));
  }
  return wrap(result, ExactShape::boolean(op, std::move(exactChildren)));
}

// --- 2D -----------------------------------------------------------------------

namespace {

bool hasPlacement(const Polygon2d& p)
{
  return !p.getTransform3d().matrix().isIdentity(0);
}

/// The profile of poly in its local frame: the exact profile if it has one, else
/// the outlines as polygons (exact for straight edges, always matching the mesh).
std::shared_ptr<const ExactShape> profileOf(const Polygon2d& poly, bool transformedOutlines)
{
  if (!transformedOutlines || !hasPlacement(poly)) {
    if (auto exact = exactOf(&poly)) return exact;
  }
  std::vector<std::vector<Vector2d>> outlines;
  const auto& source = transformedOutlines ? poly.outlines() : poly.untransformedOutlines();
  for (const auto& o : source) {
    outlines.emplace_back(o.vertices.begin(), o.vertices.end());
  }
  return ExactShape::polygons2d(std::move(outlines));
}

std::unique_ptr<Geometry> wrapMesh(std::unique_ptr<Geometry> mesh,
                                   std::shared_ptr<const ExactShape> exact)
{
  if (!mesh || !exact || mesh->isEmpty()) return mesh;
  auto *ps = dynamic_cast<PolySet *>(mesh.get());
  if (!ps || dynamic_cast<ExactCarrier *>(mesh.get())) return mesh;
  return std::make_unique<BRepGeometry>(std::move(*ps), std::move(exact));
}

}  // namespace

std::unique_ptr<const Geometry> attachExact2D(std::unique_ptr<Polygon2d> polygon,
                                              std::shared_ptr<const ExactShape> exact)
{
  if (!enabled() || !polygon || !exact || polygon->isEmpty()) return polygon;
  return std::make_unique<ExactPolygon2d>(std::move(*polygon), std::move(exact));
}

std::unique_ptr<Polygon2d> carryExact2D(const Polygon2d& src, std::unique_ptr<Polygon2d> converted)
{
  if (!converted || dynamic_cast<ExactCarrier *>(converted.get())) return converted;
  if (hasPlacement(src) != hasPlacement(*converted) ||
      !src.getTransform3d().isApprox(converted->getTransform3d())) {
    return converted;
  }
  auto exact = exactOf(&src);
  if (!exact) return converted;
  return std::make_unique<ExactPolygon2d>(std::move(*converted), std::move(exact));
}

void transform2d(Polygon2d& polygon, const Transform3d& mat)
{
  auto *carrier = dynamic_cast<ExactPolygon2d *>(&polygon);
  if (!carrier) {
    polygon.transform3d(mat);
    return;
  }
  // Polygon2d::transform3d either transforms the outlines in their plane (then the
  // profile must follow) or only records a 3D placement (then it stays as it is).
  auto exact = carrier->exactShape();
  const size_t before = carrier->outlineFingerprint();
  polygon.transform3d(mat);
  if (!exact) {
    carrier->setExact(nullptr);
  } else if (carrier->outlineFingerprint() != before) {
    carrier->setExact(ExactShape::transformed(exact, mat));
  } else {
    carrier->setExact(exact);
  }
}

std::unique_ptr<Polygon2d> attachBoolean2D(OpenSCADOperator op,
                                           const std::vector<std::shared_ptr<const Polygon2d>>& children,
                                           std::unique_ptr<Polygon2d> result)
{
  if (!enabled() || !result || result->isEmpty() || hasPlacement(*result)) return result;
  if (op != OpenSCADOperator::UNION && op != OpenSCADOperator::DIFFERENCE &&
      op != OpenSCADOperator::INTERSECTION) {
    return result;
  }
  std::vector<std::shared_ptr<const ExactShape>> profiles;
  bool first = true;
  bool anyExact = false;
  for (const auto& child : children) {
    const bool empty = !child || child->isEmpty();
    if (empty) {
      if (op == OpenSCADOperator::INTERSECTION) return result;
      if (op == OpenSCADOperator::DIFFERENCE && first) return result;
      first = false;
      continue;
    }
    first = false;
    // Clipper combined the placed outlines; only combine exact profiles in the plain frame.
    if (hasPlacement(*child)) return result;
    anyExact |= exactOf(child.get()) != nullptr;
    profiles.push_back(profileOf(*child, false));
  }
  // Without any curved exact child the result outlines are as exact as it gets.
  if (!anyExact) return result;
  return std::make_unique<ExactPolygon2d>(std::move(*result),
                                          ExactShape::boolean(op, std::move(profiles)));
}

// --- extrusions -------------------------------------------------------------------

std::unique_ptr<Geometry> linearExtrude(const LinearExtrudeNode& node, const Polygon2d& poly,
                                        std::unique_ptr<Geometry> mesh)
{
  if (!enabled() || !mesh || mesh->isEmpty()) return mesh;
#ifdef ENABLE_PYTHON
  if (node.profile_func != nullptr || node.twist_func != nullptr) return mesh;
#endif
  if (node.twist != 0 || node.scale_x != node.scale_y || node.scale_x < 0) return mesh;
  if (std::fabs(node.height[2]) < 1e-6) return mesh;

  // Same placement and direction as extrudePolygon()
  const Transform3d& placement = poly.getTransform3d();
  Vector3d height;
  if (node.has_heightvector) height = node.height;
  else
    height = Vector3d(placement(0, 2), placement(1, 2), placement(2, 2)).normalized() * node.height[2];
  const Vector3d base = node.center ? Vector3d(-height / 2.0) : Vector3d::Zero();

  return wrapMesh(std::move(mesh),
                  ExactShape::prism(profileOf(poly, false), placement, base, height, node.scale_x));
}

std::unique_ptr<Geometry> rotateExtrude(const RotateExtrudeNode& node, const Polygon2d& poly,
                                        std::unique_ptr<Geometry> mesh)
{
  if (!enabled() || !mesh || mesh->isEmpty()) return mesh;
#ifdef ENABLE_PYTHON
  if (node.profile_func != nullptr || node.twist_func != nullptr) return mesh;
#endif
  if (node.twist != 0 || node.v.norm() != 0 || node.offset_x != 0 || node.offset_y != 0 ||
      node.origin_x != 0 || node.origin_y != 0) {
    return mesh;
  }
  // rotatePolygon() works on the placed outlines, so does the exact profile
  return wrapMesh(std::move(mesh), ExactShape::revolve(profileOf(poly, true), node.start, node.angle));
}

std::unique_ptr<Geometry> importStep(const std::string& filename, const CurveDiscretizer& discretizer,
                                     const Location& loc)
{
  if (!enabled()) return nullptr;  // silently use the built-in importer
  TopoDS_Shape shape;
  std::string error;
  if (!ExactShapeUtils::readStep(filename, shape, error)) {
    LOG(message_group::Warning, loc, "",
        "OpenCASCADE could not import STEP file '%1$s' (%2$s), trying the built-in importer", filename,
        error);
    return nullptr;
  }

  // Mesh as fine as OpenSCAD would make a circle of the model's size: the angle
  // between segments (curvature) and the chord error that goes with it.
  const double diag = ExactShapeUtils::boundingDiagonal(shape);
  const double r = std::max(diag / 2, 1e-6);
  const int segments = std::max(3, discretizer.getCircularSegmentCount(r).value_or(30));
  const double angular = 2 * M_PI / segments;
  const double linear = std::max(r * (1 - std::cos(M_PI / segments)), 1e-4 * r);

  ExactShapeUtils::Triangulation tri;
  if (!ExactShapeUtils::triangulate(shape, linear, angular, tri)) {
    LOG(message_group::Warning, loc, "",
        "OpenCASCADE could not triangulate STEP file '%1$s', trying the built-in importer", filename);
    return nullptr;
  }

  // Faces are meshed separately; weld the vertices they share along their edges.
  const double grid = 1e-9 * std::max(1.0, diag);
  std::map<std::array<long long, 3>, int> welded;
  std::vector<int> remap(tri.vertices.size());
  std::vector<Vector3d> vertices;
  for (size_t i = 0; i < tri.vertices.size(); ++i) {
    const auto& v = tri.vertices[i];
    const std::array<long long, 3> key{std::llround(v[0] / grid), std::llround(v[1] / grid),
                                       std::llround(v[2] / grid)};
    auto [it, inserted] = welded.emplace(key, static_cast<int>(vertices.size()));
    if (inserted) vertices.push_back(v);
    remap[i] = it->second;
  }
  PolySetBuilder builder(static_cast<int>(vertices.size()), static_cast<int>(tri.triangles.size()));
  for (const auto& t : tri.triangles) {
    const int a = remap[t[0]], b = remap[t[1]], c = remap[t[2]];
    if (a == b || b == c || a == c) continue;  // degenerate after welding
    builder.appendPolygon(std::vector<Vector3d>{vertices[a], vertices[b], vertices[c]});
  }
  std::unique_ptr<PolySet> mesh = builder.build();
  mesh->setTriangular(true);

  int solids = 0;
  double volume = 0;
  ExactShapeUtils::solidInfo(shape, solids, volume);
  if (solids == 0 || volume <= 0) {
    LOG(message_group::Warning, loc, "",
        "STEP file '%1$s' contains no solids, imported as surface mesh without exact geometry",
        filename);
    return mesh;
  }
  return std::make_unique<BRepGeometry>(std::move(*mesh), ExactShape::fromShape(shape));
}

bool exportStepExact(const std::shared_ptr<const Geometry>& geom, std::ostream& output,
                     const ExportInfo& exportInfo)
{
  if (!enabled()) return false;
  std::vector<const TopoDS_Shape *> shapes;
  bool anyExact = false;
  if (!collectShapes(geom, shapes, anyExact) || shapes.empty()) {
    if (anyExact) {
      LOG(message_group::Warning,
          "STEP export: model is not completely exact (mesh-only parts or failed exact computation), "
          "exporting everything as mesh");
    }
    return false;
  }

  if (shapes.size() == 1) return writeStepToStream(*shapes.front(), output, exportInfo);

  TopoDS_Compound compound;
  BRep_Builder builder;
  builder.MakeCompound(compound);
  for (const auto *s : shapes) builder.Add(compound, *s);
  return writeStepToStream(compound, output, exportInfo);
}

}  // namespace BRepUtils

#endif  // ENABLE_OCCT
