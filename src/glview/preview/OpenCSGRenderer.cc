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

#include "glview/preview/OpenCSGRenderer.h"
#include "glview/Renderer.h"
#include "glview/ShaderUtils.h"
#include "glview/VertexState.h"
#include "geometry/linalg.h"
#include "glview/system-gl.h"

#include "Feature.h"
#include <cassert>
#include <memory>
#include <memory.h>
#include <cstddef>
#include <utility>
#include <vector>
#include <list>
#include <algorithm>

#ifdef ENABLE_OPENCSG

struct OpenCSGVBOCacheKey {
  struct Item {
    std::shared_ptr<const PolySet> polyset;
    //! Baked into the buffers as the object's selection id, and changed by edits that leave the
    //! geometry alone.
    int index;
    double matrix[16];
    float color[4];
    bool is_intersection;
  };
  std::vector<Item> items;
  bool highlight_mode;
  bool background_mode;
  const ShaderUtils::ShaderInfo *shaderinfo;
  const ColorScheme *colorscheme;

  bool operator==(const OpenCSGVBOCacheKey& o) const
  {
    if (highlight_mode != o.highlight_mode || background_mode != o.background_mode ||
        shaderinfo != o.shaderinfo || colorscheme != o.colorscheme || items.size() != o.items.size()) {
      return false;
    }
    for (size_t i = 0; i < items.size(); ++i) {
      const auto& a = items[i];
      const auto& b = o.items[i];
      if (a.polyset != b.polyset || a.index != b.index || a.is_intersection != b.is_intersection ||
          a.color[0] != b.color[0] || a.color[1] != b.color[1] || a.color[2] != b.color[2] ||
          a.color[3] != b.color[3]) {
        return false;
      }
      for (int j = 0; j < 16; ++j) {
        if (a.matrix[j] != b.matrix[j]) return false;
      }
    }
    return true;
  }
};

//! Vertex buffers for OpenCSG products, reusable while their inputs are unchanged. The buffers belong
//! to one GL context, so each view owns a cache and destroys it with that context current.
class OpenCSGVBOCache
{
public:
  struct CacheEntry {
    OpenCSGVBOCacheKey key;
    std::shared_ptr<OpenCSGVBOProduct> product;
  };

  std::shared_ptr<OpenCSGVBOProduct> get(const OpenCSGVBOCacheKey& key)
  {
    for (auto it = cache_.begin(); it != cache_.end(); ++it) {
      if (it->key == key) {
        cache_.splice(cache_.begin(), cache_, it);
        return it->product;
      }
    }
    return nullptr;
  }

  void put(const OpenCSGVBOCacheKey& key, std::shared_ptr<OpenCSGVBOProduct> product)
  {
    for (auto it = cache_.begin(); it != cache_.end(); ++it) {
      if (it->key == key) {
        cache_.erase(it);
        break;
      }
    }
    cache_.push_front({key, std::move(product)});
    while (cache_.size() > capacity_) {
      cache_.pop_back();
    }
  }

  //! Holds at least `products` entries from now on. A preview with more products than the
  //! capacity evicts its own entries while it is being built, so the next preview of the same model
  //! misses on every one of them -- a repeat preview of 150 products rebuilt all 150 under a fixed
  //! 100.
  // ponytail: grows to the largest preview seen and never shrinks; bound it by memory if very large
  // models make that matter.
  void reserve(size_t products) { capacity_ = std::max(capacity_, products); }

private:
  std::list<CacheEntry> cache_;
  size_t capacity_ = 100;
};

