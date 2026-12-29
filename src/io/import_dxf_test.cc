#include <algorithm>
#include <catch2/catch_all.hpp>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <string>

#include "core/CurveDiscretizer.h"
#include "geometry/Polygon2d.h"
#include "io/DxfData.h"

namespace fs = std::filesystem;

namespace {

fs::path get_dxf_file_path(const std::string& name)
{
  return fs::path(OPENSCAD_TEST_DATA_DIR) / "dxf" / name;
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
