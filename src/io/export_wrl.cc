/*
 *  OpenSCAD (www.openscad.org)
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
#include <memory>
#include <ostream>

#include "geometry/Geometry.h"
#include "geometry/PolySet.h"
#include "geometry/PolySetUtils.h"
#include "io/export.h"

void export_wrl(const std::shared_ptr<const Geometry>& geom, std::ostream& output,
                const ExportInfo& exportInfo)
{
  // FIXME: In lazy union mode, should we export multiple IndexedFaceSets?
  auto ps = createSortedPolySet(*PolySetUtils::getGeometryAsPolySet(geom));

  output << "#VRML V2.0 utf8\n\n";

  output << "Shape {\n\n";

  output << "appearance Appearance { material Material {\n";
  output << "ambientIntensity 0.3\n";
  const auto& material = exportInfo.defaultColor;
  output << "diffuseColor " << material.r() << " " << material.g() << " " << material.b() << "\n";
  output << "specularColor 0.2 0.2 0.2\n";
  output << "shininess 0.3\n";
  output << "} }\n\n";

  output << "geometry IndexedFaceSet {\n\n";

  output << "creaseAngle 0.5\n\n";

  output << "coord Coordinate { point [\n";
  const auto& v = ps->vertices;
  const size_t numverts = v.size();
  for (size_t i = 0; i < numverts; ++i) {
    output << formatExportVector(v[i]);
    if (i < numverts - 1) {
      output << ",";
    }
    output << "\n";
  }
  output << "] }\n\n";

  output << "coordIndex [\n";
  const size_t numindices = ps->indices.size();
  for (size_t i = 0; i < numindices; ++i) {
    const auto& poly = ps->indices[i];
    for (size_t j = 0; j < poly.size(); j++) {
      output << poly[j];
      output << ",";
    }
    output << "-1\n";
  }
  output << "]\n\n";

  if (!ps->color_indices.empty()) {
    output << "colorPerVertex FALSE\n\n";
    output << "color Color { color [\n";
    for (size_t i = 0; i < ps->colors.size(); ++i) {
      auto color = ps->colors[i].resolved(exportInfo.defaultColor, exportInfo.defaultCutoutColor());
      float r, g, b, a;
      if (!color.getRgba(r, g, b, a)) {
        LOG(message_group::Error, "Invalid color in WRL export");
        return;
      }
      // Alpha channel ignored as WRL colours are RGB not RGBA
      output << " " << r << " " << g << " " << b << ",\n";
    }
    output << " " << material.r() << " " << material.g() << " " << material.b()
           << ", # default colour\n";
    output << "] }\n\n";
    output << "colorIndex [\n";
    for (size_t i = 0; i < ps->indices.size(); ++i) {
      auto color_index = ps->color_indices[i];
      output << ((color_index >= 0) ? color_index : ps->colors.size()) << " ";
    }
    output << "]\n\n";
  }

  output << "}\n\n";

  output << "}\n";
}