namespace {

class OpenCSGVBOPrim : public OpenCSG::Primitive
{
public:
  OpenCSGVBOPrim(OpenCSG::Operation operation, unsigned int convexity,
                 std::unique_ptr<VertexState> vertex_state)
    : OpenCSG::Primitive(operation, convexity), vertex_state(std::move(vertex_state))
  {
  }
  void render() override
  {
    if (vertex_state != nullptr) {
      vertex_state->draw();
    } else {
      if (OpenSCAD::debug != "") PRINTD("OpenCSGVBOPrim vertex_state was null");
    }
  }

private:
  const std::unique_ptr<VertexState> vertex_state;
};

// Primitive for drawing using OpenCSG
// Makes a copy of the given VertexState enabling just unlit/uncolored vertex
// rendering
std::unique_ptr<OpenCSGVBOPrim> createVBOPrimitive(
  const std::shared_ptr<OpenCSGVertexState>& vertex_state, const OpenCSG::Operation operation,
  const unsigned int convexity)
{
  std::unique_ptr<VertexState> opencsg_vs = std::make_unique<VertexState>(
    vertex_state->drawMode(), vertex_state->drawSize(), vertex_state->drawType(),
    vertex_state->drawOffset(), vertex_state->elementOffset(), vertex_state->verticesVBO(),
    vertex_state->elementsVBO());
  // First two glBegin entries are the vertex position calls
  opencsg_vs->glBegin().insert(opencsg_vs->glBegin().begin(), vertex_state->glBegin().begin(),
                               vertex_state->glBegin().begin() + 2);
  // First glEnd entry is the disable vertex position call
  opencsg_vs->glEnd().insert(opencsg_vs->glEnd().begin(), vertex_state->glEnd().begin(),
                             vertex_state->glEnd().begin() + 1);

  return std::make_unique<OpenCSGVBOPrim>(operation, convexity, std::move(opencsg_vs));
}

}  // namespace

#endif  // ENABLE_OPENCSG

OpenCSGRenderer::OpenCSGRenderer(std::shared_ptr<CSGProducts> root_products,
                                 std::shared_ptr<CSGProducts> highlights_products,
                                 std::shared_ptr<CSGProducts> background_products)
  : root_products_(std::move(root_products)),
    highlights_products_(std::move(highlights_products)),
    background_products_(std::move(background_products))
{
  opencsg_vertex_shader_code_ = ShaderUtils::loadShaderSource("OpenCSG.vert");
}

void OpenCSGRenderer::setVBOCache(OpenCSGVBOCache *cache)
{
  if (vbo_cache_ == cache) return;
  // Buffers prepared for another view's cache may belong to another GL context.
  vertex_state_containers_.clear();
  vbo_cache_ = cache;
}

std::shared_ptr<OpenCSGVBOCache> OpenCSGRenderer::makeVBOCache()
{
#ifdef ENABLE_OPENCSG
  return std::make_shared<OpenCSGVBOCache>();
#else
  return nullptr;
#endif
}

void OpenCSGRenderer::setColorScheme(const ColorScheme& cs)
{
  if (colorscheme_ == &cs) return;
  Renderer::setColorScheme(cs);
  vertex_state_containers_.clear();
}

void OpenCSGRenderer::prepare(const ShaderUtils::ShaderInfo *shaderinfo)
{
  if (vertex_state_containers_.empty()) {
#ifdef ENABLE_OPENCSG
    // Room for every product about to be built, so building them cannot evict their own entries.
    size_t products = 0;
    for (const auto *list :
         {root_products_.get(), background_products_.get(), highlights_products_.get()}) {
      if (list) products += list->products.size();
    }
    if (vbo_cache_) vbo_cache_->reserve(products);
#endif
    if (root_products_) {
      createCSGVBOProducts(*root_products_, false, false, shaderinfo);
    }
    if (background_products_) {
      createCSGVBOProducts(*background_products_, false, true, shaderinfo);
    }
    if (highlights_products_) {
      createCSGVBOProducts(*highlights_products_, true, false, shaderinfo);
    }
  }
}

