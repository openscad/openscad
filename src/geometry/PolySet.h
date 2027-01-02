#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "geometry/Geometry.h"
#include "geometry/GeometryUtils.h"
#include "geometry/Grid.h"
#include "geometry/Polygon2d.h"
#include "geometry/linalg.h"
#include "utils/boost-utils.h"

class PolySetBuilder;

class PolySet : public Geometry
{
  friend class PolySetBuilder;

public:
  VISITABLE_GEOMETRY();
  PolygonIndices indices;
  std::vector<Vector3d> vertices;
  // Per polygon color, indexing the colors vector below. Can be empty, and -1 means no specific color.
  std::vector<int32_t> color_indices;
  std::vector<Color4f> colors;

  PolySet(unsigned int dim, boost::tribool convex = unknown);
  PolySet(const PolySet& other);
  PolySet(PolySet&&) noexcept = default;
  PolySet& operator=(const PolySet& other);
  PolySet& operator=(PolySet&&) noexcept = default;

  size_t memsize() const override;
  BoundingBox getBoundingBox() const override;
  std::string dump() const override;
  unsigned int getDimension() const override { return dim_; }
  bool isEmpty() const override { return indices.empty(); }
  std::unique_ptr<Geometry> copy() const override;

  size_t quantizeVertices(std::vector<Vector3d> *pPointsOut = nullptr, double resolution = GRID_FINE);
  size_t numFacets() const override { return indices.size(); }
  void transform(const Transform3d& mat) override;
  void resize(const Vector3d& newsize, const Eigen::Matrix<bool, 3, 1>& autosize) override;
  void setColor(const Color4f& c) override;
  void setDefaultColor(const Color4f& c) override;
  [[nodiscard]] bool hasAllColorsAssigned() const override;

  [[nodiscard]] std::shared_ptr<const PolySet> cachedTessellated() const { return tessellated_cache_; }
  void setCachedTessellated(std::shared_ptr<const PolySet> tess) const
  {
    tessellated_cache_ = std::move(tess);
  }

  bool isConvex() const;
  boost::tribool convexValue() const { return convex_; }

  bool isManifold() const { return is_manifold_; }
  void setManifold(bool manifold) { is_manifold_ = manifold; }

  bool isTriangular() const { return is_triangular_; }
  void setTriangular(bool triangular) { is_triangular_ = triangular; }

  static std::unique_ptr<PolySet> createEmpty() { return std::make_unique<PolySet>(3); }

private:
  bool is_triangular_ = false;
  unsigned int dim_;
  mutable boost::tribool convex_;
  mutable BoundingBox bbox_;

  // Sometimes it's useful to know whether a PolySet was created from a source guaranteed to be manifold
  // (e.g. ManifoldGeometry), as that can make conversion and repair more convenient.
  // "Manifold" is defined as an ε-valid mesh, see
  // https://github.com/elalish/manifold/wiki/Manifold-Library#definition-of-%CE%B5-valid
  bool is_manifold_ = false;  // false means "unknown"
  mutable std::shared_ptr<const PolySet> tessellated_cache_;
};
