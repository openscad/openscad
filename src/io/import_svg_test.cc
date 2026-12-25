#include "io/import.h"

#include <boost/none.hpp>
#include <catch2/catch_all.hpp>
#include <string>

#include "core/AST.h"
#include "core/CurveDiscretizer.h"
#include "geometry/Polygon2d.h"

namespace {

std::string get_svg_file_path(const std::string& name)
{
  return std::string(OPENSCAD_TEST_DATA_DIR) + "/svg/" + name;
}

const Location test_location{0, 0, 0, 0, nullptr};

}  // namespace

// viewbox-offset.svg: viewBox="100 50 30 20" on a 60mm x 40mm page, so one
// user unit is 2mm. The path is an L shape whose bounding box is 10 x 5 at
// (110, 55), i.e. 20mm x 10mm.

TEST_CASE("SVG import with center = true centers the shape when the viewBox origin is not 0,0",
          "[io][SVG-Import]")
{
  const auto poly = import_svg(CurveDiscretizer(0.0), get_svg_file_path("viewbox-offset.svg"),
                               boost::none, boost::none, 72.0, true, test_location);
  REQUIRE(poly);
  REQUIRE_FALSE(poly->isEmpty());

  using Catch::Matchers::WithinAbs;
  const auto bbox = poly->getBoundingBox();
  CHECK_THAT(bbox.min().x(), WithinAbs(-10.0, 1e-6));
  CHECK_THAT(bbox.max().x(), WithinAbs(10.0, 1e-6));
  CHECK_THAT(bbox.min().y(), WithinAbs(-5.0, 1e-6));
  CHECK_THAT(bbox.max().y(), WithinAbs(5.0, 1e-6));
}

namespace {

double imported_area(const std::string& filename, const std::string& id)
{
  const auto poly = import_svg(CurveDiscretizer(0.0), get_svg_file_path(filename), id, boost::none, 72.0,
                               false, test_location);
  REQUIRE(poly);
  return poly->area();
}

}  // namespace

TEST_CASE("SVG import applies the fill-rule property", "[io][SVG-Import]")
{
  using Catch::Matchers::WithinAbs;

  // Both paths of fill-rule.svg have the same outlines: a 120x60 rectangle with two stacks of
  // 40x40, 30x30 and 20x20 squares. One stack runs against the rectangle, the other with it.
  SECTION("evenodd")
  {
    CHECK_THAT(imported_area("fill-rule.svg", "path1"), WithinAbs(7200 - 2 * (1600 - 900 + 400), 1e-3));
  }
  SECTION("nonzero")
  {
    CHECK_THAT(imported_area("fill-rule.svg", "path2"), WithinAbs(7200 - (1600 - 900), 1e-3));
  }
}

TEST_CASE("SVG import resolves the fill-rule of a shape", "[io][SVG-Import]")
{
  const double nonzero = 100;
  const double evenodd = 100 - 36;

  const auto [id, area] = GENERATE_COPY(table<std::string, double>({
    {"unset", evenodd},
    {"attribute", nonzero},
    {"style-over-attribute", nonzero},
    {"inherited", nonzero},
    {"inherit-keyword", nonzero},
    {"unknown-value", nonzero},
    {"overridden", evenodd},
    {"inherited-style", nonzero},
    {"use", nonzero},
    {"mirrored", nonzero},
  }));
  CAPTURE(id);
  CHECK_THAT(imported_area("fill-rule-inheritance.svg", id), Catch::Matchers::WithinAbs(area, 1e-3));
}

TEST_CASE("SVG import inherits the fill-rule of the root element", "[io][SVG-Import]")
{
  CHECK_THAT(imported_area("fill-rule-root.svg", "path"), Catch::Matchers::WithinAbs(100, 1e-3));
}
