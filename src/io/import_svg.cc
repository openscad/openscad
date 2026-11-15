/*
 *  OpenSCAD (www.openscad.org)
 *  Copyright (C) 2009-2019 Clifford Wolf <clifford@clifford.at> and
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
#include "io/import.h"

#include <clipper2/clipper.h>

#include <Eigen/Core>
#include <Eigen/Geometry>
#include <algorithm>
#include <cmath>
#include <exception>
#include <memory>
#include <string>
#include <vector>

#include "core/AST.h"
#include "core/CurveDiscretizer.h"
#include "geometry/ClipperUtils.h"
#include "geometry/Polygon2d.h"
#include "libsvg/libsvg.h"
#include "libsvg/shape.h"
#include "libsvg/svgpage.h"
#include "libsvg/util.h"
#include "utils/printutils.h"

namespace {

constexpr double INCH_TO_MM = 25.4;

double to_mm(const libsvg::length_t& length, const double viewbox, const bool viewbox_valid,
             const double dpi)
{
  switch (length.unit) {
  case libsvg::unit_t::NONE: return INCH_TO_MM * length.number / dpi;
  case libsvg::unit_t::PX:   return INCH_TO_MM * length.number / 96.0;
  case libsvg::unit_t::PT:   return INCH_TO_MM * length.number / 72.0;
  case libsvg::unit_t::PC:   return INCH_TO_MM * length.number / 6.0;
  case libsvg::unit_t::IN:   return INCH_TO_MM * length.number;
  case libsvg::unit_t::CM:   return 10 * length.number;
  case libsvg::unit_t::MM:   return length.number;
  case libsvg::unit_t::PERCENT:
    return viewbox_valid ? INCH_TO_MM * length.number / 100.0 * viewbox / dpi : 0.0;
  case libsvg::unit_t::UNDEFINED:
    // If no width/height given, but viewbox is set, then rely on
    // the DPI value (e.g. Adobe Illustrator does that in older
    // versions)
    return viewbox_valid ? INCH_TO_MM * viewbox / dpi : 0.0;
  default: return viewbox_valid ? viewbox : 0.0;
  }
}

double calc_alignment(const libsvg::align_t alignment, double page_mm, double scale, double viewbox)
{
  switch (alignment) {
  case libsvg::align_t::MID: return page_mm / 2.0 - scale * viewbox / 2.0;
  case libsvg::align_t::MAX: return page_mm - scale * viewbox;
  default:                   return 0.0;
  }
}

struct PageMapping {
  double width_mm = 0.0;
  double height_mm = 0.0;
  Eigen::Vector2d scale{1.0, 1.0};
  Eigen::Vector2d align{0.0, 0.0};
  Eigen::Vector2d viewbox{0.0, 0.0};
};

// Maps SVG user units of the given page to OpenSCAD units.
PageMapping page_mapping(const libsvg::svgpage& page, const double dpi)
{
  PageMapping m;
  const auto w = page.get_width();
  const auto h = page.get_height();
  const auto alignment = page.get_alignment();

  const bool viewbox_valid = page.get_viewbox().is_valid;
  m.width_mm = to_mm(w, page.get_viewbox().width, viewbox_valid, dpi);
  m.height_mm = to_mm(h, page.get_viewbox().height, viewbox_valid, dpi);

  if (viewbox_valid) {
    const double px = w.unit == libsvg::unit_t::PERCENT ? w.number / 100.0 : 1.0;
    const double py = h.unit == libsvg::unit_t::PERCENT ? h.number / 100.0 : 1.0;
    m.viewbox << px * page.get_viewbox().x, py * page.get_viewbox().y;

    m.scale << m.width_mm / page.get_viewbox().width, m.height_mm / page.get_viewbox().height;

    if (alignment.x != libsvg::align_t::NONE) {
      double scaling;
      if (alignment.meet) {
        // preserve aspect ratio and fit into viewport, so
        // select the smaller of the 2 scale factors
        scaling = m.scale.x() < m.scale.y() ? m.scale.x() : m.scale.y();
      } else {
        // preserve aspect ratio and fill viewport, so select
        // the bigger of the 2 scale factors
        scaling = m.scale.x() > m.scale.y() ? m.scale.x() : m.scale.y();
      }
      m.scale = Eigen::Vector2d{scaling, scaling};

      m.align << calc_alignment(alignment.x, m.width_mm, m.scale.x(), page.get_viewbox().width),
        calc_alignment(alignment.y, m.height_mm, m.scale.y(), page.get_viewbox().height);
    }
  }
  return m;
}

}  // namespace

std::unique_ptr<Polygon2d> import_svg(CurveDiscretizer discretizer, const fs::path& filename,
                                      const boost::optional<std::string>& id,
                                      const boost::optional<std::string>& layer, const double dpi,
                                      const bool center, const Location& loc)
{
  try {
    fnContext scadContext(
      [&discretizer](double r, double angle) { return discretizer.getCircularSegmentCount(r, angle); });
    scadContext.legacy_segments = discretizer.isDefault();
    // Curves are tessellated while parsing, in SVG user units. Tell the parser how big a user
    // unit is in the imported geometry, so that $fn/$fa/$fs see the same radius as circle().
    scadContext.page_unit_scale = [dpi](const libsvg::svgpage& page) {
      const auto m = page_mapping(page, dpi);
      return std::max(std::fabs(m.scale.x()), std::fabs(m.scale.y()));
    };
    if (id) {
      scadContext.selector = [&scadContext, id, layer](const libsvg::shape *s) {
        bool layer_match = true;
        if (layer) {
          layer_match = false;
          for (const libsvg::shape *shape = s; shape->get_parent() != nullptr;
               shape = shape->get_parent()) {
            if (shape->has_layer() && shape->get_layer() == layer.get()) {
              layer_match = true;
              break;
            }
          }
        }
        return scadContext.match(layer_match && s->has_id() && s->get_id() == id.get());
      };
    } else if (layer) {
      scadContext.selector = [&scadContext, layer](const libsvg::shape *s) {
        return scadContext.match(s->has_layer() && s->get_layer() == layer.get());
      };
    } else {
      // no selection means selecting the root
      scadContext.selector = [&scadContext](const libsvg::shape *s) {
        return scadContext.match(s->get_parent() == nullptr);
      };
    }

    std::string match_args;
    if (id) {
      match_args += "id = \"" + id.get() + "\"";
    }
    if (layer) {
      if (id) match_args += ", ";
      match_args += "layer = \"" + layer.get() + "\"";
    }

    const auto shapes = libsvg::libsvg_read_file(filename.u8string().c_str(), (void *)&scadContext);
    if (!match_args.empty() && !scadContext.has_matches()) {
      LOG(message_group::Warning, loc, "", "importing %1$s, import() filter %2$s did not match anything",
          quotePath(filename), match_args);
    }

    double width_mm = 0.0;
    double height_mm = 0.0;

    Eigen::AlignedBox<double, 2> bbox{2};

    Eigen::Vector2d scale{1.0, 1.0};
    Eigen::Vector2d align{0.0, 0.0};
    Eigen::Vector2d viewbox{0.0, 0.0};

    // Maps an SVG point to OpenSCAD coordinates, before the final translation.
    // The bounding box must use the same mapping as the output, otherwise
    // center = true is off by the viewBox origin.
    const auto map_point = [&scale, &viewbox](const Eigen::Vector3d& v) {
      return Eigen::Vector2d{scale.x() * (v.x() - viewbox.x()), scale.y() * (-viewbox.y() - v.y())};
    };

    for (const auto& shape_ptr : *shapes) {
      const auto page = dynamic_cast<libsvg::svgpage *>(shape_ptr.get());
      if (page) {
        const auto m = page_mapping(*page, dpi);
        width_mm = m.width_mm;
        height_mm = m.height_mm;
        scale = m.scale;
        align = m.align;
        viewbox = m.viewbox;
      }

      if (!shape_ptr->is_excluded()) {
        const auto& s = *shape_ptr;
        for (const auto& p : s.get_path_list()) {
          for (const auto& v : p) {
            bbox.extend(map_point(v));
          }
        }
      }
    }
    const Eigen::Vector2d offset =
      center ? Eigen::Vector2d(-bbox.center()) : Eigen::Vector2d(align.x(), height_mm - align.y());

    std::vector<std::shared_ptr<const Polygon2d>> polygons;
    for (const auto& shape_ptr : *shapes) {
      if (!shape_ptr->is_excluded()) {
        auto poly = std::make_shared<Polygon2d>();
        const auto& s = *shape_ptr;
        for (const auto& p : s.get_path_list()) {
          Outline2d outline;
          for (const auto& v : p) {
            outline.vertices.emplace_back(map_point(v) + offset);
            outline.positive = true;
          }
          poly->addOutline(outline);
        }
        if (!poly->isEmpty()) polygons.push_back(poly);
      }
    }
    libsvg_free(shapes);
    return ClipperUtils::apply(polygons, Clipper2Lib::ClipType::Union);
  } catch (const std::exception& e) {
    LOG(message_group::Error, "%1$s, import() at line %2$d", e.what(), loc.firstLine());
    return std::make_unique<Polygon2d>();
  }
}
