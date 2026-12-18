#pragma once

#include <string>
#include <vector>

#include "geometry/linalg.h"
#include "geometry/nurbs/NurbsPatch.h"
#include "geometry/nurbs/NurbsSpec.h"

/**
 * Kernel-independent core of NURBS polyhedra.
 *
 * A NurbsCage is the control net (points + faces) plus its NurbsSpec.
 * Everything here works on plain std containers and Eigen, so it is usable
 * from the mesh backend (NurbsEvaluate.cc) and later from a B-Rep backend
 * that converts the regular regions into exact B-spline faces.
 */
namespace nurbs {

using Face = std::vector<int>;

struct NurbsCage {
  std::vector<Vector3d> points;
  std::vector<Face> faces;  // orientation as given by the user, any polygon size
  NurbsSpec spec;
};

/**
 * Result of the exactness analysis.
 *
 * Conservative: a vertex is only reported exact when the limit surface around
 * it is guaranteed to be a polynomial/rational bicubic B-spline:
 *  - smooth vertex with exactly 4 edges
 *  - crease vertex (2 sharp edges) with exactly 2 faces on each side
 *  - corner vertex where every sector between sharp edges is a single face
 * Finite (semi-sharp) creases count as smooth. Non-quad faces are never exact.
 */
struct CageAnalysis {
  std::vector<int> inexactVertices;  // sorted vertex indices
  std::vector<int> nonQuadFaces;     // sorted face indices
  bool isExact() const { return inexactVertices.empty() && nonQuadFaces.empty(); }
  std::string summary() const;
};

/**
 * Check that cage and spec fit together: manifold edges (max. 2 faces per
 * edge), crease keys are existing edges, weights > 0, indices in range.
 * Returns an empty string on success, otherwise a user readable message.
 */
std::string validate(const NurbsCage& cage);

CageAnalysis analyze(const NurbsCage& cage);

struct SubdivisionResult {
  std::vector<Vector3d> points;
  std::vector<Face> faces;      // quads, same orientation as the cage faces
  std::vector<int> parentFace;  // cage face index each output face descends from
};

/**
 * Catmull-Clark subdivision with semi-sharp creases (DeRose et al. 1998),
 * evaluated in homogeneous coordinates so per-vertex weights give the
 * rational surface. Boundary edges are treated as sharp creases.
 * The cage must have passed validate().
 */
SubdivisionResult subdivide(const NurbsCage& cage, int level);

/**
 * The limit surface as bicubic Bezier patches (clamped NURBS), one per face
 * after `level` (>= 1) subdivision steps. Faces whose neighbourhood is regular
 * are exact pieces of the limit surface (exact = true). The others get the
 * same boundary curves as their neighbours (watertight) and an approximated
 * interior. Sharp creases are exact cubic curves.
 */
std::vector<NurbsPatch> extractPatches(const NurbsCage& cage, int level);

/**
 * The same limit surface with as few patches as possible, for exact export:
 * every rectangular block of regular faces becomes one uniform B-spline
 * surface (on the cage itself where it is regular, otherwise after `level`
 * subdivision steps); only faces around extraordinary vertices and creases
 * stay single Bezier patches. Patch borders meet exactly (also T-junctions
 * between a large surface and small patches).
 */
std::vector<NurbsPatch> extractSurfaces(const NurbsCage& cage, int level);

// Longest cage edge, used to derive an automatic subdivision level.
double maxEdgeLength(const NurbsCage& cage);

}  // namespace nurbs
