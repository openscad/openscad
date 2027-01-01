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

#include "io/DxfData.h"

#include <algorithm>
#include <boost/algorithm/string.hpp>
#include <boost/lexical_cast.hpp>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/CurveDiscretizer.h"
#include "core/Value.h"
#include "geometry/Grid.h"
#include "geometry/Polygon2d.h"
#include "geometry/linalg.h"
#include "io/fileutils.h"
#include "utils/calc.h"
#include "utils/degree_trig.h"
#include "utils/printutils.h"

namespace fs = std::filesystem;

/*! \class DxfData

   The DxfData class fulfils multiple tasks, partially for historical reasons.
   FIXME: It's a bit messy and is a prime target for refactoring.

   1) Read DXF file from disk
   2) Store contents of DXF files as points, paths and dims
   3) Store 2D polygons, both from the polygon() module and from 2D CSG operations.
     Used for tessellation into triangles
   4) Store 2D polygons before exporting to DXF


 */

struct Line {
  int idx[2] = {-1, -1};  // indices into DxfData::points
  bool disabled{false};
  Line() = default;
  Line(int i1, int i2) : idx{i1, i2} {}
};

namespace {

// A vertex of a polyline. The bulge is the tangent of a quarter of the angle of the arc to the
// next vertex: 0 for a line, 1 for a half circle, and negative for a clockwise arc.
struct PolylineVertex {
  double x, y;
  double bulge{0.0};
};

// Appends the points of a polyline segment, except for its start point.
void add_polyline_segment(const CurveDiscretizer& discretizer, const PolylineVertex& from,
                          const PolylineVertex& to, std::vector<Vector2d>& points)
{
  const double dx = to.x - from.x;
  const double dy = to.y - from.y;
  const double bulge = from.bulge;
  if (std::isfinite(bulge) && std::fabs(bulge) > 1e-9) {
    const double k = (1.0 - bulge * bulge) / (4.0 * bulge);
    const Vector2d center((from.x + to.x) / 2 - dy * k, (from.y + to.y) / 2 + dx * k);
    const double rx = from.x - center[0];
    const double ry = from.y - center[1];
    const double angle = 4.0 * std::atan(bulge) * M_RAD2DEG;
    // Files store a limited number of digits. Don't add a segment because of 90.00001 degrees.
    const double rounded_angle = std::round(angle * 1e4) / 1e4;
    const int n = discretizer.getCircularSegmentCount(std::hypot(rx, ry), rounded_angle).value_or(1);
    for (int i = 1; i < n; ++i) {
      const double a = angle * i / n;
      points.emplace_back(center[0] + cos_degrees(a) * rx - sin_degrees(a) * ry,
                          center[1] + sin_degrees(a) * rx + cos_degrees(a) * ry);
    }
  }
  points.emplace_back(to.x, to.y);
}

// Returns the points of a polyline, with its arcs converted to lines.
std::vector<Vector2d> polyline_points(const CurveDiscretizer& discretizer,
                                      const std::vector<PolylineVertex>& vertices, bool closed)
{
  std::vector<Vector2d> points;
  if (vertices.empty()) return points;
  points.emplace_back(vertices.front().x, vertices.front().y);
  for (std::size_t i = 1; i < vertices.size(); ++i) {
    add_polyline_segment(discretizer, vertices[i - 1], vertices[i], points);
  }
  if (closed) add_polyline_segment(discretizer, vertices.back(), vertices.front(), points);
  return points;
}

}  // namespace

/*!
   Reads a layer from the given file, or all layers if layername.empty()
 */
