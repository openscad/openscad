#pragma once

#include <map>
#include <utility>
#include <vector>

#include "geometry/linalg.h"

/**
 * True if a polyhedron() face list is a closed, consistently wound surface
 * whose faces are all the wrong way round: counter-clockwise seen from
 * outside instead of clockwise (e.g. faces taken from mesh()).
 * Open or non-manifold face lists always return false, they are left as given.
 */
template <typename FaceList>
bool polyhedron_inside_out(const std::vector<Vector3d>& points, const FaceList& faces)
{
  std::map<std::pair<int, int>, int> directed;
  double volume = 0.0;
  for (const auto& face : faces) {
    const size_t n = face.size();
    if (n < 3) return false;
    for (size_t i = 0; i < n; i++) {
      const int a = static_cast<int>(face[i]), b = static_cast<int>(face[(i + 1) % n]);
      if (a < 0 || b < 0 || a >= static_cast<int>(points.size()) ||
          b >= static_cast<int>(points.size())) {
        return false;
      }
      if (++directed[{a, b}] > 1) return false;  // edge used twice in the same direction
    }
    const Vector3d& p0 = points[face[0]];
    for (size_t i = 1; i + 1 < n; i++) volume += p0.dot(points[face[i]].cross(points[face[i + 1]]));
  }
  for (const auto& [edge, count] : directed) {
    if (!directed.count({edge.second, edge.first})) return false;  // open
  }
  // clockwise seen from outside gives a negative signed volume in the given order
  return volume > 0.0;
}
