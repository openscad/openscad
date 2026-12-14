#include <catch2/catch_all.hpp>
#include <algorithm>
#include <cmath>
#include <vector>

#include "geometry/linalg.h"
#include "geometry/nurbs/NurbsCage.h"

using namespace nurbs;

namespace {

// Box cage in polyhedron() orientation (clockwise seen from outside)
NurbsCage boxCage(double x, double y, double z)
{
  NurbsCage c;
  c.points = {{0, 0, 0}, {x, 0, 0}, {x, y, 0}, {0, y, 0}, {0, 0, z}, {x, 0, z}, {x, y, z}, {0, y, z}};
  c.faces = {{0, 1, 2, 3}, {4, 5, 1, 0}, {7, 6, 5, 4}, {5, 6, 2, 1}, {6, 7, 3, 2}, {7, 4, 0, 3}};
  return c;
}

}  // namespace

TEST_CASE("nurbs: smooth box shrinks inside its cage", "[nurbs]")
{
  const NurbsCage c = boxCage(60, 40, 20);
  REQUIRE(validate(c).empty());
  const SubdivisionResult r = subdivide(c, 3);
  CHECK(r.faces.size() == 6 * 64);
  for (const Vector3d& p : r.points) {
    CHECK(p[0] > 0.0);
    CHECK(p[0] < 60.0);
    CHECK(p[2] > 0.0);
    CHECK(p[2] < 20.0);
  }
  CHECK(analyze(c).inexactVertices.size() == 8);
}

TEST_CASE("nurbs: all sharp box stays a box and is exact", "[nurbs]")
{
  NurbsCage c = boxCage(60, 40, 20);
  c.spec.default_crease = NurbsSpec::SHARP;
  CHECK(analyze(c).isExact());
  const SubdivisionResult r = subdivide(c, 3);
  for (const Vector3d& p : r.points) {
    double d = 1e9;
    const double lim[3] = {60, 40, 20};
    for (int k = 0; k < 3; k++) d = std::min({d, std::fabs(p[k]), std::fabs(p[k] - lim[k])});
    CHECK(d < 1e-9);
  }
}

TEST_CASE("nurbs: one smooth edge rounds only that edge", "[nurbs]")
{
  NurbsCage c = boxCage(60, 40, 20);
  c.spec.default_crease = NurbsSpec::SHARP;
  c.spec.crease[NurbsSpec::edgeKey(5, 6)] = 0.0;
  const SubdivisionResult r = subdivide(c, 3);
  // cage corners away from the smooth edge are untouched
  CHECK((r.points[0] - c.points[0]).norm() < 1e-9);
  CHECK((r.points[4] - c.points[4]).norm() < 1e-9);
  // the ends of the smooth edge round together with it
  CHECK(r.points[5][0] < 60.0);
  CHECK(r.points[5][2] < 20.0);
  const CageAnalysis a = analyze(c);
  CHECK(a.inexactVertices == std::vector<int>{5, 6});
}

TEST_CASE("nurbs: weights pull the surface towards the vertex", "[nurbs]")
{
  NurbsCage plain = boxCage(10, 10, 10);
  NurbsCage heavy = plain;
  heavy.spec.weight[6] = 5.0;
  const Vector3d corner = plain.points[6];
  const double dPlain = (subdivide(plain, 3).points[6] - corner).norm();
  const double dHeavy = (subdivide(heavy, 3).points[6] - corner).norm();
  CHECK(dHeavy < dPlain);
}

TEST_CASE("nurbs: validation messages", "[nurbs]")
{
  NurbsCage c = boxCage(1, 1, 1);
  c.spec.crease[NurbsSpec::edgeKey(0, 6)] = 1.0;
  CHECK(validate(c).find("not an edge") != std::string::npos);

  NurbsCage d = boxCage(1, 1, 1);
  d.faces[1] = {0, 1, 5, 4};
  CHECK(validate(d).find("orientation") != std::string::npos);

  NurbsCage e = boxCage(1, 1, 1);
  e.spec.weight[3] = 0.0;
  CHECK(validate(e).find("weight") != std::string::npos);
}