DxfData::DxfData(CurveDiscretizer discretizer, const std::string& filename, const std::string& layername,
                 double xorigin, double yorigin, double scale)
{
  std::ifstream stream(std::filesystem::u8path(filename));
  if (!stream.good()) {
    LOG(message_group::Warning, "Can't open DXF file '%1$s'.", filename);
    return;
  }

  Grid2d<std::vector<int>> grid(GRID_COARSE);
  std::vector<Line> lines;                                       // Global lines
  std::unordered_map<std::string, std::vector<Line>> blockdata;  // Lines in blocks
  std::unordered_map<std::string, Vector2d> blockbase;           // Base points of blocks

  auto in_entities_section = false;
  auto in_blocks_section = false;
  std::string current_block;

#define ADD_LINE(_x1, _y1, _x2, _y2)                                                                  \
  do {                                                                                                \
    double _p1x = (_x1), _p1y = (_y1), _p2x = (_x2), _p2y = (_y2);                                    \
    if (!in_entities_section && !in_blocks_section) break;                                            \
    if (in_entities_section && !(layername.empty() || layername == layer)) break;                     \
    /* e.g. "nan" coordinates, or an ELLIPSE without a major axis */                                  \
    if (!std::isfinite(_p1x) || !std::isfinite(_p1y) || !std::isfinite(_p2x) || !std::isfinite(_p2y)) \
      break;                                                                                          \
    grid.align(_p1x, _p1y);                                                                           \
    grid.align(_p2x, _p2y);                                                                           \
    grid.data(_p1x, _p1y).push_back(lines.size());                                                    \
    grid.data(_p2x, _p2y).push_back(lines.size());                                                    \
    if (in_entities_section) lines.emplace_back(addPoint(_p1x, _p1y), addPoint(_p2x, _p2y));          \
    if (in_blocks_section && !current_block.empty())                                                  \
      blockdata[current_block].emplace_back(addPoint(_p1x, _p1y), addPoint(_p2x, _p2y));              \
  } while (0)

  std::string mode, layer, name, iddata;
  int dimtype = 0;
  double coords[7][2];  // Used by DIMENSION entities
  std::vector<double> xverts;
  std::vector<double> yverts;
  double radius = 0;
  double arc_start_angle = 0, arc_stop_angle = 0;
  double ellipse_start_angle = 0, ellipse_stop_angle = 0;
  std::vector<double> bulges;  // LWPOLYLINE, VERTEX

  // A POLYLINE is followed by a VERTEX entity for each of its vertices
  std::vector<PolylineVertex> polyline;
  std::string polyline_layer;
  bool polyline_closed = false;
  bool polyline_supported = false;

  for (auto& coord : coords) {
    for (double& j : coord) {
      j = 0;
    }
  }

  using EntityList = std::unordered_map<std::string, int>;
  EntityList unsupported_entities_list;

  //
  // Parse DXF file. Will populate this->points, this->dims, lines and blockdata
  //
  while (!stream.eof()) {
    std::string id_str, data;
    std::getline(stream, id_str);
    boost::trim(id_str);
    std::getline(stream, data);
    boost::trim(data);

    int id;
    try {
      id = boost::lexical_cast<int>(id_str);
    } catch (const boost::bad_lexical_cast& blc) {
      if (!stream.eof()) {
        LOG(message_group::Warning, "Illegal ID '%1$s' in `%2$s'", id_str, filename);
      }
      break;
    }
    try {
      if (id >= 10 && id <= 16) {
        if (in_blocks_section) {
          coords[id - 10][0] = boost::lexical_cast<double>(data);
        } else if (id == 11 || id == 12 || id == 16) {
          coords[id - 10][0] = boost::lexical_cast<double>(data) * scale;
        } else {
          coords[id - 10][0] = (boost::lexical_cast<double>(data) - xorigin) * scale;
        }
      }

      if (id >= 20 && id <= 26) {
        if (in_blocks_section) {
          coords[id - 20][1] = boost::lexical_cast<double>(data);
        } else if (id == 21 || id == 22 || id == 26) {
          coords[id - 20][1] = boost::lexical_cast<double>(data) * scale;
        } else {
          coords[id - 20][1] = (boost::lexical_cast<double>(data) - yorigin) * scale;
        }
      }

      switch (id) {
      case 0:
        if (mode == "SECTION") {
          in_entities_section = iddata == "ENTITIES";
          in_blocks_section = iddata == "BLOCKS";
        } else if (mode == "LINE") {
          ADD_LINE(xverts.at(0), yverts.at(0), xverts.at(1), yverts.at(1));
        } else if (mode == "LWPOLYLINE") {
          // Get maximum to enforce managed exception if xverts.size() != yverts.size()
          const size_t numverts = std::max(xverts.size(), yverts.size());
          bulges.resize(numverts, 0.0);
          std::vector<PolylineVertex> vertices;
          for (size_t i = 0; i < numverts; ++i) {
            vertices.push_back({xverts.at(i), yverts.at(i), bulges[i]});
          }
          // polyline flag is stored in 'dimtype'
          const auto pts = polyline_points(discretizer, vertices, dimtype & 0x01);
          for (size_t i = 1; i < pts.size(); ++i) {
            ADD_LINE(pts[i - 1][0], pts[i - 1][1], pts[i][0], pts[i][1]);
          }
        } else if (mode == "POLYLINE" || mode == "VERTEX") {
          // The flags of both are stored in 'dimtype'
          if (mode == "POLYLINE") {
            polyline.clear();
            polyline_layer = layer;
            polyline_closed = dimtype & 0x01;
            // 0x10: polygon mesh, 0x40: polyface mesh
            polyline_supported = !(dimtype & (0x10 | 0x40));
            if (!polyline_supported &&
                (in_blocks_section ||
                 (in_entities_section && (layername.empty() || layername == layer)))) {
              unsupported_entities_list[mode]++;
            }
          } else if (polyline_supported && !(dimtype & 0x10)) {  // 0x10: spline control point
            polyline.push_back({xverts.at(0), yverts.at(0), bulges.empty() ? 0.0 : bulges[0]});
          }
          if (data != "VERTEX") {
            layer = polyline_layer;
            const auto pts = polyline_points(discretizer, polyline, polyline_closed);
            for (size_t i = 1; i < pts.size(); ++i) {
              ADD_LINE(pts[i - 1][0], pts[i - 1][1], pts[i][0], pts[i][1]);
            }
            polyline.clear();
          }
        } else if (mode == "CIRCLE") {
          const int n = discretizer.getCircularSegmentCount(radius).value_or(3);
          Vector2d center(xverts.at(0), yverts.at(0));
          for (int i = 0; i < n; ++i) {
            const double a1 = (360.0 * i) / n;
            const double a2 = (360.0 * (i + 1)) / n;
            ADD_LINE(cos_degrees(a1) * radius + center[0], sin_degrees(a1) * radius + center[1],
                     cos_degrees(a2) * radius + center[0], sin_degrees(a2) * radius + center[1]);
          }
        } else if (mode == "ARC") {
          Vector2d center(xverts.at(0), yverts.at(0));
          while (arc_start_angle > arc_stop_angle) {
            arc_stop_angle += 360.0;
          }
          const double arc_angle = arc_stop_angle - arc_start_angle;
          const int n = discretizer.getCircularSegmentCount(radius, arc_angle).value_or(1);
          for (int i = 0; i < n; ++i) {
            const double a1 = arc_start_angle + arc_angle * i / n;
            const double a2 = arc_start_angle + arc_angle * (i + 1) / n;
            ADD_LINE(cos_degrees(a1) * radius + center[0], sin_degrees(a1) * radius + center[1],
                     cos_degrees(a2) * radius + center[0], sin_degrees(a2) * radius + center[1]);
          }
        } else if (mode == "ELLIPSE") {
          // Commented code is meant as documentation of vector math
          while (ellipse_start_angle > ellipse_stop_angle) ellipse_stop_angle += 2 * M_PI;
          //				Vector2d center(xverts[0], yverts[0]);
          Vector2d center(xverts.at(0), yverts.at(0));
          //				Vector2d ce(xverts[1], yverts[1]);
          Vector2d ce(xverts.at(1), yverts.at(1));
          //				double r_major = ce.length();
          const double r_major = sqrt(ce[0] * ce[0] + ce[1] * ce[1]);
          //				double rot_angle = ce.angle();
          double rot_angle;
          {
            //					double dot = ce.dot(Vector2d(1.0, 0.0));
            const double dot = ce[0];
            double cosval = dot / r_major;
            if (cosval > 1.0) cosval = 1.0;
            if (cosval < -1.0) cosval = -1.0;
            rot_angle = acos(cosval);
            if (ce[1] < 0.0) rot_angle = 2 * M_PI - rot_angle;
          }

          // the ratio stored in 'radius; due to the parser code not checking entity type
          const double r_minor = r_major * radius;
          const double sweep_angle = ellipse_stop_angle - ellipse_start_angle;
          const int n =
            discretizer.getCircularSegmentCount(r_major, sweep_angle / (2 * M_PI) * 360.0).value_or(1);
          //				Vector2d p1;
          Vector2d p1{0.0, 0.0};
          for (int i = 0; i <= n; ++i) {
            const double a = (ellipse_start_angle + sweep_angle * i / n);
            //					Vector2d p2(cos(a)*r_major, sin(a)*r_minor);
            Vector2d p2(cos(a) * r_major, sin(a) * r_minor);
            //					p2.rotate(rot_angle);
            Vector2d p2_rot(cos(rot_angle) * p2[0] - sin(rot_angle) * p2[1],
                            sin(rot_angle) * p2[0] + cos(rot_angle) * p2[1]);
            //					p2 += center;
            p2_rot[0] += center[0];
            p2_rot[1] += center[1];
            if (i > 0) {
              //            ADD_LINE(p1[0], p1[1], p2[0], p2[1]);
              ADD_LINE(p1[0], p1[1], p2_rot[0], p2_rot[1]);
            }
            //					p1 = p2;
            p1[0] = p2_rot[0];
            p1[1] = p2_rot[1];
          }
        } else if (mode == "INSERT") {
          // scale is stored in ellipse_start|stop_angle, rotation in arc_start_angle;
          // due to the parser code not checking entity type.
          // The block's base point is placed at the insertion point, so block coordinates
          // are taken relative to it before scaling and rotating.
          const auto base = blockbase.find(iddata);
          const double bx = base == blockbase.end() ? 0.0 : base->second[0];
          const double by = base == blockbase.end() ? 0.0 : base->second[1];
          const int n = blockdata[iddata].size();
          for (int i = 0; i < n; ++i) {
            const double a = arc_start_angle;
            const double lx1 = (this->points[blockdata[iddata][i].idx[0]][0] - bx) * ellipse_start_angle;
            const double ly1 = (this->points[blockdata[iddata][i].idx[0]][1] - by) * ellipse_stop_angle;
            const double lx2 = (this->points[blockdata[iddata][i].idx[1]][0] - bx) * ellipse_start_angle;
            const double ly2 = (this->points[blockdata[iddata][i].idx[1]][1] - by) * ellipse_stop_angle;
            const double px1 = (cos_degrees(a) * lx1 - sin_degrees(a) * ly1) * scale + xverts.at(0);
            const double py1 = (sin_degrees(a) * lx1 + cos_degrees(a) * ly1) * scale + yverts.at(0);
            const double px2 = (cos_degrees(a) * lx2 - sin_degrees(a) * ly2) * scale + xverts.at(0);
            const double py2 = (sin_degrees(a) * lx2 + cos_degrees(a) * ly2) * scale + yverts.at(0);
            ADD_LINE(px1, py1, px2, py2);
          }
        } else if (mode == "DIMENSION" && (layername.empty() || layername == layer)) {
          this->dims.emplace_back();
          this->dims.back().type = dimtype;
          for (int i = 0; i < 7; ++i) {
            for (int j = 0; j < 2; ++j) {
              this->dims.back().coords[i][j] = coords[i][j];
            }
          }
          this->dims.back().angle = arc_start_angle;
          this->dims.back().length = radius;
          this->dims.back().name = name;
        } else if (mode == "BLOCK") {
          current_block = iddata;
          // Base point (group codes 10/20), in block coordinates
          blockbase[iddata] =
            Vector2d(xverts.empty() ? 0.0 : xverts.front(), yverts.empty() ? 0.0 : yverts.front());
        } else if (mode == "ENDBLK") {
          current_block.erase();
        } else if (mode == "ENDSEC" || mode == "SEQEND") {
        } else if (in_blocks_section ||
                   (in_entities_section && (layername.empty() || layername == layer))) {
          unsupported_entities_list[mode]++;
        }
        mode = data;
        layer.erase();
        name.erase();
        iddata.erase();
        dimtype = 0;
        for (auto& coord : coords) {
          for (double& j : coord) {
            j = 0;
          }
        }
        xverts.clear();
        yverts.clear();
        bulges.clear();
        radius = arc_start_angle = arc_stop_angle = 0;
        ellipse_start_angle = ellipse_stop_angle = 0;
        if (mode == "INSERT") {
          ellipse_start_angle = ellipse_stop_angle = 1.0;  // scale
        }
        break;
      case 1:  name = data; break;
      case 2:  iddata = data; break;
      case 8:  layer = data; break;
      case 10: [[fallthrough]];
      case 11:
        if (in_blocks_section) {
          xverts.push_back((boost::lexical_cast<double>(data)));
        } else if (id == 11 && mode == "ELLIPSE") {
          // End point of the major axis, relative to the center
          xverts.push_back(boost::lexical_cast<double>(data) * scale);
        } else {
          xverts.push_back((boost::lexical_cast<double>(data) - xorigin) * scale);
        }
        break;
      case 20: [[fallthrough]];
      case 21:
        if (in_blocks_section) {
          yverts.push_back((boost::lexical_cast<double>(data)));
        } else if (id == 21 && mode == "ELLIPSE") {
          // End point of the major axis, relative to the center
          yverts.push_back(boost::lexical_cast<double>(data) * scale);
        } else {
          yverts.push_back((boost::lexical_cast<double>(data) - yorigin) * scale);
        }
        break;
      case 40:
        // CIRCLE, ARC: radius
        // ELLIPSE: minor to major ratio, not a length, so it isn't scaled
        // DIMENSION (radial, diameter): Leader length
        radius = boost::lexical_cast<double>(data);
        if (!in_blocks_section && mode != "ELLIPSE") radius *= scale;
        break;
      case 41:
        // ELLIPSE: start_angle
        // INSERT: X scale
        ellipse_start_angle = boost::lexical_cast<double>(data);
        break;
      case 50:
        // ARC: start_angle
        // INSERT: rot angle
        // DIMENSION: linear and rotated: angle
        arc_start_angle = boost::lexical_cast<double>(data);
        break;
      case 42:
        // ELLIPSE: stop_angle
        // INSERT: Y scale
        // LWPOLYLINE, VERTEX: bulge of the vertex before it, or of the VERTEX itself
        ellipse_stop_angle = boost::lexical_cast<double>(data);
        if (mode == "VERTEX") {
          bulges.assign(1, ellipse_stop_angle);
        } else if (mode == "LWPOLYLINE" && !xverts.empty()) {
          bulges.resize(xverts.size(), 0.0);
          bulges.back() = ellipse_stop_angle;
        }
        break;
      case 51:  // ARC
        arc_stop_angle = boost::lexical_cast<double>(data);
        break;
      case 70:
        // LWPOLYLINE, POLYLINE: polyline flag
        // VERTEX: vertex flag
        // DIMENSION: dimension type
        dimtype = boost::lexical_cast<int>(data);
        break;
      }
    } catch (boost::bad_lexical_cast& blc) {
      LOG(message_group::Warning, "Illegal value '%1$s'in `%2$s'", data, filename);
    } catch (const std::out_of_range& oor) {
      LOG(message_group::Warning, "Not enough input values for %1$s. in '%2$s'", data, filename);
    }
  }

  for (const auto& i : unsupported_entities_list) {
    if (layername.empty()) {
      LOG(message_group::Warning, "Unsupported DXF Entity '%1$s' (%2$x) in %3$s.", i.first, i.second,
          QuotedString(fs_uncomplete(filename, fs::current_path()).generic_string()));
    } else {
      LOG(message_group::Warning, "Unsupported DXF Entity '%1$s' (%2$x) in layer '%3$s' of %4$s",
          i.first, i.second, layername, fs_uncomplete(filename, fs::current_path()).generic_string());
    }
  }

  // Extract paths from parsed data

  using LineMap = std::map<int, int>;
  LineMap enabled_lines;
  for (size_t i = 0; i < lines.size(); ++i) {
    enabled_lines[i] = i;
  }

  // extract all open paths
  while (enabled_lines.size() > 0) {
    int current_line, current_point;

    for (const auto& l : enabled_lines) {
      const int idx = l.second;
      for (int j = 0; j < 2; ++j) {
        auto lv = grid.data(this->points[lines[idx].idx[j]][0], this->points[lines[idx].idx[j]][1]);
        for (const int k : lv) {
          if (k < 0 || static_cast<unsigned int>(k) >= lines.size()) {
            LOG(message_group::Warning, "Bad DXF line index in %1$s.",
                QuotedString(fs_uncomplete(filename, fs::current_path()).generic_string()));
            continue;
          }
          if (k == idx || lines[k].disabled) continue;
          goto next_open_path_j;
        }
        current_line = idx;
        current_point = j;
        goto create_open_path;
      next_open_path_j:;
      }
    }

    break;

  create_open_path:
    this->paths.emplace_back();
    Path *this_path = &this->paths.back();

    this_path->indices.push_back(lines[current_line].idx[current_point]);
    while (true) {
      this_path->indices.push_back(lines[current_line].idx[!current_point]);
      const auto& ref_point = this->points[lines[current_line].idx[!current_point]];
      lines[current_line].disabled = true;
      enabled_lines.erase(current_line);
      auto lv = grid.data(ref_point[0], ref_point[1]);
      for (const int k : lv) {
        if (k < 0 || static_cast<unsigned int>(k) >= lines.size()) {
          LOG(message_group::Warning, "Bad DXF line index in %1$s.",
              QuotedString(fs_uncomplete(filename, fs::current_path()).generic_string()));
          continue;
        }
        if (lines[k].disabled) continue;
        auto idk0 = lines[k].idx[0];  // make it easier to read and debug
        auto idk1 = lines[k].idx[1];
        if (grid.eq(ref_point[0], ref_point[1], this->points[idk0][0], this->points[idk0][1])) {
          current_line = k;
          current_point = 0;
          goto found_next_line_in_open_path;
        }
        if (grid.eq(ref_point[0], ref_point[1], this->points[idk1][0], this->points[idk1][1])) {
          current_line = k;
          current_point = 1;
          goto found_next_line_in_open_path;
        }
      }
      break;
    found_next_line_in_open_path:;
    }
  }

  // extract all closed paths
  while (enabled_lines.size() > 0) {
    int current_line = enabled_lines.begin()->second;
    int current_point = 0;

    this->paths.emplace_back();
    auto& this_path = this->paths.back();
    this_path.is_closed = true;

    this_path.indices.push_back(lines[current_line].idx[current_point]);
    while (true) {
      this_path.indices.push_back(lines[current_line].idx[!current_point]);
      const auto& ref_point = this->points[lines[current_line].idx[!current_point]];
      lines[current_line].disabled = true;
      enabled_lines.erase(current_line);
      auto lv = grid.data(ref_point[0], ref_point[1]);
      for (const int k : lv) {
        if (k < 0 || static_cast<unsigned int>(k) >= lines.size()) {
          LOG(message_group::Warning, "Bad DXF line index in %1$s.",
              QuotedString(fs_uncomplete(filename, fs::current_path()).generic_string()));
          continue;
        }
        if (lines[k].disabled) continue;
        auto idk0 = lines[k].idx[0];  // make it easier to read and debug
        auto idk1 = lines[k].idx[1];
        if (grid.eq(ref_point[0], ref_point[1], this->points[idk0][0], this->points[idk0][1])) {
          current_line = k;
          current_point = 0;
          goto found_next_line_in_closed_path;
        }
        if (grid.eq(ref_point[0], ref_point[1], this->points[idk1][0], this->points[idk1][1])) {
          current_line = k;
          current_point = 1;
          goto found_next_line_in_closed_path;
        }
      }
      break;
    found_next_line_in_closed_path:;
    }
  }

  fixup_path_direction();

#if 0
  printf("----- DXF Data -----\n");
  for (int i = 0; i < this->paths.size(); ++i) {
    printf("Path %d (%s):\n", i, this->paths[i].is_closed ? "closed" : "open");
    for (int j = 0; j < this->paths[i].vertices.size(); ++j)
      printf("  %f %f\n", (*this->paths[i].vertices[j])[0], (*this->paths[i].vertices[j])[1]);
  }
  printf("--------------------\n");
  fflush(stdout);
#endif
}

