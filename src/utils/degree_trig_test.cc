#include "utils/degree_trig.h"

#include <catch2/catch_all.hpp>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include "geometry/linalg.h"

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();
// Absolute margin for scalars. Eigen's isApprox() takes it relative to the matrices' norms instead.
constexpr double kTolerance = 1e-12;

struct UnaryCase {
  std::string name;
  double input;
  double expected;
};

// The functions under test promise *exact* results for "nice" angles, so this compares with == and not
// Approx, which would hide exactly the regressions we care about. NaN never equals itself, so it is
// checked separately.
void runExactCases(const std::vector<UnaryCase>& cases, double (*fn)(double))
{
  for (const auto& test : cases) {
    SECTION(test.name)
    {
      const double actual = fn(test.input);
      if (std::isnan(test.expected)) {
        CHECK(std::isnan(actual));
      } else {
        CHECK(actual == test.expected);
      }
    }
  }
}

}  // namespace

TEST_CASE("sin_degrees is exact for well-known angles and wraps around", "[degree_trig][sin_degrees]")
{
  runExactCases(
    {
      {"0", 0.0, 0.0},
      {"30", 30.0, 0.5},
      {"45", 45.0, M_SQRT1_2},
      {"60", 60.0, M_SQRT3_4},
      {"90", 90.0, 1.0},
      {"120 mirrors 60", 120.0, M_SQRT3_4},
      {"180", 180.0, 0.0},
      {"210", 210.0, -0.5},
      {"270", 270.0, -1.0},
      {"330", 330.0, -0.5},
      {"360", 360.0, 0.0},
      {"390 == 30", 390.0, 0.5},
      {"-30 == 330", -30.0, -0.5},
      {"-270 == 90", -270.0, 1.0},
      {"30 plus 1000 turns", 30.0 + 360.0 * 1000, 0.5},
    },
    sin_degrees);
}

TEST_CASE("cos_degrees is exact for well-known angles and wraps around", "[degree_trig][cos_degrees]")
{
  runExactCases(
    {
      {"0", 0.0, 1.0},
      {"30", 30.0, M_SQRT3_4},
      {"45", 45.0, M_SQRT1_2},
      {"60", 60.0, 0.5},
      {"90", 90.0, 0.0},
      {"120 mirrors 60", 120.0, -0.5},
      {"135 mirrors 45", 135.0, -M_SQRT1_2},
      {"180", 180.0, -1.0},
      {"270", 270.0, 0.0},
      {"300", 300.0, 0.5},
      {"360", 360.0, 1.0},
      {"-60 == 300", -60.0, 0.5},
      {"60 plus 1000 turns", 60.0 + 360.0 * 1000, 0.5},
    },
    cos_degrees);
}

TEST_CASE("tan_degrees is exact for well-known angles and wraps with a period of 180",
          "[degree_trig][tan_degrees]")
{
  runExactCases(
    {
      {"0", 0.0, 0.0},
      {"30", 30.0, M_SQRT1_3},
      {"45", 45.0, 1.0},
      {"60", 60.0, M_SQRT3},
      {"90", 90.0, kInf},
      {"120 mirrors 60", 120.0, -M_SQRT3},
      {"135 mirrors 45", 135.0, -1.0},
      {"270", 270.0, -kInf},
      {"360", 360.0, 0.0},
      {"405 == 45", 405.0, 1.0},
      {"-45", -45.0, -1.0},
      {"-90", -90.0, -kInf},
    },
    tan_degrees);
}

TEST_CASE("tan_degrees keeps the sign of zero", "[degree_trig][tan_degrees]")
{
  // Odd multiples of 180 approach zero from below (tan is -0.0 there), even ones from above.
  CHECK_FALSE(std::signbit(tan_degrees(0.0)));
  CHECK_FALSE(std::signbit(tan_degrees(360.0)));
  CHECK(std::signbit(tan_degrees(180.0)));
  CHECK(std::signbit(tan_degrees(-180.0)));
}

TEST_CASE("sin, cos and tan agree with the standard library for other angles", "[degree_trig]")
{
  // The step is not a divisor of 90 and the offset is fractional, so no sample hits a special-cased
  // angle.
  for (int i = 0; i < 100; ++i) {
    const double degrees = -700.3 + 13.7 * i;
    const double radians = degrees * M_DEG2RAD;
    INFO("degrees = " << degrees);
    CHECK(sin_degrees(degrees) == Catch::Approx(std::sin(radians)).margin(kTolerance));
    CHECK(cos_degrees(degrees) == Catch::Approx(std::cos(radians)).margin(kTolerance));
    CHECK(tan_degrees(degrees) == Catch::Approx(std::tan(radians)).margin(kTolerance));
  }
}

