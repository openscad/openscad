/*
 *  OpenSCAD (www.openscad.org)
 *  Copyright (C) 2009-2014 Clifford Wolf <clifford@clifford.at> and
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
#pragma once

#include <string>
#include <vector>

#include "core/customizer/ParameterObject.h"
#include "core/customizer/ParameterSet.h"

// Keeps saved configurations attached to a parameter when the parameter is
// renamed in the .scad source.
namespace ParameterRenameDetector {

struct Rename {
  std::string from;
  std::string to;
};

// Compares the parameter lists before and after a re-parse. A parameter that
// disappeared is paired with one that appeared if both have the same type and
//  - they sit at the same position in the list, or
//  - they are the only unpaired removal and addition of that type.
std::vector<Rename> detect(const ParameterObjects& before, const ParameterObjects& after);

// Moves each set's value from `from` to `to`; an existing value under `to` is
// kept. Returns the number of values moved.
int applyToSets(ParameterSets& sets, const std::vector<Rename>& renames);

}  // namespace ParameterRenameDetector
