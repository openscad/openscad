#include <catch2/catch_all.hpp>
#include <algorithm>
#include <vector>

#include "geometry/polyhedron_orientation.h"

TEST_CASE("polyhedron orientation: only fully reversed closed polyhedra are inside out", "[polyhedron]")
{
  const std::vector<Vector3d> pts = {{0, 0, 0},  {10, 0, 0},  {10, 10, 0},  {0, 10, 0},
                                     {0, 0, 10}, {10, 0, 10}, {10, 10, 10}, {0, 10, 10}};
  // clockwise seen from outside, as polyhedron() expects
  const std::vector<std::vector<int>> faces = {{0, 1, 2, 3}, {7, 6, 5, 4}, {4, 5, 1, 0},
                                               {5, 6, 2, 1}, {6, 7, 3, 2}, {7, 4, 0, 3}};
  CHECK_FALSE(polyhedron_inside_out(pts, faces));

  auto reversed = faces;
  for (auto& f : reversed) std::reverse(f.begin(), f.end());
  CHECK(polyhedron_inside_out(pts, reversed));

  auto open = reversed;
  open.pop_back();
  CHECK_FALSE(polyhedron_inside_out(pts, open));

  auto mixed = reversed;
  std::reverse(mixed[0].begin(), mixed[0].end());
  CHECK_FALSE(polyhedron_inside_out(pts, mixed));
}