TEST_CASE("sin, cos and tan give NaN when the angle is too large to keep any accuracy", "[degree_trig]")
{
  // The limit is 2^26 * 360 * 2^26, about 1.6e18 degrees.
  const std::vector<UnaryCase> cases = {
    {"NaN", kNaN, kNaN},           {"+Inf", kInf, kNaN},           {"-Inf", -kInf, kNaN},
    {"huge positive", 1e19, kNaN}, {"huge negative", -1e19, kNaN},
  };

  SECTION("sin_degrees")
  {
    runExactCases(cases, sin_degrees);
  }
  SECTION("cos_degrees")
  {
    runExactCases(cases, cos_degrees);
  }
  SECTION("tan_degrees")
  {
    runExactCases(cases, tan_degrees);
  }
}

TEST_CASE("inverse trig functions return exact whole degrees", "[degree_trig][inverse]")
{
  SECTION("asin_degrees")
  {
    runExactCases(
      {
        {"-1", -1.0, -90.0},
        {"0", 0.0, 0.0},
        {"0.5", 0.5, 30.0},
        {"sqrt(2)/2", M_SQRT1_2, 45.0},
        {"sqrt(3)/2", M_SQRT3_4, 60.0},
        {"1", 1.0, 90.0},
      },
      asin_degrees);
  }
  SECTION("acos_degrees")
  {
    runExactCases(
      {
        {"-1", -1.0, 180.0},
        {"0", 0.0, 90.0},
        {"0.5", 0.5, 60.0},
        {"sqrt(2)/2", M_SQRT1_2, 45.0},
        {"sqrt(3)/2", M_SQRT3_4, 30.0},
        {"1", 1.0, 0.0},
      },
      acos_degrees);
  }
  SECTION("atan_degrees")
  {
    runExactCases(
      {
        {"-Inf", -kInf, -90.0},
        {"-1", -1.0, -45.0},
        {"0", 0.0, 0.0},
        {"1/sqrt(3)", M_SQRT1_3, 30.0},
        {"1", 1.0, 45.0},
        {"sqrt(3)", M_SQRT3, 60.0},
        {"+Inf", kInf, 90.0},
      },
      atan_degrees);
  }
}

TEST_CASE("inverse trig functions fall back to the plain result for other values",
          "[degree_trig][inverse]")
{
  CHECK(asin_degrees(0.3) == Catch::Approx(std::asin(0.3) * M_RAD2DEG).margin(kTolerance));
  CHECK(acos_degrees(0.3) == Catch::Approx(std::acos(0.3) * M_RAD2DEG).margin(kTolerance));
  CHECK(atan_degrees(0.5) == Catch::Approx(std::atan(0.5) * M_RAD2DEG).margin(kTolerance));
  CHECK(atan2_degrees(0.5, 1.0) == Catch::Approx(std::atan2(0.5, 1.0) * M_RAD2DEG).margin(kTolerance));
}

TEST_CASE("asin_degrees and acos_degrees give NaN outside [-1, 1]", "[degree_trig][inverse]")
{
  const std::vector<UnaryCase> cases = {
    {"just above 1", 1.0 + 1e-9, kNaN},
    {"-2", -2.0, kNaN},
    {"NaN", kNaN, kNaN},
  };

  SECTION("asin_degrees")
  {
    runExactCases(cases, asin_degrees);
  }
  SECTION("acos_degrees")
  {
    runExactCases(cases, acos_degrees);
  }
}

TEST_CASE("atan2_degrees picks the right quadrant", "[degree_trig][atan2_degrees]")
{
  struct Atan2Case {
    std::string name;
    double y;
    double x;
    double expected;
  };
  const std::vector<Atan2Case> cases = {
    {"+x axis", 0.0, 1.0, 0.0},    {"quadrant I diagonal", 1.0, 1.0, 45.0},
    {"+y axis", 1.0, 0.0, 90.0},   {"quadrant II diagonal", 1.0, -1.0, 135.0},
    {"-x axis", 0.0, -1.0, 180.0}, {"quadrant III diagonal", -1.0, -1.0, -135.0},
    {"-y axis", -1.0, 0.0, -90.0}, {"quadrant IV diagonal", -1.0, 1.0, -45.0},
  };

  for (const auto& test : cases) {
    SECTION(test.name)
    {
      CHECK(atan2_degrees(test.y, test.x) == test.expected);
    }
  }
}

