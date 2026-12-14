#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "geometry/Geometry.h"
#include "geometry/nurbs/NurbsCage.h"

/**
 * Backend dispatch for NURBS polyhedra.
 *
 * PolyhedronNode only calls nurbs_evaluate() and never knows which backend
 * produced the geometry:
 *  - today:      subdivision mesh (PolySet), accuracy from `level`
 *  - with OCCT:  exact B-Rep first (regular regions as B-spline faces, the
 *                rest fitted within tolerance), mesh backend as fallback
 *
 * Adding the B-Rep backend only touches NurbsEvaluate.cc plus a new
 * NurbsBRep.cc; cage, spec, validation and analysis stay shared.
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
