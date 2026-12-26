#include "glview/LeafVBOCache.h"

#include <algorithm>
#include <cmath>
#include <functional>

#include "Feature.h"
#include "geometry/PolySet.h"
#include "geometry/linalg.h"
#ifdef ENABLE_OPENCSG
#include "glview/preview/OpenCSGRenderer.h"
#endif

namespace {

thread_local LeafVBOCache *g_current_leaf_vbo_cache = nullptr;

uint32_t packColorRgba8(const Color4f& c)
{
  if (!c.isValid()) return 0xFFFFFFFFu;
  auto q = [](float v) -> uint32_t {
    const int iv = static_cast<int>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
    return static_cast<uint32_t>(std::clamp(iv, 0, 255));
  };
  return (q(c.r()) << 24) | (q(c.g()) << 16) | (q(c.b()) << 8) | q(c.a());
}

int getBarycentricAttrLoc(const ShaderUtils::ShaderInfo *shaderinfo)
{
  if (!shaderinfo) return -1;
  const auto it = shaderinfo->attributes.find("barycentric");
  return (it != shaderinfo->attributes.end()) ? it->second : -1;
}

inline size_t hashCombine(size_t seed, size_t v)
{
  return seed ^ (v + 0x9e3779b97f4a7c15ull + (seed << 6) + (seed >> 2));
}

}  // namespace

size_t LeafVBOCacheKeyHash::operator()(const LeafVBOCacheKey& k) const noexcept
{
  size_t h = std::hash<const void *>{}(k.polyset_ptr);
  h = hashCombine(h, std::hash<uint32_t>{}(k.rgba8));
  h = hashCombine(h, static_cast<size_t>(k.override_color));
  h = hashCombine(h, static_cast<size_t>(k.alpha_filter));
  h = hashCombine(h, std::hash<int>{}(k.barycentric_loc));
  h = hashCombine(h, static_cast<size_t>(k.mirrored));
  return h;
}

LeafVBOCache::LeafVBOCache(size_t max_bytes) : max_bytes_(max_bytes)
{
}

LeafVBOCache::~LeafVBOCache()
{
  clear();
}

LeafVBOCache *LeafVBOCache::current()
{
  return g_current_leaf_vbo_cache;
}

LeafVBOCache::ScopedBinding::ScopedBinding(LeafVBOCache *cache) : prev_(g_current_leaf_vbo_cache)
{
  g_current_leaf_vbo_cache = cache;
}

LeafVBOCache::ScopedBinding::~ScopedBinding()
{
  g_current_leaf_vbo_cache = prev_;
}

void LeafVBOCache::clear()
{
  entries_.clear();
  lru_.clear();
  total_bytes_ = 0;
}

void LeafVBOCache::purgeExpired()
{
  for (auto it = lru_.begin(); it != lru_.end();) {
    if ((*it)->polyset_weak.expired()) {
      total_bytes_ -= (*it)->byte_size;
      entries_.erase((*it)->key);
      it = lru_.erase(it);
    } else {
      ++it;
    }
  }
}

