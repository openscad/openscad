#pragma once

#if defined(ENABLE_OCCT) && defined(ENABLE_CGAL)

#include <cstddef>
#include <memory>

#include "geometry/brep/BRepGeometry.h"
#include "geometry/cgal/CGALNefGeometry.h"

/**
 * A CGALNefGeometry (the result of a boolean with the CGAL backend) that
 * additionally carries the exact solid of the same operation. See BRepGeometry.
 * The Nef polyhedron only changes through transform() (resize() goes through
 * it as well); the in-place booleans (+=, -=, *=, minkowski) are only used on
 * plain CGALNefGeometry copies, so no fingerprint is needed here.
 */
class BRepCGALNefGeometry : public CGALNefGeometry, public ExactCarrier
{
public:
  BRepCGALNefGeometry(const CGALNefGeometry& nef, std::shared_ptr<const ExactShape> exact)
    : CGALNefGeometry(nef), exact_(std::move(exact))
  {
  }

  [[nodiscard]] std::unique_ptr<Geometry> copy() const override
  {
    return std::make_unique<BRepCGALNefGeometry>(*this);
  }
  [[nodiscard]] size_t memsize() const override { return CGALNefGeometry::memsize() + sizeof(exact_); }
  void transform(const Transform3d& mat) override
  {
    CGALNefGeometry::transform(mat);
    // A singular matrix empties the Nef polyhedron; the exact solid goes with it.
    exact_ = isEmpty() ? nullptr : ExactShape::transformed(exact_, mat);
  }

  [[nodiscard]] std::shared_ptr<const ExactShape> exactShape() const override { return exact_; }

private:
  std::shared_ptr<const ExactShape> exact_;
};

#endif
