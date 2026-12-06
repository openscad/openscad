#pragma once

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <ostream>
#include <sstream>
#include <string>

#include "core/AST.h"  // for Location

class ModuleInstantiation;
class Parameters;
struct Outline2d;
class RoofDiscretizer;

class CurveDiscretizer
{
public:
  // Default values of $fn, $fs, $fa and $fe.
  static constexpr double DEFAULT_FN = 0.0;
  static constexpr double DEFAULT_FS = 2.0;
  static constexpr double DEFAULT_FA = 12.0;
  static constexpr double DEFAULT_FE = 0.0;

  /**
   * Reads $fn, $fs, $fa (and $fe) from the parameters. Unusable values are replaced, with a
   * warning unless loc is Location::NONE.
   */
  CurveDiscretizer(const Parameters& parameters, const Location& loc = Location::NONE);

  CurveDiscretizer(double segmentsPerCircle);

  /**
   * @brief Initialize with a variable-lookup callback
   * Provide a function which returns the value for any named special.
   * Must work with "fn" (i.e. string will not have `$` in it).
   * Will not hold a reference to valueLookup after object constructed.
   * @param valueLookup Return the double value for a given named special when it's defined.
   */
  CurveDiscretizer(std::function<std::optional<double>(const char *)> valueLookup);

  /**
   * Returns true if $fn, $fa, $fs (and $fe) all have their default values,
   * i.e. the user did not ask for a specific resolution.
   */
  bool isDefault() const
  {
    return fn == DEFAULT_FN && fe == DEFAULT_FE && fa == DEFAULT_FA && fs == DEFAULT_FS;
  }

  /**
   * Calculate segments for a circle or circular arc.
   */
  std::optional<int> getCircularSegmentCount(double r, double angle_degrees = 360.0) const;

  /**
   * Returns the number of slices for a linear_extrude with twist.
   *
   * @param r_sqr Largest 2D delta from origin of all vertices, squared.
   * @param h Height of extrusion.
   * @param twist_degrees Total degrees the extrusion will twist while extruding.
   */
  std::optional<int> getHelixSlices(double r_sqr, double h, double twist_degrees) const;

  /**
   * Returns the number of slices for a linear_extrude with twist when scale is uniform.
   * FIXME: Should return similar results to getHelixSlices when scale==1? Is this more efficient? Why
   * does this exist and/or why does getHelixSlices exist separately otherwise?
   *
   * @param r_sqr Largest 2D delta from origin of all vertices, squared.
   * @param h Height of extrusion.
   * @param twist_degrees Total degrees the extrusion will twist while extruding.
   * @param scale Multiplier for X and Y axes.
   */
  std::optional<int> getConicalHelixSlices(double r_sqr, double height, double twist_degrees,
                                           double scale) const;

  /**
   * For linear_extrude with non-uniform scale.
   * Does not consider any twist in calculations.
   * Either use $fn directly as slices,
   * or divide the longest diagonal vertex extrude path by $fs.
   *
   * scale is not passed in since it was already used to calculate the largest delta.
   * We save an unnecessary sqrt by accepting the squared delta.
   *
   * @param delta_sqr largest 2D delta (before/after scaling) for all vertices, squared.
   */
  std::optional<int> getDiagonalSlices(double delta_sqr, double height) const;

  /**
   * Possibly add more segments to an outline for extruding more precisely.
   * If segments is specified, then it is the only segmentation done; then if
   * $fn is non-zero, it is the only segmentation done. Finally, use $fa and/or $fs.
   *
   * @param slices The number of volumetric slices.
   * @param segments If non-zero, then add vertices until outline has this many vertices.
   */
  Outline2d splitOutline(const Outline2d& o, double twist, double scale_x, double scale_y,
                         unsigned int slices, unsigned int segments) const;

  friend std::ostream& operator<<(std::ostream& stream, const CurveDiscretizer& f);
  bool isFnSpecifiedAndOdd() const { return static_cast<int>(fn) & 1; }

private:
  CurveDiscretizer(double fn, double fs, double fa) : fn(fn), fs(fs), fa(fa) {}
  void applyLimits(const Location& loc, const std::string& documentRoot);

protected:
  friend class RoofDiscretizer;
  double fn, fs, fa, fe;
};
std::ostream& operator<<(std::ostream& stream, const CurveDiscretizer& f);

class RoofDiscretizer
{
public:
  RoofDiscretizer(const CurveDiscretizer& d, double scale);
  bool overMaxAngle(double radians) const;
  inline bool hasMaxSegmentSqrLength() const { return max_segment_sqr_length > 0.0; }
  bool overMaxSegmentSqrLength(double segment_sqr_length) const;

private:
  const double max_angle_deviation;
  const double max_segment_sqr_length;
};