TEST_CASE("inverse trig functions undo their forward counterparts for whole degrees",
          "[degree_trig][inverse][roundtrip]")
{
  SECTION("asin_degrees(sin_degrees(d)) for d in [-90, 90]")
  {
    for (int degrees = -90; degrees <= 90; ++degrees) {
      INFO("degrees = " << degrees);
      CHECK(asin_degrees(sin_degrees(degrees)) == degrees);
    }
  }
  SECTION("acos_degrees(cos_degrees(d)) for d in [0, 180]")
  {
    for (int degrees = 0; degrees <= 180; ++degrees) {
      INFO("degrees = " << degrees);
      CHECK(acos_degrees(cos_degrees(degrees)) == degrees);
    }
  }
  SECTION("atan_degrees(tan_degrees(d)) for d in [-89, 89]")
  {
    for (int degrees = -89; degrees <= 89; ++degrees) {
      INFO("degrees = " << degrees);
      CHECK(atan_degrees(tan_degrees(degrees)) == degrees);
    }
  }
  // 180 is excluded on purpose: sin_degrees(180) is -0.0, and atan2(-0.0, -1) is -180 (the branch cut).
  SECTION("atan2_degrees(sin_degrees(d), cos_degrees(d)) for d in [-179, 179]")
  {
    for (int degrees = -179; degrees <= 179; ++degrees) {
      INFO("degrees = " << degrees);
      CHECK(atan2_degrees(sin_degrees(degrees), cos_degrees(degrees)) == degrees);
    }
  }
}

TEST_CASE("rotate_degrees builds a 2D rotation in homogeneous coordinates",
          "[degree_trig][rotate_degrees]")
{
  SECTION("multiples of 90 degrees have exact entries")
  {
    Matrix3d quarterTurn;
    Matrix3d halfTurn;
    // clang-format off
    quarterTurn << 0, -1, 0,
                   1,  0, 0,
                   0,  0, 1;
    halfTurn << -1,  0, 0,
                 0, -1, 0,
                 0,  0, 1;
    // clang-format on
    CHECK(rotate_degrees(0.0) == Matrix3d::Identity());
    CHECK(rotate_degrees(90.0) == quarterTurn);
    CHECK(rotate_degrees(180.0) == halfTurn);
  }

  SECTION("rotating by an angle and then by its negative is a no-op")
  {
    const Matrix3d product = rotate_degrees(37.0) * rotate_degrees(-37.0);
    CHECK(product.isApprox(Matrix3d::Identity(), kTolerance));
  }
}

TEST_CASE("angle_axis_degrees builds a rotation about an arbitrary axis",
          "[degree_trig][angle_axis_degrees]")
{
  SECTION("a zero-length axis yields the identity, whatever the angle")
  {
    CHECK(angle_axis_degrees(45.0, Vector3d(0, 0, 0)) == Matrix3d::Identity());
  }

  SECTION("about +z it matches rotate_degrees")
  {
    for (const double angle : {0.0, 45.0, 90.0, 180.0, -60.0}) {
      INFO("angle = " << angle);
      CHECK(angle_axis_degrees(angle, Vector3d(0, 0, 1)).isApprox(rotate_degrees(angle), kTolerance));
    }
  }

  SECTION("it follows the right-hand rule")
  {
    CHECK((angle_axis_degrees(90.0, Vector3d(1, 0, 0)) * Vector3d(0, 1, 0))
            .isApprox(Vector3d(0, 0, 1), kTolerance));
    CHECK((angle_axis_degrees(90.0, Vector3d(0, 1, 0)) * Vector3d(0, 0, 1))
            .isApprox(Vector3d(1, 0, 0), kTolerance));
    CHECK((angle_axis_degrees(90.0, Vector3d(0, 0, 1)) * Vector3d(1, 0, 0))
            .isApprox(Vector3d(0, 1, 0), kTolerance));
  }

  SECTION("the axis does not need to be normalized")
  {
    CHECK(angle_axis_degrees(33.0, Vector3d(2, -4, 6))
            .isApprox(angle_axis_degrees(33.0, Vector3d(1, -2, 3)), kTolerance));
  }

  SECTION("the axis itself is left unchanged")
  {
    const Vector3d axis(1, 2, 3);
    CHECK((angle_axis_degrees(123.0, axis) * axis).isApprox(axis, kTolerance));
  }

  SECTION("the result is a proper rotation (orthonormal, determinant 1)")
  {
    for (const double angle : {15.0, 90.0, 123.0, -200.0}) {
      const Matrix3d m = angle_axis_degrees(angle, Vector3d(1, -2, 0.5));
      INFO("angle = " << angle);
      CHECK((m * m.transpose()).isApprox(Matrix3d::Identity(), kTolerance));
      CHECK(m.determinant() == Catch::Approx(1.0).margin(kTolerance));
    }
  }
}
