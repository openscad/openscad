#include "rotate_extrude.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <memory>
#include <utility>
#include <vector>

#include "core/CurveDiscretizer.h"
#include "core/RotateExtrudeNode.h"
#include "geometry/Geometry.h"
#include "geometry/GeometryUtils.h"
#include "geometry/PolySet.h"
#include "geometry/PolySetBuilder.h"
#include "geometry/PolySetUtils.h"
#include "geometry/Polygon2d.h"
#include "geometry/linalg.h"
#include "utils/calc.h"
#include "utils/degree_trig.h"
#include "utils/printutils.h"

static std::unique_ptr<PolySet> assemblePolySetForManifold(
  const Polygon2d& polyref, std::vector<Vector3d>& vertices, PolygonIndices& indices, bool closed,
  int convexity, const std::vector<int>& last_ring, bool flip_faces)
{
  auto final_polyset = std::make_unique<PolySet>(3, false);
  final_polyset->setTriangular(true);
  final_polyset->setConvexity(convexity);
  final_polyset->vertices = std::move(vertices);
  final_polyset->indices = std::move(indices);

  if (!closed) {
    // Create top and bottom face.
    auto ps_bottom = polyref.tessellate();  // bottom
    // Flip vertex ordering for bottom polygon unless flip_faces is true
    if (!flip_faces) {
      for (auto& p : ps_bottom->indices) {
        std::reverse(p.begin(), p.end());
      }
    }
    std::copy(ps_bottom->indices.begin(), ps_bottom->indices.end(),
              std::back_inserter(final_polyset->indices));

    for (auto& p : ps_bottom->indices) {
      std::reverse(p.begin(), p.end());
      for (auto& i : p) {
        i = last_ring[i];
      }
    }
    std::copy(ps_bottom->indices.begin(), ps_bottom->indices.end(),
              std::back_inserter(final_polyset->indices));
  }

  //  LOG(PolySetUtils::polySetToPolyhedronSource(*final_polyset));

  return final_polyset;
}

/*!
   Input to extrude should be clean. This means non-intersecting, correct winding order
   etc., the input coming from a library like Clipper.

   Vertices on the Y axis are shared by all rings, and the faces swept by edges touching the axis
   are triangles instead of quads (or left out for edges on the axis), so that the result has no
   zero-area triangles.
 */
std::unique_ptr<Geometry> rotatePolygon(const RotateExtrudeNode& node, const Polygon2d& poly)
{
  if (node.angle == 0) return nullptr;

  double min_x = 0;
  double max_x = 0;
  for (const auto& o : poly.outlines()) {
    for (const auto& v : o.vertices) {
      min_x = fmin(min_x, v[0]);
      max_x = fmax(max_x, v[0]);
    }
  }

  if (max_x > 0 && min_x < 0) {
    LOG(message_group::Error,
        "Children of rotate_extrude() may not lie across the Y axis (Range of X coords for all children "
        "[%1$.2f : %2$.2f])",
        min_x, max_x);
    return nullptr;
  }

  // # of sections. For closed rotations, # vertices is thus fragments*outline_size. For open
  // rotations # vertices is (fragments+1)*outline_size.
  const int num_sections = node.discretizer.getCircularSegmentCount(max_x - min_x, node.angle)
                             .value_or(std::max(1, static_cast<int>(std::fabs(node.angle) / 360 * 3)));
  const bool closed = node.angle == 360;
  // # of rings of vertices
  const size_t num_rings = num_sections + (closed ? 0 : 1);

  const bool flip_faces = (min_x >= 0 && node.angle > 0) || (min_x < 0 && node.angle < 0);

  // slice_stride is the number of vertices in a single ring
  size_t slice_stride = 0;
  for (const auto& o : poly.outlines()) {
    slice_stride += o.vertices.size();
  }
  // A vertex on the rotation axis is the same in every ring, so it's created once, in the first
  // ring. ring_index[j][k] is the index of vertex k of the outlines in ring j.
  std::vector<bool> on_axis;
  on_axis.reserve(slice_stride);
  for (const auto& outline : poly.outlines()) {
    for (const auto& v : outline.vertices) {
      on_axis.push_back(v[0] == 0);
    }
  }
  std::vector<Vector3d> vertices;
  vertices.reserve(slice_stride * num_rings);
  std::vector<std::vector<int>> ring_index(num_rings, std::vector<int>(slice_stride));
  for (unsigned int j = 0; j < num_rings; ++j) {
    const double angle = node.start + j * node.angle / num_sections;  // start on the X axis
    size_t k = 0;
    for (const auto& outline : poly.outlines()) {
      for (const auto& v : outline.vertices) {
        if (j > 0 && on_axis[k]) {
          ring_index[j][k] = ring_index[0][k];
        } else {
          ring_index[j][k] = vertices.size();
          vertices.emplace_back(v[0] * cos_degrees(angle), v[0] * sin_degrees(angle), v[1]);
        }
        ++k;
      }
    }
  }

  PolygonIndices indices;
  indices.reserve(slice_stride * num_sections * 2);  // sides + endcaps if needed

  // Calculate all indices. Each outline edge sweeps a quad per section. If one end of the edge is on
  // the axis, the quad is a triangle; if both are, the quad has no area and is left out.
  for (unsigned int slice_idx = 1; slice_idx <= num_sections; slice_idx++) {
    const auto& prev_ring = ring_index[slice_idx - 1];
    const auto& curr_ring = ring_index[slice_idx % num_rings];
    int curr_outline = 0;
    for (const auto& outline : poly.outlines()) {
      assert(outline.vertices.size() > 2);
      for (size_t i = 1; i <= outline.vertices.size(); ++i) {
        const int curr_idx = curr_outline + (i % outline.vertices.size());
        const int prev_idx = curr_outline + i - 1;
        const int p_prev = prev_ring[prev_idx], p_curr = prev_ring[curr_idx];
        const int c_prev = curr_ring[prev_idx], c_curr = curr_ring[curr_idx];
        // The first triangle uses both copies of curr_idx, the second both copies of prev_idx.
        if (!on_axis[curr_idx]) {
          if (flip_faces) indices.push_back({p_prev, c_curr, p_curr});
          else indices.push_back({p_curr, c_curr, p_prev});
        }
        if (!on_axis[prev_idx]) {
          if (flip_faces) indices.push_back({c_curr, p_prev, c_prev});
          else indices.push_back({c_prev, p_prev, c_curr});
        }
      }
      curr_outline += outline.vertices.size();
    }
  }

  // TODO(kintel): Without Manifold, we don't have such tessellator available which guarantees to not
  // modify vertices, so we technically may end up with broken end caps if we build OpenSCAD without
  // ENABLE_MANIFOLD. Should be fixed, but it's low priority and it's not trivial to come up with a test
  // case for this.
  return assemblePolySetForManifold(poly, vertices, indices, closed, node.convexity,
                                    ring_index[num_rings - 1], flip_faces);
}
