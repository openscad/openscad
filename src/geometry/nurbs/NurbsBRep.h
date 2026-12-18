#pragma once

#ifdef ENABLE_OCCT

#include <vector>

#include "geometry/nurbs/NurbsPatch.h"

class TopoDS_Face;
class TopoDS_Shape;

/**
 * B-Rep backend of the NURBS code: turns NurbsPatch data into OpenCASCADE
 * B-spline faces and sews them. Only used from ExactShape, so that
 * OpenCASCADE stays out of the kernel independent NURBS core.
 */
namespace nurbs {

/// Exact Geom_BSplineSurface face of one patch (natural bounds). Null face on failure.
TopoDS_Face brepFace(const NurbsPatch& patch);

/**
 * Sew faces along their common borders. A closed result becomes a solid
 * oriented outwards, an open one stays a shell (or compound of shells).
 * Returns a null shape if nothing could be sewn.
 */
TopoDS_Shape brepSew(const std::vector<TopoDS_Face>& faces, double tolerance);

/// Sewing tolerance for faces of the given overall size
double brepTolerance(const std::vector<NurbsPatch>& patches);

}  // namespace nurbs

#endif  // ENABLE_OCCT
