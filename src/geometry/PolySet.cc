/*
 *  OpenSCAD (www.openscad.org)
 *  Copyright (C) 2009-2011 Clifford Wolf <clifford@clifford.at> and
 *                          Marius Kintel <marius@kintel.net>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  As a special exception, you have permission to link this program
 *  with the CGAL library and distribute executables, as long as you
 *  follow the requirements of the GNU GPL in regard to all of the
 *  software in the executable aside from CGAL.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 *
 */

#include "geometry/PolySet.h"

#include <Eigen/LU>
#include <algorithm>
#include <cstddef>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "geometry/Geometry.h"
#include "geometry/Grid.h"
#include "geometry/PolySetUtils.h"
#include "geometry/linalg.h"
#include "utils/printutils.h"

/*! /class PolySet

   The PolySet class fulfils multiple tasks, partially for historical reasons.
   FIXME: It's a bit messy and is a prime target for refactoring.

   1) Store 2D and 3D polygon meshes from all origins
   2) Store 2D outlines, used for rendering edges (2D only)
   3) Rendering of polygons and edges


   PolySet must only contain convex polygons

 */

PolySet::PolySet(unsigned int dim, boost::tribool convex) : dim_(dim), convex_(convex)
{
}

PolySet::PolySet(const PolySet& other)
  : Geometry(other),
    indices(other.indices),
    vertices(other.vertices),
    color_indices(other.color_indices),
    colors(other.colors),
    is_triangular_(other.is_triangular_),
    dim_(other.dim_),
    convex_(other.convex_),
    bbox_(other.bbox_),
    is_manifold_(other.is_manifold_)
{
}

PolySet& PolySet::operator=(const PolySet& other)
{
  if (this != &other) {
    Geometry::operator=(other);
    indices = other.indices;
    vertices = other.vertices;
    color_indices = other.color_indices;
    colors = other.colors;
    is_triangular_ = other.is_triangular_;
    dim_ = other.dim_;
    convex_ = other.convex_;
    bbox_ = other.bbox_;
    is_manifold_ = other.is_manifold_;
    tessellated_cache_.reset();
  }
  return *this;
}

std::unique_ptr<Geometry> PolySet::copy() const
{
  return std::make_unique<PolySet>(*this);
}

std::string PolySet::dump() const
{
  std::ostringstream out;
  out << "PolySet:" << "\n dimensions:" << dim_ << "\n convexity:" << this->convexity
      << "\n manifold: " << this->is_manifold_ << "\n num polygons: " << indices.size()
      << "\n polygons data:";
  for (const auto& polygon : indices) {
    out << "\n  polygon begin:";
    for (auto v : polygon) {
      out << "\n   vertex:" << this->vertices[v].transpose();
    }
  }
  out << "\nPolySet end";
  return out.str();
}

BoundingBox PolySet::getBoundingBox() const
{
  if (bbox_.isNull()) {
    for (const auto& v : vertices) {
      bbox_.extend(v);
    }
  }
  return bbox_;
}

size_t PolySet::memsize() const
{
  size_t mem = 0;
  for (const auto& p : this->indices) mem += p.size() * sizeof(int);
  mem += this->vertices.size() * sizeof(Vector3d);
  mem += this->colors.size() * sizeof(Color4f);
  mem += this->color_indices.size() * sizeof(int32_t);
  mem += sizeof(PolySet);
  return mem;
}
void PolySet::transform(const Transform3d& mat)
{
  // If mirroring transform, flip faces to avoid the object to end up being inside-out
  bool mirrored = mat.matrix().determinant() < 0;

  for (auto& v : this->vertices) v = mat * v;

  if (mirrored)
    for (auto& p : this->indices) {
      std::reverse(p.begin(), p.end());
    }
  bbox_.setNull();
  tessellated_cache_.reset();
}

void PolySet::setColor(const Color4f& c)
{
  colors = {c};
  color_indices.assign(indices.size(), 0);
  tessellated_cache_.reset();
}

bool PolySet::hasAllColorsAssigned() const
{
  if (colors.empty() || color_indices.size() != indices.size()) return false;
  for (int32_t ci : color_indices) {
    if (ci < 0 || static_cast<size_t>(ci) >= colors.size() || !colors[ci].isValid()) {
      return false;
    }
  }
  return true;
}

