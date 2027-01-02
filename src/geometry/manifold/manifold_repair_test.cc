/*
 *  OpenSCAD (www.openscad.org)
 *  Copyright (C) 2026      The OpenSCAD Developers
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  As a special exception, you have permission to link this program
 *  with the CGAL library and distribute executables, as long as you
 *  follow the requirements of the GNU GPL in regard to all of the
 *  software in the executable aside from CGAL itself.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#ifdef ENABLE_MANIFOLD

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>

#include "geometry/PolySet.h"
#include "geometry/manifold/ManifoldGeometry.h"
#include "geometry/manifold/manifoldutils.h"

namespace {

constexpr double kPi = 3.14159265358979323846;

PolySet makeClosedBox(double x0, double y0, double z0, double x1, double y1, double z1)
{
  PolySet ps(3);
  ps.setTriangular(true);
  ps.vertices = {
    {x0, y0, z0}, {x1, y0, z0}, {x1, y1, z0}, {x0, y1, z0},
    {x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1},
  };
  ps.indices = {
    {0, 2, 1}, {0, 3, 2},  // bottom
    {4, 5, 6}, {4, 6, 7},  // top
    {0, 1, 5}, {0, 5, 4},  // front
    {2, 3, 7}, {2, 7, 6},  // back
    {0, 4, 7}, {0, 7, 3},  // left
    {1, 2, 6}, {1, 6, 5},  // right
  };
  return ps;
}

}  // namespace

TEST_CASE("Manifold repair stitches hollow tube walls without plugging the bore", "[manifold]")
{
  PolySet hollowTube(3);
  hollowTube.setTriangular(true);
  const int segments = 32;
  const double rOuter = 20.0;
  const double rInner = 10.0;
  const double height = 10.0;

  for (int i = 0; i < segments; ++i) {
    const double a = 2.0 * kPi * i / segments;
    const double ca = std::cos(a);
    const double sa = std::sin(a);
    hollowTube.vertices.emplace_back(rOuter * ca, rOuter * sa, 0.0);
    hollowTube.vertices.emplace_back(rOuter * ca, rOuter * sa, height);
    hollowTube.vertices.emplace_back(rInner * ca, rInner * sa, 0.0);
    hollowTube.vertices.emplace_back(rInner * ca, rInner * sa, height);
  }
  for (int i = 0; i < segments; ++i) {
    const int j = (i + 1) % segments;
    // Outer cylinder wall (outward winding).
    hollowTube.indices.push_back({4 * i, 4 * j, 4 * j + 1});
    hollowTube.indices.push_back({4 * i, 4 * j + 1, 4 * i + 1});
    // Inner cylinder wall intentionally reversed so cross-component orientation must flip it.
    hollowTube.indices.push_back({4 * i + 2, 4 * j + 3, 4 * j + 2});
    hollowTube.indices.push_back({4 * i + 2, 4 * i + 3, 4 * j + 3});
  }

  const auto repaired = ManifoldUtils::createManifoldFromPolySet(hollowTube);
  REQUIRE(repaired != nullptr);
  CHECK(repaired->getManifold().Status() == manifold::Manifold::Error::NoError);
  const double expectedVol = kPi * (rOuter * rOuter - rInner * rInner) * height;
  CHECK(repaired->getManifold().Volume() == Catch::Approx(expectedVol).epsilon(0.03));
}

TEST_CASE("Manifold repair rejects unclosed single-wall cylinder bore", "[manifold]")
{
  PolySet openBore(3);
  openBore.setTriangular(true);
  const int segments = 16;
  for (int i = 0; i < segments; ++i) {
    const double a = 2.0 * kPi * i / segments;
    openBore.vertices.emplace_back(12.0 * std::cos(a), 12.0 * std::sin(a), 0.0);
    openBore.vertices.emplace_back(12.0 * std::cos(a), 12.0 * std::sin(a), 10.0);
  }
  for (int i = 0; i < segments; ++i) {
    const int j = (i + 1) % segments;
    openBore.indices.push_back({2 * i, 2 * j, 2 * j + 1});
    openBore.indices.push_back({2 * i, 2 * j + 1, 2 * i + 1});
  }

  const auto repaired = ManifoldUtils::createManifoldFromPolySet(openBore);
  CHECK(repaired == nullptr);
}

TEST_CASE("Manifold repair drops coplanar 2D decal sheets while preserving solid volume", "[manifold]")
{
  PolySet ps = makeClosedBox(0.0, 0.0, 0.0, 10.0, 20.0, 5.0);
  const int base = static_cast<int>(ps.vertices.size());
  // Add a disconnected flat 2D quad lying on the z=5 top face.
  ps.vertices.emplace_back(2.0, 2.0, 5.0);
  ps.vertices.emplace_back(8.0, 2.0, 5.0);
  ps.vertices.emplace_back(8.0, 8.0, 5.0);
  ps.vertices.emplace_back(2.0, 8.0, 5.0);
  ps.indices.push_back({base, base + 1, base + 2});
  ps.indices.push_back({base, base + 2, base + 3});

  const auto repaired = ManifoldUtils::createManifoldFromPolySet(ps);
  REQUIRE(repaired != nullptr);
  CHECK(repaired->getManifold().Status() == manifold::Manifold::Error::NoError);
  CHECK(repaired->getManifold().Volume() == Catch::Approx(1000.0).epsilon(1e-3));
}

TEST_CASE("Manifold repair does not invent large missing walls on open shells", "[manifold]")
{
  PolySet openBox = makeClosedBox(0.0, 0.0, 0.0, 1.0, 1.0, 1.0);
  openBox.indices.pop_back();
  const auto repaired = ManifoldUtils::createManifoldFromPolySet(openBox);
  CHECK((repaired == nullptr || repaired->isEmpty()));
}

TEST_CASE("PolySet::memsize accounts for per-face color storage", "[manifold]")
{
  PolySet ps = makeClosedBox(0.0, 0.0, 0.0, 1.0, 1.0, 1.0);
  const size_t baseMem = ps.memsize();
  ps.colors.emplace_back(1.0f, 0.0f, 0.0f, 1.0f);
  ps.color_indices.assign(ps.indices.size(), 0);
  CHECK(ps.memsize() > baseMem);
}

#endif  // ENABLE_MANIFOLD