/*!
   Ensures that all paths have the same vertex ordering.
   FIXME: CW or CCW?
 */
void DxfData::fixup_path_direction()
{
  for (auto& path : this->paths) {
    if (!path.is_closed) break;
    path.is_inner = true;
    double min_x = this->points[path.indices[0]][0];
    size_t min_x_point = 0;
    for (size_t j = 1; j < path.indices.size(); ++j) {
      if (this->points[path.indices[j]][0] < min_x) {
        min_x = this->points[path.indices[j]][0];
        min_x_point = j;
      }
    }
    // rotate points if the path is in non-standard rotation
    const size_t b = min_x_point;
    const size_t a = b == 0 ? path.indices.size() - 2 : b - 1;
    const size_t c = b == path.indices.size() - 1 ? 1 : b + 1;
    const double ax = this->points[path.indices[a]][0] - this->points[path.indices[b]][0];
    const double ay = this->points[path.indices[a]][1] - this->points[path.indices[b]][1];
    const double cx = this->points[path.indices[c]][0] - this->points[path.indices[b]][0];
    const double cy = this->points[path.indices[c]][1] - this->points[path.indices[b]][1];
#if 0
    printf("Rotate check:\n");
    printf("  a/b/c indices = %d %d %d\n", a, b, c);
    printf("  b->a vector = %f %f (%f)\n", ax, ay, atan2(ax, ay));
    printf("  b->c vector = %f %f (%f)\n", cx, cy, atan2(cx, cy));
#endif
    // FIXME: atan2() usually takes y,x. This variant probably makes the path clockwise..
    if (atan2(ax, ay) < atan2(cx, cy)) {
      std::reverse(path.indices.begin(), path.indices.end());
    }
  }
}