void PolySet::setDefaultColor(const Color4f& c)
{
  if (colors.empty()) {
    setColor(c);
    return;
  }
  if (hasAllColorsAssigned()) return;
  const int32_t fillIdx = static_cast<int32_t>(colors.size());
  colors.push_back(c);
  if (color_indices.size() < indices.size()) {
    color_indices.resize(indices.size(), -1);
  }
  for (int32_t& ci : color_indices) {
    if (ci < 0 || static_cast<size_t>(ci) >= colors.size() || !colors[ci].isValid()) {
      ci = fillIdx;
    }
  }
  tessellated_cache_.reset();
}

bool PolySet::isConvex() const
{
  if (convex_ || this->isEmpty()) return true;
  if (!convex_) return false;
  const bool is_convex = PolySetUtils::is_approximately_convex(*this);
  convex_ = is_convex;
  return is_convex;
}

void PolySet::resize(const Vector3d& newsize, const Eigen::Matrix<bool, 3, 1>& autosize)
{
  this->transform(GeometryUtils::getResizeTransform(this->getBoundingBox(), newsize, autosize));
}

namespace {

// Newell's method; robust for non-planar and non-convex polygons.
Vector3d faceNormal(const IndexedFace& face, const std::vector<Vector3d>& vertices)
{
  Vector3d normal(0, 0, 0);
  for (size_t i = 0; i < face.size(); ++i) {
    const auto& curr = vertices[face[i]];
    const auto& next = vertices[face[(i + 1) % face.size()]];
    normal +=
      Vector3d((curr[1] - next[1]) * (curr[2] + next[2]), (curr[2] - next[2]) * (curr[0] + next[0]),
               (curr[0] - next[0]) * (curr[1] + next[1]));
  }
  return normal;
}

}  // namespace

/*!
   Quantizes vertices by gridding them as well as merges close vertices belonging to
   neighboring grids.
   May reduce the number of polygons if polygons collapse into < 3 vertices.

   Since vertices are moved independently of the mesh topology, quantization may
   invert (flip) or degenerate faces when vertices are closer to each other than
   the grid resolution, causing the mesh to self-intersect (see issue #6582).

   Returns the number of remaining faces that were inverted or degenerated by quantization.
   If non-zero, the caller may want to retry with a finer resolution.
 */
size_t PolySet::quantizeVertices(std::vector<Vector3d> *pPointsOut, double resolution)
{
  const bool has_colors = !this->color_indices.empty();
  const std::vector<Vector3d> original_vertices = this->vertices;
  Grid3d<unsigned int> grid(resolution);
  std::vector<unsigned int> polygon_indices;  // Vertex indices in one polygon
  for (size_t i = 0; i < this->indices.size();) {
    IndexedFace& ind_f = this->indices[i];
    polygon_indices.resize(ind_f.size());
    // Quantize all vertices. Build index list
    for (unsigned int i = 0; i < ind_f.size(); ++i) {
      polygon_indices[i] = grid.align(this->vertices[ind_f[i]]);
      if (pPointsOut && pPointsOut->size() < grid.db.size()) {
        pPointsOut->push_back(this->vertices[ind_f[i]]);
      }
    }
    // Remove consecutive duplicate vertices
    auto currp = ind_f.begin();
    for (unsigned int i = 0; i < polygon_indices.size(); ++i) {
      if (polygon_indices[i] != polygon_indices[(i + 1) % polygon_indices.size()]) {
        (*currp++) = ind_f[i];
      }
    }
    ind_f.erase(currp, ind_f.end());
    if (ind_f.size() < 3) {
      PRINTD("Removing collapsed polygon due to quantizing");
      this->indices.erase(this->indices.begin() + i);
      if (has_colors) this->color_indices.erase(this->color_indices.begin() + i);
    } else {
      i++;
    }
  }

  size_t num_invalidated = 0;
  for (const auto& face : this->indices) {
    const Vector3d original_normal = faceNormal(face, original_vertices);
    if (original_normal.squaredNorm() == 0) continue;  // Face was already degenerate
    const Vector3d new_normal = faceNormal(face, this->vertices);
    if (new_normal.squaredNorm() == 0 || original_normal.dot(new_normal) <= 0) num_invalidated++;
  }
  return num_invalidated;
}
