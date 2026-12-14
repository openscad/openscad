#include "geometry/nurbs/NurbsEvaluate.h"

#include <utility>

#include "geometry/PolySet.h"

std::unique_ptr<const Geometry> nurbs_evaluate(const nurbs::NurbsCage& cage,
                                               const NurbsEvalOptions& options)
{
  // Future B-Rep backend (OCCT), when available and enabled:
  //   if (auto brep = nurbs_evaluate_brep(cage, nurbs::analyze(cage), options)) return brep;
  return nurbs_evaluate_mesh(cage, options);
}

std::unique_ptr<const Geometry> nurbs_evaluate_mesh(const nurbs::NurbsCage& cage,
                                                    const NurbsEvalOptions& options)
{
  nurbs::SubdivisionResult sub = nurbs::subdivide(cage, options.level);

  auto ps = PolySet::createEmpty();
  ps->setConvexity(options.convexity);
  ps->vertices = std::move(sub.points);
  const bool withColors = !options.color_indices.empty();
  ps->indices.reserve(sub.faces.size() * 2);

  for (size_t f = 0; f < sub.faces.size(); f++) {
    const nurbs::Face& face = sub.faces[f];
    const int32_t color = withColors ? options.color_indices[sub.parentFace[f]] : -1;
    // polyhedron() faces are clockwise seen from outside, PolySet wants
    // counter-clockwise: reverse, same as the plain polyhedron path.
    if (face.size() == 4) {
      // Subdivided quads are not planar: split along the shorter diagonal.
      const auto& v = ps->vertices;
      const double d02 = (v[face[0]] - v[face[2]]).squaredNorm();
      const double d13 = (v[face[1]] - v[face[3]]).squaredNorm();
      if (d02 <= d13) {
        ps->indices.push_back({face[2], face[1], face[0]});
        ps->indices.push_back({face[3], face[2], face[0]});
      } else {
        ps->indices.push_back({face[3], face[1], face[0]});
        ps->indices.push_back({face[3], face[2], face[1]});
      }
      if (withColors) {
        ps->color_indices.push_back(color);
        ps->color_indices.push_back(color);
      }
    } else {
      // level 0 keeps the cage faces as they are
      IndexedFace reversed(face.rbegin(), face.rend());
      ps->indices.push_back(std::move(reversed));
      if (withColors) ps->color_indices.push_back(color);
    }
  }

  bool triangular = true;
  for (const auto& poly : ps->indices) triangular = triangular && poly.size() == 3;
  ps->setTriangular(triangular);
  if (withColors) ps->colors = options.colors;
  return ps;
}
