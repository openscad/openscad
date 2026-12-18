#pragma once

#include <string>
#include <vector>

#include "geometry/linalg.h"

namespace nurbs {

/**
 * One tensor product NURBS patch. Kernel independent: the mesh path
 * tessellates it, a B-Rep backend can build a Geom_BSplineSurface from the
 * same data (poles = ctrl, weights, knots with multiplicities expanded).
 */
struct NurbsPatch {
  int degree_u = 3;
  int degree_v = 3;
  std::vector<std::vector<Vector3d>> ctrl;   // ctrl[i][j]: i along u, j along v
  std::vector<std::vector<double>> weights;  // same shape as ctrl
  std::vector<double> knots_u;               // size: ctrl.size() + degree_u + 1
  std::vector<double> knots_v;               // size: ctrl[0].size() + degree_v + 1
  int face = -1;                             // cage face this patch belongs to, -1 if none
  bool exact = false;                        // exact piece of the cage limit surface
};

// Canonical text form (cache key of nurbs_surface()), full precision
std::string toString(const NurbsPatch& patch);

// Clamped uniform knot vector for n control points and the given degree.
std::vector<double> clampedKnots(int n, int degree);

// Empty string on success, otherwise a user readable message.
std::string validate(const NurbsPatch& patch);

// Evaluate the patch on a grid with `segments_*` steps per non-empty knot
// span. Faces follow the polyhedron() winding of a cage face whose corners
// are ctrl[0][0] -> ctrl[n-1][0] -> ctrl[n-1][m-1] -> ctrl[0][m-1].
void tessellate(const NurbsPatch& patch, int segments_u, int segments_v, std::vector<Vector3d>& points,
                std::vector<std::vector<int>>& faces);

}  // namespace nurbs