void OpenCSGRenderer::draw(bool showedges, const ShaderUtils::ShaderInfo *shaderinfo) const
{
#ifdef ENABLE_OPENCSG
  bool enable_shader = shaderinfo && (shaderinfo->type == ShaderUtils::ShaderType::EDGE_RENDERING ||
                                      shaderinfo->type == ShaderUtils::ShaderType::SELECT_RENDERING);

  for (const auto& product : vertex_state_containers_) {
    if (product->primitives().size() > 1) {
#if OPENCSG_VERSION >= 0x0180
      if (enable_shader) OpenCSG::setVertexShader(opencsg_vertex_shader_code_);
      else OpenCSG::setVertexShader({});
#endif
      GL_CHECKD(OpenCSG::render(product->primitives()));
      GL_TRACE0("glDepthFunc(GL_EQUAL)");
      GL_CHECKD(glDepthFunc(GL_EQUAL));
    }

    if (enable_shader) {
      GL_TRACE("glUseProgram(%d)", shaderinfo->resource.shader_program);
      GL_CHECKD(glUseProgram(shaderinfo->resource.shader_program));
      if (shaderinfo->type == ShaderUtils::ShaderType::EDGE_RENDERING) {
        GL_TRACE("glUniform1i(%d, %d)", shaderinfo->uniforms.at("show_edges") % showedges);
        GL_CHECKD(glUniform1i(shaderinfo->uniforms.at("show_edges"), showedges));
        if (showedges) {
          VBOUtils::shader_attribs_enable(*shaderinfo);
        }
      } else {
        VBOUtils::shader_attribs_enable(*shaderinfo);
      }
    }

    for (const auto& vertex_state : product->states()) {
      // Specify ID color if we're using select rendering
      if (shaderinfo && shaderinfo->type == ShaderUtils::ShaderType::SELECT_RENDERING) {
        if (const auto csg_vs = std::dynamic_pointer_cast<OpenCSGVertexState>(vertex_state)) {
          GL_TRACE("glUniform3f(%d, %f, %f, %f)",
                   shaderinfo->uniforms.at("frag_idcolor") %
                     (((csg_vs->csgObjectIndex() >> 0) & 0xff) / 255.0f) %
                     (((csg_vs->csgObjectIndex() >> 8) & 0xff) / 255.0f) %
                     (((csg_vs->csgObjectIndex() >> 16) & 0xff) / 255.0f));
          GL_CHECKD(glUniform3f(shaderinfo->uniforms.at("frag_idcolor"),
                                ((csg_vs->csgObjectIndex() >> 0) & 0xff) / 255.0f,
                                ((csg_vs->csgObjectIndex() >> 8) & 0xff) / 255.0f,
                                ((csg_vs->csgObjectIndex() >> 16) & 0xff) / 255.0f));
        }
      }
      const auto shader_vs = std::dynamic_pointer_cast<VBOShaderVertexState>(vertex_state);
      if (!shader_vs || (showedges && shader_vs)) {
        vertex_state->draw();
      }
    }

    if (enable_shader) {
      GL_TRACE0("glUseProgram(0)");
      GL_CHECKD(glUseProgram(0));
      if (shaderinfo->type != ShaderUtils::ShaderType::EDGE_RENDERING || showedges) {
        VBOUtils::shader_attribs_disable(*shaderinfo);
      }
    }
    GL_TRACE0("glDepthFunc(GL_LEQUAL)");
    GL_CHECKD(glDepthFunc(GL_LEQUAL));
  }
#endif  // ENABLE_OPENCSG
}

