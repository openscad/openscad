#include "geometry/Polygon2d.h"

#include <catch2/catch_all.hpp>
#include <limits>

#include "geometry/PolySet.h"
#ifdef ENABLE_CGAL
#include "geometry/cgal/cgalutils.h"

namespace {

Polygon2d makePolygon(const VectorOfVector2d& vertices)
{
  Polygon2d poly;
  Outline2d outline;
  outline.vertices = vertices;
  poly.addOutline(outline);
  return poly;
}

void requireValidIndices(const PolySet& ps)
{
  for (const auto& face : ps.indices) {
    for (const int i : face) {
      REQUIRE(i >= 0);
      REQUIRE(static_cast<size_t>(i) < ps.vertices.size());
    }
  }
}

}  // namespace

TEST_CASE("CGAL triangulation of a self-intersecting outline has valid indices")
{
  // Unsanitized bow tie: the two diagonals cross, so the triangulator creates an extra vertex.
  const auto poly = makePolygon({{0, 0}, {10, 10}, {10, 0}, {0, 10}});
  const auto ps = CGALUtils::createTriangulatedPolySetFromPolygon2d(poly);
  REQUIRE(ps != nullptr);
  INFO("vertices " << ps->vertices.size() << " triangles " << ps->indices.size());
  requireValidIndices(*ps);
}

TEST_CASE("CGAL triangulation of an outline with a non-finite vertex does not throw")
{
  const double inf = std::numeric_limits<double>::infinity();
  const auto poly = makePolygon({{0, 0}, {10, 0}, {inf, 10}});
  const auto ps = CGALUtils::createTriangulatedPolySetFromPolygon2d(poly);
  REQUIRE(ps != nullptr);
  requireValidIndices(*ps);
}

#endif  // ENABLE_CGAL
