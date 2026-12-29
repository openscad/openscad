#include <algorithm>
#include <catch2/catch_all.hpp>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

#include "core/CurveDiscretizer.h"
#include "geometry/Polygon2d.h"
#include "io/DxfData.h"

namespace fs = std::filesystem;

namespace {

fs::path get_dxf_file_path(const std::string& name)
{
  return fs::path(OPENSCAD_TEST_DATA_DIR) / "dxf" / name;
}

double outline_area(const Outline2d& outline)
{
  double area = 0.0;
  const auto& v = outline.vertices;
  for (std::size_t i = 0; i < v.size(); ++i) {
    const auto& next = v[(i + 1) % v.size()];
    area += (v[i].x() * next.y() - next.x() * v[i].y()) / 2;
  }
  return std::fabs(area);
}

}  // namespace

TEST_CASE("DXF import ignores lines with non-finite coordinates", "[io][DXF-Import]")
{
  const DxfData dd(CurveDiscretizer(0.0), get_dxf_file_path("non-finite.dxf").string());
  for (const auto& p : dd.points) {
    CHECK(std::isfinite(p.x()));
    CHECK(std::isfinite(p.y()));
  }

  // Only the triangle is left.
  const auto poly = dd.toPolygon2d();
  REQUIRE(poly);
  REQUIRE(poly->outlines().size() == 1);
  CHECK(poly->outlines()[0].vertices.size() == 3);
}

TEST_CASE("DXF import supports arc segments of polylines", "[io][DXF-Import]")
{
  // A plate of 40 x 20 with four rounded corners of radius 5, a slot of 10 x 4 with half circles
  // at its ends, drawn clockwise, and a hole of radius 3 made of two half circles.
  const auto filename = GENERATE("polyline-arcs-lwpolyline.dxf", "polyline-arcs-polyline.dxf");
  CAPTURE(filename);
  const CurveDiscretizer discretizer(360.0);
  const double scale = GENERATE(1.0, 0.5);
  CAPTURE(scale);
  const DxfData dd(discretizer, get_dxf_file_path(filename).string(), "", 1.0, 2.0, scale);
  const auto poly = dd.toPolygon2d();
  REQUIRE(poly);
  REQUIRE(poly->outlines().size() == 3);

  std::vector<double> areas;
  for (const auto& outline : poly->outlines()) areas.push_back(outline_area(outline) / (scale * scale));
  std::sort(areas.begin(), areas.end());
  CHECK(areas[0] == Catch::Approx(9 * M_PI).epsilon(1e-3));
  CHECK(areas[1] == Catch::Approx(10 * 4 + 4 * M_PI).epsilon(1e-3));
  CHECK(areas[2] == Catch::Approx(40 * 20 - (4 - M_PI) * 25).epsilon(1e-3));

  const auto bbox = poly->getBoundingBox();
  CHECK(bbox.min().x() == Catch::Approx(-1.0 * scale));
  CHECK(bbox.min().y() == Catch::Approx(-2.0 * scale));
  CHECK(bbox.max().x() == Catch::Approx(39.0 * scale));
  CHECK(bbox.max().y() == Catch::Approx(18.0 * scale));

  // Only the slot is on this layer
  const DxfData slot(discretizer, get_dxf_file_path(filename).string(), "slot");
  REQUIRE(slot.paths.size() == 1);
  CHECK(slot.paths[0].is_closed);

  // A quarter circle has a quarter of the segments of a circle
  const DxfData coarse(CurveDiscretizer(8.0), get_dxf_file_path(filename).string());
  REQUIRE(coarse.paths.size() == 3);
  CHECK(coarse.toPolygon2d()->outlines()[0].vertices.size() == 12);
}

TEST_CASE("DXF import applies origin and scale to an ELLIPSE without deforming it", "[io][DXF-Import]")
{
  // A fixed number of segments, so that the points can be compared one by one.
  const CurveDiscretizer discretizer(36.0);
  const auto filename = get_dxf_file_path("ellipse-rot.dxf").string();
  const DxfData reference(discretizer, filename);
  REQUIRE_FALSE(reference.points.empty());

  const auto [xorigin, yorigin, scale] =
    GENERATE(table<double, double, double>({{0.0, 0.0, 2.0}, {5.0, -3.0, 1.0}, {5.0, -3.0, 0.5}}));
  CAPTURE(xorigin, yorigin, scale);

  const DxfData dd(discretizer, filename, "", xorigin, yorigin, scale);
  REQUIRE(dd.points.size() == reference.points.size());

  double max_error = 0.0;
  for (std::size_t i = 0; i < dd.points.size(); ++i) {
    const auto& p = reference.points[i];
    max_error = std::max(max_error, std::hypot(dd.points[i].x() - (p.x() - xorigin) * scale,
                                               dd.points[i].y() - (p.y() - yorigin) * scale));
  }
  CHECK(max_error < 0.01);
}
