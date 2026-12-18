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
#include <libxml/xmlwriter.h>

#include <cassert>
#include <cmath>
#include <locale>
#include <memory>
#include <ostream>
#include <sstream>

#include "geometry/Geometry.h"
#include "geometry/PolySet.h"
#include "geometry/Polygon2d.h"
#include "geometry/linalg.h"
#include "io/export.h"

namespace {

// Keep the path data readable without buffering a whole polygon. Attribute text goes
// through the writer's escaping API. Only the literal line break is written raw.
bool write_path_line(xmlTextWriterPtr writer, std::ostringstream& line)
{
  if (!line || xmlTextWriterWriteString(writer, BAD_CAST line.str().c_str()) < 0 ||
      xmlTextWriterWriteRaw(writer, BAD_CAST "\n") < 0) {
    return false;
  }
  line.str("");
  return true;
}

bool append_svg(const Polygon2d& poly, xmlTextWriterPtr writer, const ExportSvgOptions& options)
{
  std::ostringstream line;
  line.imbue(std::locale::classic());
  if (xmlTextWriterStartElement(writer, BAD_CAST "path") < 0 ||
      xmlTextWriterStartAttribute(writer, BAD_CAST "d") < 0 || !write_path_line(writer, line)) {
    return false;
  }
  for (const auto& o : poly.outlines()) {
    if (o.vertices.empty()) {
      continue;
    }

    const Eigen::Vector2d& p0 = o.vertices[0];
    line << "M " << p0.x() << "," << -p0.y();
    for (unsigned int idx = 1; idx < o.vertices.size(); ++idx) {
      const Eigen::Vector2d& p = o.vertices[idx];
      line << " L " << p.x() << "," << -p.y();
      if ((idx % 6) == 5 && !write_path_line(writer, line)) return false;
    }
    line << " z";
    if (!write_path_line(writer, line)) return false;
  }
  line << options.strokeWidth;
  const char *stroke = options.stroke ? options.strokeColor.c_str() : "none";
  const char *fill = options.fill ? options.fillColor.c_str() : "none";
  return line && xmlTextWriterEndAttribute(writer) >= 0 &&
         xmlTextWriterWriteAttribute(writer, BAD_CAST "stroke", BAD_CAST stroke) >= 0 &&
         xmlTextWriterWriteAttribute(writer, BAD_CAST "fill", BAD_CAST fill) >= 0 &&
         xmlTextWriterWriteAttribute(writer, BAD_CAST "stroke-width", BAD_CAST line.str().c_str()) >=
           0 &&
         xmlTextWriterEndElement(writer) >= 0;
}

bool append_svg(const std::shared_ptr<const Geometry>& geom, xmlTextWriterPtr writer,
                const ExportSvgOptions& options)
{
  if (const auto geomlist = std::dynamic_pointer_cast<const GeometryList>(geom)) {
    for (const auto& item : geomlist->getChildren()) {
      if (!append_svg(item.second, writer, options)) return false;
    }
  } else if (const auto poly = std::dynamic_pointer_cast<const Polygon2d>(geom)) {
    return append_svg(*poly, writer, options);
  } else if (std::dynamic_pointer_cast<const PolySet>(geom)) {  // NOLINT(bugprone-branch-clone)
    assert(false && "Unsupported file format");
  } else {  // NOLINT(bugprone-branch-clone)
    assert(false && "Export as SVG for this geometry type is not supported");
  }
  return true;
}

int write_output(void *context, const char *data, int length)
{
  auto& output = *static_cast<std::ostream *>(context);
  try {
    return output.write(data, length) ? length : -1;
  } catch (...) {
    return -1;  // Exceptions must not cross libxml2's C callback.
  }
}

}  // namespace

void export_svg(const std::shared_ptr<const Geometry>& geom, std::ostream& output,
                const ExportInfo& exportInfo)
{
  const ExportSvgOptions defaults;
  const auto& options = exportInfo.optionsSvg ? *exportInfo.optionsSvg : defaults;
  const BoundingBox bbox = geom->getBoundingBox();
  const double strokePad = options.stroke ? options.strokeWidth / 2.0 : 0.0;
  const int minx = (int)floor(bbox.min().x() - strokePad);
  const int miny = (int)floor(-bbox.max().y() - strokePad);
  const int maxx = (int)ceil(bbox.max().x() + strokePad);
  const int maxy = (int)ceil(-bbox.min().y() + strokePad);
  const int width = maxx - minx;
  const int height = maxy - miny;

  xmlOutputBufferPtr buffer = xmlOutputBufferCreateIO(write_output, nullptr, &output, nullptr);
  if (!buffer) {
    output.setstate(std::ios::badbit);
    return;
  }
  const std::unique_ptr<xmlTextWriter, decltype(&xmlFreeTextWriter)> writer(xmlNewTextWriter(buffer),
                                                                            xmlFreeTextWriter);
  if (!writer) {
    xmlOutputBufferClose(buffer);
    output.setstate(std::ios::badbit);
    return;
  }
  auto *w = writer.get();
  if (xmlTextWriterStartDocument(w, nullptr, nullptr, "no") < 0 ||
      xmlTextWriterWriteDTD(w, BAD_CAST "svg", BAD_CAST "-//W3C//DTD SVG 1.1//EN",
                            BAD_CAST "http://www.w3.org/Graphics/SVG/1.1/DTD/svg11.dtd", nullptr) < 0 ||
      xmlTextWriterWriteString(w, BAD_CAST "\n") < 0 || xmlTextWriterSetIndent(w, 1) < 0 ||
      xmlTextWriterSetIndentString(w, BAD_CAST "") < 0 ||
      xmlTextWriterStartElement(w, BAD_CAST "svg") < 0 ||
      xmlTextWriterWriteFormatAttribute(w, BAD_CAST "width", "%dmm", width) < 0 ||
      xmlTextWriterWriteFormatAttribute(w, BAD_CAST "height", "%dmm", height) < 0 ||
      xmlTextWriterWriteFormatAttribute(w, BAD_CAST "viewBox", "%d %d %d %d", minx, miny, width,
                                        height) < 0 ||
      xmlTextWriterWriteAttribute(w, BAD_CAST "xmlns", BAD_CAST "http://www.w3.org/2000/svg") < 0 ||
      xmlTextWriterWriteAttribute(w, BAD_CAST "version", BAD_CAST "1.1") < 0 ||
      xmlTextWriterWriteElement(w, BAD_CAST "title", BAD_CAST "OpenSCAD Model") < 0 ||
      !append_svg(geom, w, options) || xmlTextWriterEndDocument(w) < 0) {
    output.setstate(std::ios::badbit);
  }
}
