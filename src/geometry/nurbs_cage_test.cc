#include <catch2/catch_all.hpp>
#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>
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

TEST_CASE("nurbs: extracted patches are watertight and exact where regular", "[nurbs]")
{
  NurbsCage c = boxCage(60, 40, 20);
  c.spec.default_crease = 1.0;
  const std::vector<NurbsPatch> patches = extractPatches(c, 2);
  REQUIRE(patches.size() == 6 * 16);

  // weld tessellated patches and require a closed, consistently oriented mesh
  std::map<std::tuple<long, long, long>, int> index;
  std::map<std::pair<int, int>, int> directed;
  int exactCount = 0;
  for (const NurbsPatch& p : patches) {
    REQUIRE(validate(p).empty());
    exactCount += p.exact ? 1 : 0;
    std::vector<Vector3d> pts;
    std::vector<std::vector<int>> faces;
    tessellate(p, 4, 4, pts, faces);
    std::vector<int> map;
    for (const Vector3d& q : pts) {
      const auto key =
        std::make_tuple(std::lround(q[0] * 1e6), std::lround(q[1] * 1e6), std::lround(q[2] * 1e6));
      map.push_back(index.emplace(key, static_cast<int>(index.size())).first->second);
    }
    for (const auto& f : faces) {
      for (int i = 0; i < 3; i++) directed[{map[f[i]], map[f[(i + 1) % 3]]}]++;
    }
  }
  CHECK(exactCount == 72);
  for (const auto& [edge, count] : directed) {
    CHECK(count == 1);
    CHECK(directed.count({edge.second, edge.first}) == 1);
  }
}

TEST_CASE("nurbs: clamped bezier patch interpolates its corners", "[nurbs]")
{
  NurbsPatch p;
  for (int i = 0; i < 4; i++) {
    p.ctrl.emplace_back();
    for (int j = 0; j < 4; j++)
      p.ctrl.back().emplace_back(i, j, (i == 1 || i == 2) && (j == 1 || j == 2) ? 3 : 0);
  }
  p.weights.assign(4, std::vector<double>(4, 1.0));
  p.knots_u = clampedKnots(4, 3);
  p.knots_v = clampedKnots(4, 3);
  REQUIRE(validate(p).empty());
  std::vector<Vector3d> pts;
  std::vector<std::vector<int>> faces;
  tessellate(p, 2, 2, pts, faces);
  REQUIRE(pts.size() == 9);
  CHECK((pts[0] - Vector3d(0, 0, 0)).norm() < 1e-12);
  CHECK((pts[8] - Vector3d(3, 3, 0)).norm() < 1e-12);
  CHECK(pts[4][2] == Catch::Approx(3.0 * 0.75 * 0.75));  // centre: B-spline average
}

TEST_CASE("nurbs: a regular cage becomes a single B-spline surface", "[nurbs]")
{
  // torus cage: 8 x 4 quads, every vertex has 4 edges
  NurbsCage c;
  const int nu = 8, nv = 4;
  for (int i = 0; i < nu; i++) {
    for (int j = 0; j < nv; j++) {
      const double a = 2 * M_PI * i / nu, b = 2 * M_PI * j / nv;
      c.points.emplace_back((30 + 10 * std::cos(b)) * std::cos(a), (30 + 10 * std::cos(b)) * std::sin(a),
                            10 * std::sin(b));
    }
  }
  for (int i = 0; i < nu; i++) {
    for (int j = 0; j < nv; j++) {
      const int i1 = (i + 1) % nu, j1 = (j + 1) % nv;
      c.faces.push_back({i * nv + j, i1 * nv + j, i1 * nv + j1, i * nv + j1});
    }
  }
  REQUIRE(validate(c).empty());
  REQUIRE(analyze(c).isExact());
  const std::vector<NurbsPatch> surfaces = extractSurfaces(c, 2);
  REQUIRE(surfaces.size() == 1);
  CHECK(surfaces[0].exact);
  CHECK(validate(surfaces[0]).empty());
  CHECK(surfaces[0].ctrl.size() * surfaces[0].ctrl[0].size() == (nu + 3) * (nv + 3));
}
