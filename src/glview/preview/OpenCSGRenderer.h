#pragma once

#include "glview/VertexState.h"
#include "glview/ShaderUtils.h"
#include "geometry/linalg.h"
#include "glview/Renderer.h"
#include "glview/system-gl.h"
#include <utility>
#include <memory>
#ifdef ENABLE_OPENCSG
#include <opencsg.h>
#endif
#include "core/CSGNode.h"

#include "glview/VBORenderer.h"

#include <cstddef>
#include <string>
#include <vector>

class OpenCSGVertexState : public VertexState
{
public:
  OpenCSGVertexState(size_t csg_object_index = 0) : csg_object_index_(csg_object_index) {}
  OpenCSGVertexState(GLenum draw_mode, GLsizei draw_size, GLenum draw_type, size_t draw_offset,
                     size_t element_offset, GLuint vertices_vbo, GLuint elements_vbo,
                     size_t csg_object_index = 0)
    : VertexState(draw_mode, draw_size, draw_type, draw_offset, element_offset, vertices_vbo,
                  elements_vbo),
      csg_object_index_(csg_object_index)
  {
  }

  [[nodiscard]] size_t csgObjectIndex() const { return csg_object_index_; }
  void setCsgObjectIndex(size_t csg_object_index) { csg_object_index_ = csg_object_index; }

private:
  size_t csg_object_index_;
};

class OpenCSGVertexStateFactory : public VertexStateFactory
{
public:
  OpenCSGVertexStateFactory() = default;

  [[nodiscard]] std::shared_ptr<VertexState> createVertexState(GLenum draw_mode, size_t draw_size,
                                                               GLenum draw_type, size_t draw_offset,
                                                               size_t element_offset,
                                                               GLuint vertices_vbo,
                                                               GLuint elements_vbo) const override
  {
    return std::make_shared<OpenCSGVertexState>(draw_mode, draw_size, draw_type, draw_offset,
                                                element_offset, vertices_vbo, elements_vbo);
  }
};

class OpenCSGVBOProduct : public VertexStateContainer
{
public:
  OpenCSGVBOProduct() = default;
  OpenCSGVBOProduct(const OpenCSGVBOProduct& o) = delete;
  OpenCSGVBOProduct(OpenCSGVBOProduct&& o) = delete;
  virtual ~OpenCSGVBOProduct() = default;

  void addPrimitive(std::unique_ptr<OpenCSG::Primitive> p)
  {
    primitives_.push_back(p.get());
    owned_primitives_.push_back(std::move(p));
  }

  [[nodiscard]] const std::vector<OpenCSG::Primitive *>& primitives() const { return primitives_; }

private:
  // primitives_ is used to create the OpenCSG depth buffer (unlit rendering).
  // states_ is used for color rendering (using GL_EQUAL).
  // Both may use the same underlying VBOs
  std::vector<OpenCSG::Primitive *> primitives_;
  std::vector<std::unique_ptr<OpenCSG::Primitive>> owned_primitives_;
};

class OpenCSGVBOCache;

class OpenCSGRenderer : public VBORenderer
{
public:
  OpenCSGRenderer(std::shared_ptr<CSGProducts> root_products,
                  std::shared_ptr<CSGProducts> highlights_products,
                  std::shared_ptr<CSGProducts> background_products);
  ~OpenCSGRenderer() override = default;
  void prepare(const ShaderUtils::ShaderInfo *shaderinfo = nullptr) override;
  void draw(bool showedges, const ShaderUtils::ShaderInfo *shaderinfo = nullptr) const override;
  void setColorScheme(const ColorScheme& cs) override;

  BoundingBox getBoundingBox() const override;
  //! Takes buffers from, and adds new ones to, `cache`, which must belong to the GL context this
  //! renderer draws in. Changing caches drops the buffers this renderer last drew with.
  void setVBOCache(OpenCSGVBOCache *cache);
  static std::shared_ptr<OpenCSGVBOCache> makeVBOCache();
  //! Drops the buffers this renderer last drew with. Call with their GL context current.
  void releaseBuffers() { vertex_state_containers_.clear(); }
  //! How many products have had vertex buffers built rather than taken from the cache, ever.
  static size_t vboBuildsForTest() { return vbo_builds_; }
  [[nodiscard]] const std::shared_ptr<CSGProducts>& rootProductsForTest() const
  {
    return root_products_;
  }
  //! The buffers this renderer last drew with.
  [[nodiscard]] std::vector<std::weak_ptr<OpenCSGVBOProduct>> preparedProductsForTest() const
  {
    return {vertex_state_containers_.begin(), vertex_state_containers_.end()};
  }

private:
  static inline size_t vbo_builds_ = 0;
  OpenCSGVBOCache *vbo_cache_ = nullptr;
  void createCSGVBOProducts(const CSGProducts& products, bool highlight_mode, bool background_mode,
                            const ShaderUtils::ShaderInfo *shaderinfo);

  std::vector<std::shared_ptr<OpenCSGVBOProduct>> vertex_state_containers_;
  std::shared_ptr<CSGProducts> root_products_;
  std::shared_ptr<CSGProducts> highlights_products_;
  std::shared_ptr<CSGProducts> background_products_;
  std::string opencsg_vertex_shader_code_;
};
