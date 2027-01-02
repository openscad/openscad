/*
 *  OpenSCAD (www.openscad.org)
 *  Copyright (C) 2026      The OpenSCAD Developers
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  As a special exception, you have permission to link this program
 *  with the CGAL library and distribute executables, as long as you
 *  follow the requirements of the GNU GPL in regard to all of the
 *  software in the executable aside from CGAL itself.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#pragma once

/*!
 * Per-leaf GPU VBO cache keyed by (PolySet pointer, resolved RGBA, override flag,
 * alpha filter, barycentric attribute location, mirror flag).
 *
 * Reuses uploaded vertex buffers across animation ($t) frames and parameter rebuilds
 * when leaf geometry pointers remain alive in GeometryCache, with bounded LRU eviction
 * and explicit context-aware teardown to avoid leaking GL objects across contexts.
 */

#include <cstddef>
#include <cstdint>
#include <list>
#include <memory>
#include <unordered_map>

#include "geometry/linalg.h"
#include "glview/ShaderUtils.h"
#include "glview/VBOBuilder.h"
#include "glview/VBORenderer.h"
#include "glview/VertexState.h"

class OpenCSGVertexState;
class PolySet;

struct LeafVBOCacheKey {
  const PolySet *polyset_ptr = nullptr;
  uint32_t rgba8 = 0;
  bool override_color = false;
  uint8_t alpha_filter = 0;
  int barycentric_loc = -1;
  bool mirrored = false;

  bool operator==(const LeafVBOCacheKey& o) const noexcept
  {
    return polyset_ptr == o.polyset_ptr && rgba8 == o.rgba8 && override_color == o.override_color &&
           alpha_filter == o.alpha_filter && barycentric_loc == o.barycentric_loc &&
           mirrored == o.mirrored;
  }
};

struct LeafVBOCacheKeyHash {
  size_t operator()(const LeafVBOCacheKey& k) const noexcept;
};

struct LeafVBOEntry {
  LeafVBOCacheKey key;
  std::weak_ptr<const PolySet> polyset_weak;
  VertexStateContainer container;
  std::shared_ptr<VBOShaderVertexState> shader_state;
  std::shared_ptr<VertexState> surface_state;
  std::shared_ptr<VertexState> depth_state;
  size_t byte_size = 0;
};

/*!
 * Per-OpenGL-context LRU GPU VBO cache for PolySet leaves.
 * Meshes are built once in canonical local coordinates (or mirror-flipped X basis when det < 0)
 * and reused across frames/instances via lightweight GL_MODELVIEW matrix multiplication.
 */
class LeafVBOCache
{
public:
  explicit LeafVBOCache(size_t max_bytes = 256ull * 1024ull * 1024ull);
  ~LeafVBOCache();

  LeafVBOCache(const LeafVBOCache&) = delete;
  LeafVBOCache& operator=(const LeafVBOCache&) = delete;

  static LeafVBOCache *current();

  class ScopedBinding
  {
  public:
    explicit ScopedBinding(LeafVBOCache *cache);
    ~ScopedBinding();
    ScopedBinding(const ScopedBinding&) = delete;
    ScopedBinding& operator=(const ScopedBinding&) = delete;

  private:
    LeafVBOCache *prev_;
  };

  std::shared_ptr<LeafVBOEntry> getOrCreate(const std::shared_ptr<const PolySet>& polyset,
                                            const Color4f& last_color, bool override_color,
                                            VBOBuilder::AlphaFilter filter,
                                            const ShaderUtils::ShaderInfo *shaderinfo, bool mirrored,
                                            size_t num_vertices);

  void clear();
  void purgeExpired();
  void resetCounters()
  {
    hits_ = 0;
    misses_ = 0;
  }

  [[nodiscard]] size_t hits() const { return hits_; }
  [[nodiscard]] size_t misses() const { return misses_; }
  [[nodiscard]] size_t totalBytes() const { return total_bytes_; }
  [[nodiscard]] size_t entryCount() const { return entries_.size(); }

private:
  using LruList = std::list<std::shared_ptr<LeafVBOEntry>>;
  size_t max_bytes_;
  size_t total_bytes_ = 0;
  size_t hits_ = 0;
  size_t misses_ = 0;
  LruList lru_;
  std::unordered_map<LeafVBOCacheKey, LruList::iterator, LeafVBOCacheKeyHash> entries_;
};
