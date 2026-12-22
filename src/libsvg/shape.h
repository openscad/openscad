/*
 * The MIT License
 *
 * Copyright (c) 2016-2018, Torsten Paul <torsten.paul@gmx.de>,
 *                          Marius Kintel <marius@kintel.net>
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */
#pragma once

#include <Eigen/Core>
#include <Eigen/Geometry>
#include <atomic>
#include <boost/optional.hpp>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "clipper2/clipper.h"

namespace libsvg {
class shape;
class svgpage;
}  // namespace libsvg

// ccox - I don't like putting this here, but the svg library code did not plan ahead for app
// customization. And this is one of the few sensible places to put it without adding new header files.
struct fnContext {
  explicit fnContext(std::function<std::optional<int>(double, double)> getCircularSegmentCount_fn)
    : getCircularSegmentCount(std::move(getCircularSegmentCount_fn))
  {
  }
  bool match(bool val)
  {
    if (val) matches++;
    return val;
  }
  bool has_matches() { return matches.load() > 0; }

  std::function<bool(const libsvg::shape *)> selector;
  std::function<std::optional<int>(double, double)> getCircularSegmentCount;
  // Returns the size of one user unit of the given (root) page in OpenSCAD units.
  std::function<double(const libsvg::svgpage&)> page_unit_scale;
  // Size of one user unit of the root page in OpenSCAD units, set when the root <svg> is parsed.
  double unit_scale{1.0};
  // Use the fixed segment counts of OpenSCAD 2021.01 (used when $fn/$fa/$fs are all at
  // their defaults, so existing designs keep their geometry).
  bool legacy_segments{false};

private:
  std::atomic<int> matches{0};
};

namespace libsvg {

using path_t = std::vector<Eigen::Vector3d>;
using path_list_t = std::vector<path_t>;
using attr_map_t = std::map<std::string, std::string>;

class shape
{
private:
  shape *parent{nullptr};
  std::vector<shape *> children;

protected:
  boost::optional<std::string> id;
  boost::optional<std::string> layer;
  double x{0};
  double y{0};
  path_list_t path_list;
  std::string transform;
  std::string stroke_width;
  std::string stroke_linecap;
  std::string stroke_linejoin;
  std::string fill_rule;
  // SVG defaults to nonzero, but we don't read <style> elements, so we can't tell a missing
  // fill-rule from one set there.
  Clipper2Lib::FillRule resolved_fill_rule{Clipper2Lib::FillRule::EvenOdd};
  std::string style;
  bool excluded{false};
  bool selected{false};

  [[nodiscard]] double get_stroke_width() const;
  [[nodiscard]] Clipper2Lib::EndType get_stroke_linecap() const;
  [[nodiscard]] Clipper2Lib::JoinType get_stroke_linejoin() const;
  [[nodiscard]] const std::string get_style(const std::string& name) const;
  void draw_ellipse(path_t& path, double x, double y, double rx, double ry, void *context);
  void offset_path(path_list_t& path_list, path_t& path, double stroke_width,
                   Clipper2Lib::EndType stroke_linecap);
  void collect_transform_matrices(std::vector<Eigen::Matrix3d>& matrices, shape *s);
  [[nodiscard]] double get_output_scale(const fnContext *ctx);

public:
  shape() = default;
  virtual ~shape() = default;

  [[nodiscard]] virtual shape *get_parent() const { return parent; }
  virtual void set_parent(shape *s) { parent = s; }
  virtual void add_child(shape *s)
  {
    children.push_back(s);
    s->set_parent(this);
  }
  [[nodiscard]] virtual const std::vector<shape *>& get_children() const { return children; }

  [[nodiscard]] virtual bool has_id() const { return id.is_initialized(); }
  [[nodiscard]] virtual const std::string& get_id() const { return id.get(); }
  [[nodiscard]] virtual const std::string get_id_or_default(const std::string& def = "") const
  {
    return id.get_value_or(def);
  }
  [[nodiscard]] virtual bool has_layer() const { return layer.is_initialized(); }
  [[nodiscard]] virtual const std::string& get_layer() const { return layer.get(); }
  [[nodiscard]] virtual double get_x() const { return x; }
  [[nodiscard]] virtual double get_y() const { return y; }

  [[nodiscard]] virtual const path_list_t& get_path_list() const { return path_list; }

  // The fill-rule set on this shape or inherited from its ancestors. The ancestors may not
  // outlive the parsing, so this is looked up once, by resolve_fill_rule().
  [[nodiscard]] Clipper2Lib::FillRule get_fill_rule() const { return resolved_fill_rule; }
  void resolve_fill_rule();

  [[nodiscard]] virtual bool is_excluded() const;
  [[nodiscard]] virtual bool is_container() const { return false; }

  virtual void apply_transform();

  [[nodiscard]] virtual const std::string& get_name() const = 0;
  virtual void set_attrs(attr_map_t& attrs, void *context);
  [[nodiscard]] virtual const std::string dump() const { return ""; }

  static shape *create_from_name(const char *name);

  [[nodiscard]] virtual shape *clone() const = 0;
  std::vector<std::shared_ptr<shape>> clone_children();

private:
  friend std::ostream& operator<<(std::ostream& os, const shape& s);
};

}  // namespace libsvg
