// roof_vd.cc needs CGAL and is only built with experimental features.
#if defined(ENABLE_EXPERIMENTAL) && defined(ENABLE_CGAL)

#include "geometry/roof_vd.h"

#include <catch2/catch_all.hpp>
#include <cstddef>
#include <map>
#include <memory>
#include <utility>
#include <vector>

#include "core/CurveDiscretizer.h"
#include "geometry/ClipperUtils.h"
#include "geometry/PolySet.h"
#include "geometry/Polygon2d.h"
#include "geometry/linalg.h"

namespace {

using Vertices = std::vector<Vector2d>;

Polygon2d makePolygon(const std::vector<Vertices>& outlines)
{
  Polygon2d polygon;
  for (const auto& vertices : outlines) {
    Outline2d outline;
    outline.vertices = vertices;
    polygon.addOutline(outline);
  }
  return polygon;
}

// Volume of the roof. Also checks that the mesh is closed: every edge has its opposite.
double roofVolume(const Polygon2d& polygon)
{
  const auto roof = roof_vd::voronoi_diagram_roof(polygon, CurveDiscretizer(30.0));
  std::map<std::pair<int, int>, int> edges;
  double volume = 0;
  for (const auto& face : roof->indices) {
    for (std::size_t i = 0; i < face.size(); i++) {
      const int from = face[i], to = face[(i + 1) % face.size()];
      edges[{from, to}]++;
      edges[{to, from}]--;
    }
    for (std::size_t i = 2; i < face.size(); i++) {
      const Vector3d& a = roof->vertices[face[0]];
      const Vector3d& b = roof->vertices[face[i - 1]];
      const Vector3d& c = roof->vertices[face[i]];
      volume += a.dot(b.cross(c)) / 6;
    }
  }
  for (const auto& [edge, balance] : edges) {
    CHECK(balance == 0);
  }
  return volume;
}

double roofVolume(const std::vector<Vertices>& outlines)
{
  return roofVolume(makePolygon(outlines));
}

}  // namespace

// The roof has to be almost the same as with a tiny gap instead of the contact.
TEST_CASE("Voronoi roof of outlines which touch", "[roof]")
{
  const double gap = 1e-4;
  const Vertices square = {{0, 0}, {10, 0}, {10, 10}, {0, 10}};

  SECTION("Corner of a hole on an edge")  // issue #5207
  {
    const double touching = roofVolume({square, {{0, 3}, {3, 6}, {6, 3}, {3, 0}}});
    const double apart = roofVolume({square, {{gap, 3}, {3, 6}, {6, 3}, {3, gap}}});
    CHECK(touching == Catch::Approx(apart).epsilon(1e-3));
  }

  SECTION("Corner of a hole on a slanted edge")
  {
    // contacts which are not on the integer grid used by the roof
    const Vertices triangle = {{0, 0}, {10, 0}, {0, 7}};
    for (int i = 1; i <= 10; i++) {
      const Vector2d corner(10 - 10 * i / 11.0, 7 * i / 11.0);
      CAPTURE(i);
      const double touching = roofVolume({triangle, {{1, 1}, corner, {2, 1}}});
      const double apart = roofVolume({triangle, {{1, 1}, corner - Vector2d(gap, gap), {2, 1}}});
      CHECK(touching == Catch::Approx(apart).epsilon(1e-3));
    }
  }

  SECTION("Corner on the edge of another outline")
  {
    const double alone = roofVolume({square});
    const double touching = roofVolume({square, {{10, 4}, {15, 1}, {15, 7}}});
    const double apart = roofVolume({square, {{10 + gap, 4}, {15 + gap, 1}, {15 + gap, 7}}});
    CHECK(touching > alone);
    CHECK(touching == Catch::Approx(apart).epsilon(1e-3));
  }

  SECTION("Part of a slanted edge is shared")
  {
    // The rounded edges can run side by side within about one grid unit. The roof has to be as big as
    // when the shape is not turned.
    const Vertices neighbor = {{10, 5}, {20, 5}, {20, 15}, {10, 15}};
    auto unionVolume = [&](const Vector2d& axis) {
      std::vector<std::shared_ptr<const Polygon2d>> parts;
      for (auto vertices : {square, neighbor}) {
        for (auto& v : vertices)
          v = {axis.x() * v.x() - axis.y() * v.y(), axis.y() * v.x() + axis.x() * v.y()};
        parts.push_back(std::make_shared<Polygon2d>(makePolygon({vertices})));
      }
      return roofVolume(*ClipperUtils::apply(parts, Clipper2Lib::ClipType::Union));
    };
    const double straight = unionVolume({1, 0});
    for (int x = -20; x <= 20; x++) {
      for (int y = -20; y <= 20; y += 5) {
        if (x == 0 && y == 0) continue;
        CAPTURE(x, y);
        CHECK(unionVolume(Vector2d(x, y).normalized()) == Catch::Approx(straight).epsilon(1e-3));
      }
    }
  }

  SECTION("Corner on corner")
  {
    const double alone = roofVolume({square});
    const double touching = roofVolume({square, {{10, 10}, {20, 10}, {20, 20}, {10, 20}}});
    CHECK(touching == Catch::Approx(2 * alone));
  }
}

#endif  // ENABLE_EXPERIMENTAL && ENABLE_CGAL
