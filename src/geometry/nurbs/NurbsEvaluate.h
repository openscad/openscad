#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "geometry/Geometry.h"
#include "geometry/nurbs/NurbsCage.h"

/**
 * Backend dispatch for NURBS polyhedra.
 *
 * PolyhedronNode only calls nurbs_evaluate():
 *  - always:     subdivision mesh (PolySet), accuracy from `level`; it stays the
 *                source of truth for rendering, mesh booleans and mesh exports
 *  - with OCCT:  plus an exact solid (ExactShape::nurbsCage), built lazily from
 *                the extracted patches as sewn B-spline faces, used by STEP export
 */
struct NurbsEvalOptions {
  int level = 3;  // subdivision depth for the mesh backend
  int convexity = 1;
  std::vector<Color4f> colors;         // per-face colors of the cage, may be empty
  std::vector<int32_t> color_indices;  // per cage face, may be empty
};

std::unique_ptr<const Geometry> nurbs_evaluate(const nurbs::NurbsCage& cage,
                                               const NurbsEvalOptions& options);

// Mesh backend, exposed for tests and as fallback for the B-Rep backend.
std::unique_ptr<const Geometry> nurbs_evaluate_mesh(const nurbs::NurbsCage& cage,
                                                    const NurbsEvalOptions& options);