std::shared_ptr<LeafVBOEntry> LeafVBOCache::getOrCreate(const std::shared_ptr<const PolySet>& polyset,
                                                        const Color4f& last_color, bool override_color,
                                                        VBOBuilder::AlphaFilter filter,
                                                        const ShaderUtils::ShaderInfo *shaderinfo,
                                                        bool mirrored, size_t num_vertices)
{
  if (!polyset) return nullptr;

  const int baryLoc = getBarycentricAttrLoc(shaderinfo);
  const LeafVBOCacheKey key{
    polyset.get(), packColorRgba8(last_color), override_color, static_cast<uint8_t>(filter), baryLoc,
    mirrored,
  };

  if (const auto it = entries_.find(key); it != entries_.end()) {
    auto listIt = it->second;
    const auto locked = (*listIt)->polyset_weak.lock();
    if (locked && locked.get() == polyset.get()) {
      lru_.splice(lru_.begin(), lru_, listIt);
      ++hits_;
      return *listIt;
    }
    // Underlying PolySet expired and address was recycled: evict stale entry.
    total_bytes_ -= (*listIt)->byte_size;
    entries_.erase(it);
    lru_.erase(listIt);
  }

  ++misses_;
  auto entry = std::make_shared<LeafVBOEntry>();
  entry->key = key;
  entry->polyset_weak = polyset;

#ifdef ENABLE_OPENCSG
  auto factory = std::make_unique<OpenCSGVertexStateFactory>();
#else
  auto factory = std::make_unique<VertexStateFactory>();
#endif
  VBOBuilder builder(std::move(factory), entry->container);
  builder.addSurfaceData();
  builder.writeSurface();
  builder.addShaderData();
  builder.allocateBuffers(num_vertices);

  if (shaderinfo && baryLoc >= 0) {
    const auto vertex_data = builder.data();
    const auto start_offset = builder.verticesOffset();
    auto ss = std::make_shared<VBOShaderVertexState>(builder.writeIndex(), 0, builder.verticesVBO(),
                                                     builder.elementsVBO());
    const GLuint attribute_index = static_cast<GLuint>(baryLoc);
    const auto& baryAttrib =
      vertex_data->attributes()[builder.shader_attributes_index_ + BARYCENTRIC_ATTRIB];
    const GLsizei count = static_cast<GLsizei>(baryAttrib->count());
    const GLenum type = baryAttrib->glType();
    const GLsizei stride = static_cast<GLsizei>(vertex_data->stride());
    const size_t offset = start_offset + vertex_data->interleavedOffset(
                                           builder.shader_attributes_index_ + BARYCENTRIC_ATTRIB);
    ss->glBegin().emplace_back(
      [attribute_index, count, type, stride, offset, ss_ptr = std::weak_ptr<VertexState>(ss)]() {
        if (auto locked = ss_ptr.lock()) {
          GL_CHECKD(glVertexAttribPointer(attribute_index, count, type, GL_FALSE, stride,
                                          reinterpret_cast<GLvoid *>(locked->drawOffset() + offset)));
        }
      });
    entry->shader_state = ss;
    entry->container.states().emplace_back(std::move(ss));
  }

  Transform3d basis = Transform3d::Identity();
  if (mirrored) {
    basis.matrix()(0, 0) = -1.0;
  }
  builder.create_surface(*polyset, basis, last_color, /*enable_barycentric=*/true, override_color,
                         filter);

  if (Feature::ExperimentalVxORenderersIndexing.is_enabled()) {
    GL_CHECKD(glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0));
  }
  GL_CHECKD(glBindBuffer(GL_ARRAY_BUFFER, 0));

  entry->byte_size = builder.verticesOffset() + builder.elementsOffset();
  if (entry->byte_size == 0) {
    entry->byte_size = builder.sizeInBytes();
  }
  builder.createInterleavedVBOs();

  for (const auto& st : entry->container.states()) {
    if (!st) continue;
    if (std::dynamic_pointer_cast<VBOShaderVertexState>(st)) continue;
#ifdef ENABLE_OPENCSG
    if (std::dynamic_pointer_cast<OpenCSGVertexState>(st)) {
      entry->surface_state = st;
      break;
    }
#endif
    entry->surface_state = st;
    break;
  }

  if (entry->surface_state) {
    const auto& src = entry->surface_state;
    auto depth =
      std::make_shared<VertexState>(src->drawMode(), src->drawSize(), src->drawType(), src->drawOffset(),
                                    src->elementOffset(), src->verticesVBO(), src->elementsVBO());
    if (src->glBegin().size() >= 2) {
      depth->glBegin().insert(depth->glBegin().end(), src->glBegin().begin(),
                              src->glBegin().begin() + 2);
    }
    if (!src->glEnd().empty()) {
      depth->glEnd().push_back(src->glEnd().front());
    }
    entry->depth_state = std::move(depth);
  }

  if (entries_.size() > 64) {
    purgeExpired();
  }
  if (max_bytes_ > 0) {
    while (total_bytes_ + entry->byte_size > max_bytes_ && !lru_.empty()) {
      auto victim = lru_.back();
      total_bytes_ -= victim->byte_size;
      entries_.erase(victim->key);
      lru_.pop_back();
    }
  }

  lru_.push_front(entry);
  entries_[key] = lru_.begin();
  total_bytes_ += entry->byte_size;
  return entry;
}
