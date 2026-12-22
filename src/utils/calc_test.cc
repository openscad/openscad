#include "utils/calc.h"

#include <catch2/catch_all.hpp>
#include <cmath>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr double kMargin = 1e-12;

}  // namespace

TEST_CASE("Calc::lerp interpolates and extrapolates linearly", "[Calc][lerp]")
{
  struct Case {
    std::string name;
    double a, b, t, expected;
  };
  const std::vector<Case> cases = {
    {"start", 0.0, 10.0, 0.0, 0.0},
    {"end", 0.0, 10.0, 1.0, 10.0},
    {"midpoint", 0.0, 10.0, 0.5, 5.0},
    {"quarter", 2.0, 6.0, 0.25, 3.0},
    {"negative range", -10.0, -20.0, 0.5, -15.0},
    {"range crossing zero", -5.0, 5.0, 0.5, 0.0},
    {"descending", 10.0, 0.0, 0.25, 7.5},
    {"identical endpoints", 3.0, 3.0, 0.3, 3.0},
    {"before the start", 0.0, 10.0, -0.5, -5.0},
    {"past the end", 0.0, 10.0, 2.0, 20.0},
  };

  for (const auto& test : cases) {
    SECTION(test.name)
    {
      CHECK(Calc::lerp(test.a, test.b, test.t) == Catch::Approx(test.expected).margin(kMargin));
    }
  }
}

TEST_CASE("Calc::lerp is exact at its endpoints", "[Calc][lerp]")
{
  // The (1 - t) * a + t * b form returns a at t = 0 and b at t = 1 exactly, whatever the magnitudes.
  // The cheaper a + t * (b - a) form does not: with a = 1e16 and b = 1, b - a rounds, so it yields 0 at
  // t = 1.
  const std::vector<std::pair<double, double>> endpoints = {
    {1e16, 1.0},
    {1.0, 1e16},
    {-1e300, 1e300},
    {0.1, 0.7},
  };

  for (const auto& [a, b] : endpoints) {
    INFO("a = " << a << ", b = " << b);
    CHECK(Calc::lerp(a, b, 0.0) == a);
    CHECK(Calc::lerp(a, b, 1.0) == b);
  }
}

TEST_CASE("Calc::lerp propagates NaN", "[Calc][lerp]")
{
  const double quietNaN = std::numeric_limits<double>::quiet_NaN();
  CHECK(std::isnan(Calc::lerp(quietNaN, 1.0, 0.5)));
  CHECK(std::isnan(Calc::lerp(0.0, quietNaN, 0.5)));
  CHECK(std::isnan(Calc::lerp(0.0, 1.0, quietNaN)));
}