/*!
   Adds a vertex and returns the index into DxfData::points
 */
int DxfData::addPoint(double x, double y)
{
  this->points.emplace_back(x, y);
  return this->points.size() - 1;
}

std::string DxfData::dump() const
{
  std::ostringstream out;
  out << "DxfData" << "\n num points: " << points.size() << "\n num paths: " << paths.size()
      << "\n num dims: " << dims.size() << "\n points: ";
  for (const auto& point : points) {
    out << "\n  x y: " << point.transpose();
  }
  out << "\n paths: ";
  for (size_t i = 0; i < paths.size(); ++i) {
    out << "\n  path:" << i << "\n  is_closed: " << paths[i].is_closed
        << "\n  is_inner: " << paths[i].is_inner;
    DxfData::Path path = paths[i];
    for (size_t j = 0; j < path.indices.size(); ++j) {
      out << "\n  index[" << j << "]==" << path.indices[j];
    }
  }
  out << "\nDxfData end";
  return out.str();
}

/*
    May return an empty polygon, but will not return nullptr
 */
std::unique_ptr<Polygon2d> DxfData::toPolygon2d() const
{
  auto poly = std::make_unique<Polygon2d>();
  for (const auto& path : this->paths) {
    Outline2d outline;
    size_t endidx = path.indices.size();
    // We don't support open paths; closing them to be compatible with existing behavior
    if (!path.is_closed) endidx++;
    for (size_t j = 1; j < endidx; ++j) {
      outline.vertices.push_back(this->points[path.indices[path.indices.size() - j]]);
    }
    poly->addOutline(outline);
  }
  return poly;
}
