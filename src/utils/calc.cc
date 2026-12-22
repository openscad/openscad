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
#include "utils/calc.h"

#include <double-conversion/double-conversion.h>

#include <algorithm>
#include <cassert>
#include <cmath>

#include "geometry/Grid.h"
#include "utils/degree_trig.h"

// Linear interpolate.  Can replace with std::lerp in C++20
double Calc::lerp(double a, double b, double t)
{
  return (1 - t) * a + t * b;
}

int Calc::decimalsRequired(double value)
{
  using double_conversion::DoubleToStringConverter;
  constexpr int maxDecimals = 7;
  if (!std::isfinite(value)) return 0;

  // The shortest digits that give the same number, e.g. "57" with the point at 0 for 0.57.
  char digits[DoubleToStringConverter::kBase10MaximalLength + 1];
  bool negative;
  int length;
  int point;
  DoubleToStringConverter::DoubleToAscii(value, DoubleToStringConverter::SHORTEST, 0, digits,
                                         sizeof(digits), &negative, &length, &point);
  return std::clamp(length - point, 0, maxDecimals);
}
