/*
 *  OpenSCAD (www.openscad.org)
 *  Copyright (C) 2009-2011 Clifford Wolf <clifford@clifford.at> and
 *                          Marius Kintel <marius@kintel.net>
 *  Copyright (C) 2021      Konstantin Podsvirov <konstantin@podsvirov.pro>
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

#include <cstddef>
#include <cstdint>
#include <memory>
#include <ostream>

#include "geometry/Geometry.h"
#include "geometry/PolySet.h"
#include "geometry/PolySetUtils.h"
#include "io/export.h"

// https://en.wikipedia.org/wiki/OFF_(file_format)
//
// https://segeval.cs.princeton.edu/public/off_format.html
// Note: OFF header is supposed to be the only content on the
// first line, the docs above show that wrong in the first
// example.

void export_off(const std::shared_ptr<const Geometry>& geom, std::ostream& output,
                const ExportInfo& exportInfo)
{
  auto ps = createSortedPolySet(*PolySetUtils::getGeometryAsPolySet(geom));
  const auto& v = ps->vertices;
  const size_t numverts = v.size();

  output << "OFF\n" << numverts << " " << ps->indices.size() << " 0\n";
  for (size_t i = 0; i < numverts; ++i) {
    output << formatExportVector(v[i]) << " " << "\n";
  }

  auto has_color = !ps->color_indices.empty();

  for (size_t i = 0; i < ps->indices.size(); ++i) {
    const size_t nverts = ps->indices[i].size();
    output << nverts;
    for (size_t n = 0; n < nverts; ++n) output << " " << ps->indices[i][n];
    if (has_color) {
      auto color_index = ps->color_indices[i];
      auto color = color_index >= 0 ? ps->colors[color_index].resolved(exportInfo.defaultColor,
                                                                       exportInfo.defaultCutoutColor())
                                    : exportInfo.defaultColor;
      int r, g, b, a;
      if (!color.getRgba(r, g, b, a)) {
        LOG(message_group::Error, "Invalid color in OFF export");
        return;
      }
      output << " " << r << " " << g << " " << b;
      // Alpha channel is read by apps like MeshLab.
      if (a != 255) output << " " << a;
    }
    output << "\n";
  }
}