// Turn the CSGProducts into VBOs
// Will create one (temporary) VertexArray and one VBO(+EBO) per product
// The VBO will be utilized to render multiple objects with correct state
// management. In the future, we could use a VBO per primitive and potentially
// reuse VBOs, but that requires some more careful state management.
// Note: This function can be called multiple times for different products.
// Each call will add to vbo_vertex_products_.
void OpenCSGRenderer::createCSGVBOProducts(const CSGProducts& products, bool highlight_mode,
                                           bool background_mode,
                                           const ShaderUtils::ShaderInfo *shaderinfo)
{
#ifdef ENABLE_OPENCSG
  bool enable_barycentric = true;
  for (const auto& product : products.products) {
    OpenCSGVBOCacheKey key;
    key.highlight_mode = highlight_mode;
    key.background_mode = background_mode;
    key.shaderinfo = shaderinfo;
    key.colorscheme = colorscheme_;
    for (const auto& csgobj : product.intersections) {
      if (csgobj.leaf->polyset) {
        OpenCSGVBOCacheKey::Item item;
        item.polyset = csgobj.leaf->polyset;
        item.index = csgobj.leaf->index;
        std::copy(csgobj.leaf->matrix.data(), csgobj.leaf->matrix.data() + 16, item.matrix);
        item.color[0] = csgobj.leaf->color.r();
        item.color[1] = csgobj.leaf->color.g();
        item.color[2] = csgobj.leaf->color.b();
        item.color[3] = csgobj.leaf->color.a();
        item.is_intersection = true;
        key.items.push_back(item);
      }
    }
    for (const auto& csgobj : product.subtractions) {
      if (csgobj.leaf->polyset) {
        OpenCSGVBOCacheKey::Item item;
        item.polyset = csgobj.leaf->polyset;
        item.index = csgobj.leaf->index;
        std::copy(csgobj.leaf->matrix.data(), csgobj.leaf->matrix.data() + 16, item.matrix);
        item.color[0] = csgobj.leaf->color.r();
        item.color[1] = csgobj.leaf->color.g();
        item.color[2] = csgobj.leaf->color.b();
        item.color[3] = csgobj.leaf->color.a();
        item.is_intersection = false;
        key.items.push_back(item);
      }
    }

    std::shared_ptr<OpenCSGVBOProduct> vertex_state_container =
      vbo_cache_ ? vbo_cache_->get(key) : nullptr;
    if (vertex_state_container) {
      vertex_state_containers_.push_back(vertex_state_container);
      continue;
    }

    vertex_state_container = std::make_shared<OpenCSGVBOProduct>();
    ++vbo_builds_;

    Color4f last_color;
    auto& vertex_states = vertex_state_container->states();
    VBOBuilder vbo_builder(std::make_unique<OpenCSGVertexStateFactory>(), *vertex_state_container.get());
    vbo_builder.addSurfaceData();
    vbo_builder.writeSurface();
    vbo_builder.addShaderData();  // Always enable barycentric coordinates

    size_t num_vertices = 0;
    for (const auto& csgobj : product.intersections) {
      if (csgobj.leaf->polyset) {
        num_vertices += calcNumVertices(csgobj);
      }
    }
    for (const auto& csgobj : product.subtractions) {
      if (csgobj.leaf->polyset) {
        num_vertices += calcNumVertices(csgobj);
      }
    }

    vbo_builder.allocateBuffers(num_vertices);

    for (const auto& csgobj : product.intersections) {
      if (csgobj.leaf->polyset) {
        const Color4f& c = csgobj.leaf->color;

        ColorMode colormode = ColorMode::NONE;
        bool override_color;
        if (highlight_mode) {
          colormode = ColorMode::HIGHLIGHT;
          override_color = true;
        } else if (background_mode) {
          colormode = ColorMode::BACKGROUND;
          override_color = true;
        } else {
          colormode = ColorMode::MATERIAL;
          override_color = c.isValid();
        }

        Color4f color;
        if (getShaderColor(colormode, c, color)) {
          last_color = color;
        }

        add_shader_pointers(vbo_builder, shaderinfo);

        if (color.a() == 1.0f) {
          // object is opaque, draw normally
          vbo_builder.create_surface(*csgobj.leaf->polyset, csgobj.leaf->matrix, last_color,
                                     enable_barycentric, override_color);
          if (const auto csg_vs = std::dynamic_pointer_cast<OpenCSGVertexState>(vertex_states.back())) {
            csg_vs->setCsgObjectIndex(csgobj.leaf->index);
            vertex_state_container->addPrimitive(
              createVBOPrimitive(csg_vs, OpenCSG::Intersection, csgobj.leaf->polyset->getConvexity()));
          }
        } else {
          // object is transparent, so draw rear faces first.  Issue #1496
          std::shared_ptr<VertexState> cull = std::make_shared<VertexState>();
          cull->glBegin().emplace_back([]() {
            GL_TRACE0("glEnable(GL_CULL_FACE)");
            glEnable(GL_CULL_FACE);
            GL_TRACE0("glCullFace(GL_FRONT)");
            glCullFace(GL_FRONT);
          });
          vertex_states.emplace_back(std::move(cull));

          vbo_builder.create_surface(*csgobj.leaf->polyset, csgobj.leaf->matrix, last_color,
                                     enable_barycentric, override_color);
          if (const auto csg_vs = std::dynamic_pointer_cast<OpenCSGVertexState>(vertex_states.back())) {
            csg_vs->setCsgObjectIndex(csgobj.leaf->index);

            vertex_state_container->addPrimitive(
              createVBOPrimitive(csg_vs, OpenCSG::Intersection, csgobj.leaf->polyset->getConvexity()));

            cull = std::make_shared<VertexState>();
            cull->glBegin().emplace_back([]() {
              GL_TRACE0("glCullFace(GL_BACK)");
              glCullFace(GL_BACK);
            });
            vertex_states.emplace_back(std::move(cull));

            vertex_states.emplace_back(csg_vs);

            cull = std::make_shared<VertexState>();
            cull->glEnd().emplace_back([]() {
              GL_TRACE0("glDisable(GL_CULL_FACE)");
              glDisable(GL_CULL_FACE);
            });
            vertex_states.emplace_back(std::move(cull));
          } else {
            assert(false && "Intersection surface state was nullptr");
          }
        }
      }
    }

    for (const auto& csgobj : product.subtractions) {
      if (csgobj.leaf->polyset) {
        const Color4f& c = csgobj.leaf->color;
        ColorMode colormode = ColorMode::NONE;
        bool override_color;
        if (highlight_mode) {
          colormode = ColorMode::HIGHLIGHT;
          override_color = true;
        } else if (background_mode) {
          colormode = ColorMode::BACKGROUND;
          override_color = true;
        } else {
          colormode = ColorMode::CUTOUT;
          override_color = true;
        }

        Color4f color;
        if (getShaderColor(colormode, c, color)) {
          last_color = color;
        }

        add_shader_pointers(vbo_builder, shaderinfo);

        // negative objects should only render rear faces
        std::shared_ptr<VertexState> cull = std::make_shared<VertexState>();
        cull->glBegin().emplace_back([]() {
          GL_TRACE0("glEnable(GL_CULL_FACE)");
          GL_CHECKD(glEnable(GL_CULL_FACE));
        });
        cull->glBegin().emplace_back([]() {
          GL_TRACE0("glCullFace(GL_FRONT)");
          GL_CHECKD(glCullFace(GL_FRONT));
        });
        vertex_states.emplace_back(std::move(cull));
        Transform3d tmp = csgobj.leaf->matrix;
        if (csgobj.leaf->polyset->getDimension() == 2) {
          // Scale 2D negative objects 10% in the Z direction to avoid z fighting
          tmp *= Eigen::Scaling(1.0, 1.0, 1.1);
        }
        vbo_builder.create_surface(*csgobj.leaf->polyset, tmp, last_color, enable_barycentric,
                                   override_color);
        if (const auto csg_vs = std::dynamic_pointer_cast<OpenCSGVertexState>(vertex_states.back())) {
          csg_vs->setCsgObjectIndex(csgobj.leaf->index);
          vertex_state_container->addPrimitive(
            createVBOPrimitive(csg_vs, OpenCSG::Subtraction, csgobj.leaf->polyset->getConvexity()));
        } else {
          assert(false && "Subtraction surface state was nullptr");
        }

        cull = std::make_shared<VertexState>();
        cull->glEnd().emplace_back([]() {
          GL_TRACE0("glDisable(GL_CULL_FACE)");
          GL_CHECKD(glDisable(GL_CULL_FACE));
        });
        vertex_states.emplace_back(std::move(cull));
      }
    }

    if (Feature::ExperimentalVxORenderersIndexing.is_enabled()) {
      GL_TRACE0("glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0)");
      GL_CHECKD(glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0));
    }
    GL_TRACE0("glBindBuffer(GL_ARRAY_BUFFER, 0)");
    GL_CHECKD(glBindBuffer(GL_ARRAY_BUFFER, 0));

    vbo_builder.createInterleavedVBOs();
    if (vbo_cache_) vbo_cache_->put(key, vertex_state_container);
    vertex_state_containers_.push_back(vertex_state_container);
  }
#endif  // ENABLE_OPENCSG
}

BoundingBox OpenCSGRenderer::getBoundingBox() const
{
  BoundingBox bbox;
  if (root_products_) {
    bbox = root_products_->getBoundingBox();
  }
  if (highlights_products_) {
    bbox.extend(highlights_products_->getBoundingBox());
  }
  if (background_products_) {
    bbox.extend(background_products_->getBoundingBox());
  }

  return bbox;
}
