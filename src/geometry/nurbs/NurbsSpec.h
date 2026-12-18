#pragma once

#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>

/**
 * NURBS attributes attached to a polyhedron control cage.
 *
 * The cage (points + faces of the polyhedron) is the control net of a
 * Catmull-Clark / bicubic B-spline surface. Only attributes that differ from
 * their defaults are stored. They are keyed by the fixed vertex indices of the
 * cage, so they stay valid when points move (drag, parameters).
 *
 * This struct is pure data: no Python, no mesh, no B-Rep kernel. Both the mesh
 * backend (subdivision) and a future B-Rep backend (OCCT) read the same spec.
 */
struct NurbsSpec {
  static constexpr double SHARP = std::numeric_limits<double>::infinity();

  using EdgeKey = std::pair<int, int>;  // always stored as (min, max)
  static EdgeKey edgeKey(int a, int b) { return a < b ? EdgeKey(a, b) : EdgeKey(b, a); }

  int degree = 3;               // only bicubic (Catmull-Clark) is supported for now
  int level = 0;                // mesh subdivision depth, 0 = derive from fn/fa/fs
  double default_crease = 0.0;  // 0 = smooth, SHARP = sharp, finite > 0 = semi-sharp
  bool exact = false;           // require an exactly representable NURBS limit surface

  // Ordered maps on purpose: iteration order must be identical on all
  // platforms (toString is part of the geometry cache key).
  std::map<EdgeKey, double> crease;  // per edge sharpness, overrides default_crease
  std::map<int, double> weight;      // per vertex rational weight, default 1
  std::vector<int> corner;           // vertices forced to stay sharp corners (sorted, unique)

  // Planned (NURSS): std::map<EdgeKey, double> knot;  per edge knot interval, default 1

  double creaseOf(int a, int b) const;
  double weightOf(int v) const;
  bool isCorner(int v) const;

  // Canonical text form, e.g. {degree = 3, default_crease = "sharp", crease = [[5, 6, 0]]}
  std::string toString() const;
};
