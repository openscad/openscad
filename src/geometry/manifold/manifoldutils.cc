// Portions of this file are Copyright 2023 Google LLC, and licensed under GPL2+. See COPYING.
#include "geometry/manifold/manifoldutils.h"

#include <manifold/polygon.h>

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#ifdef ENABLE_CGAL
#include <CGAL/Surface_mesh.h>
#include <CGAL/convex_hull_3.h>
#endif

#include "geometry/Geometry.h"
#include "geometry/PolySet.h"
#include "geometry/PolySetBuilder.h"
#include "geometry/PolySetUtils.h"
#include "geometry/linalg.h"
#include "geometry/manifold/ManifoldGeometry.h"
#include "utils/printutils.h"
#ifdef ENABLE_CGAL
#include "geometry/cgal/cgalutils.h"
#endif

using Error = manifold::Manifold::Error;

namespace {

std::shared_ptr<ManifoldGeometry> createManifoldFromTriangularPolySet(const PolySet& ps)
{
  assert(ps.isTriangular());

  manifold::MeshGL64 mesh;

  mesh.numProp = 3;
  mesh.vertProperties.reserve(ps.vertices.size() * 3);
  for (const auto& v : ps.vertices) {
    mesh.vertProperties.push_back(v.x());
    mesh.vertProperties.push_back(v.y());
    mesh.vertProperties.push_back(v.z());
  }

  mesh.triVerts.reserve(ps.indices.size() * 3);

  std::set<uint32_t> originalIDs;
  std::map<uint32_t, Color4f> originalIDToColor;

  std::map<std::optional<Color4f>, std::vector<size_t>> colorToFaceIndices;
  for (size_t i = 0, n = ps.indices.size(); i < n; i++) {
    auto color_index = i < ps.color_indices.size() ? ps.color_indices[i] : -1;
    std::optional<Color4f> color;
    if (color_index >= 0) {
      color = ps.colors[color_index];
    }
    colorToFaceIndices[color].push_back(i);
  }
  auto next_id = manifold::Manifold::ReserveIDs(colorToFaceIndices.size());
  for (const auto& [color, faceIndices] : colorToFaceIndices) {
    auto id = next_id++;
    if (color.has_value()) {
      originalIDToColor[id] = color.value();
    }

    mesh.runIndex.push_back(mesh.triVerts.size());
    mesh.runOriginalID.push_back(id);
    originalIDs.insert(id);

    for (size_t faceIndex : faceIndices) {
      auto& face = ps.indices[faceIndex];
      assert(face.size() == 3);
      mesh.triVerts.push_back(face[0]);
      mesh.triVerts.push_back(face[1]);
      mesh.triVerts.push_back(face[2]);
    }
  }
  mesh.runIndex.push_back(mesh.triVerts.size());

  auto mani = manifold::Manifold(mesh);

  if (mani.Status() != Error::NoError) {
    PRINTD("Manifold creation initially failed");
    bool merged = mesh.Merge();
    mani = manifold::Manifold(mesh);
    if (mani.Status() == Error::NoError && merged) {
      PRINTD("..succeeded after merge");
    } else if (mani.Status() != Error::NoError && merged) {
      PRINTD("..still failing after merge");
    } else if (mani.Status() != Error::NoError && !merged) {
      PRINTD("..unable to merge");
    } else if (mani.Status() == Error::NoError && !merged) {
      PRINTD("..unable to merge, but somehow succeeded anyway?");
    }
  }

  // A closed mesh with all faces pointing inwards is still a valid manifold, but it
  // has negative volume and booleans with it give wrong results (#7201). Flip it,
  // like the CGAL backend does.
  if (mani.Status() == Error::NoError && mani.Volume() < 0) {
    for (size_t i = 0; i + 2 < mesh.triVerts.size(); i += 3) {
      std::swap(mesh.triVerts[i + 1], mesh.triVerts[i + 2]);
    }
    mani = manifold::Manifold(mesh);
    // Reversing every triangle keeps the mesh manifold.
    assert(mani.Status() == Error::NoError);
  }

  return std::make_shared<ManifoldGeometry>(mani, originalIDs, originalIDToColor);
}

inline uint64_t packDirectedEdge(uint32_t u, uint32_t v)
{
  return (static_cast<uint64_t>(u) << 32) | static_cast<uint64_t>(v);
}

inline uint64_t packUndirectedEdge(uint32_t u, uint32_t v)
{
  return (u < v) ? packDirectedEdge(u, v) : packDirectedEdge(v, u);
}

/*
 * Multi-shell non-manifold PolySet repair pipeline for imported CAD/STL meshes.
 *
 * When a raw PolySet fails Manifold's strict watertightness checks, repair runs in four stages:
 *   1. Spatial 3x3x3 neighbor-cell vertex welding (eliminates hash-boundary trim splits).
 *   2. Connected-component decomposition, half-edge BFS orientation, and cross-component
 *      boundary seam stitching (orients reversed inner shells against outer shells without
 *      plugging through-bores).
 *   3. Planar boundary-loop ear-clipping (caps missing flat end faces while refusing to
 *      centroid-cap non-planar open single-wall tubes).
 *   4. Adaptive fine/coarse weld tolerance selection with a non-decal surface-area loss warning
 *      (filtering zero-volume 2D decal sheets coplanar with closed solids).
 */
std::shared_ptr<ManifoldGeometry> tryRepairPolySetForManifoldWithTol(const PolySet& ps, double weldTol,
                                                                     double& outInputNonDecalArea,
                                                                     double& outOutputArea)
{
  outInputNonDecalArea = 0.0;
  outOutputArea = 0.0;
  if (ps.indices.empty() || ps.vertices.empty()) return nullptr;

  // 1. Spatial 3x3x3 neighbor-cell vertex welding (eliminates cell-boundary trim splits).
  const double kCellMm = std::max(weldTol * 2.0, 2e-6);
  const double kWeldTolSq = weldTol * weldTol;

  struct CellKey {
    int64_t x, y, z;
    bool operator==(const CellKey& o) const noexcept { return x == o.x && y == o.y && z == o.z; }
  };
  struct CellHash {
    size_t operator()(const CellKey& k) const noexcept
    {
      uint64_t h = static_cast<uint64_t>(k.x) * 73856093ULL;
      h ^= static_cast<uint64_t>(k.y) * 19349663ULL;
      h ^= static_cast<uint64_t>(k.z) * 83492791ULL;
      h ^= (h >> 33);
      return static_cast<size_t>(h);
    }
  };

  std::vector<Vector3d> weldedVerts;
  weldedVerts.reserve(ps.vertices.size());
  std::unordered_map<CellKey, int, CellHash> cellHeads;
  cellHeads.reserve(ps.vertices.size());
  std::vector<int> nextInCell;
  nextInCell.reserve(ps.vertices.size());

  auto internVert = [&](const Vector3d& pt) -> int {
    const int64_t gx = static_cast<int64_t>(std::floor(pt.x() / kCellMm));
    const int64_t gy = static_cast<int64_t>(std::floor(pt.y() / kCellMm));
    const int64_t gz = static_cast<int64_t>(std::floor(pt.z() / kCellMm));
    for (int64_t dx = -1; dx <= 1; ++dx) {
      for (int64_t dy = -1; dy <= 1; ++dy) {
        for (int64_t dz = -1; dz <= 1; ++dz) {
          const auto it = cellHeads.find(CellKey{gx + dx, gy + dy, gz + dz});
          if (it == cellHeads.end()) continue;
          for (int idx = it->second; idx >= 0; idx = nextInCell[idx]) {
            if ((weldedVerts[idx] - pt).squaredNorm() <= kWeldTolSq) {
              return idx;
            }
          }
        }
      }
    }
    const int newIdx = static_cast<int>(weldedVerts.size());
    weldedVerts.push_back(pt);
    auto [it, ins] = cellHeads.emplace(CellKey{gx, gy, gz}, newIdx);
    if (ins) {
      nextInCell.push_back(-1);
    } else {
      nextInCell.push_back(it->second);
      it->second = newIdx;
    }
    return newIdx;
  };

  std::vector<int> vRemap(ps.vertices.size(), -1);
  for (size_t i = 0; i < ps.vertices.size(); ++i) {
    vRemap[i] = internVert(ps.vertices[i]);
  }

  const BoundingBox bbox = ps.getBoundingBox();
  const double diag = bbox.isNull() ? 100.0 : std::max(1e-3, bbox.sizes().norm());

  struct RepairTri {
    int v[3];
    std::optional<Color4f> color;
  };
  struct UnorderedTriKey {
    int a, b, c;
    bool operator==(const UnorderedTriKey& o) const noexcept { return a == o.a && b == o.b && c == o.c; }
  };
  struct UnorderedTriHash {
    size_t operator()(const UnorderedTriKey& t) const noexcept
    {
      size_t h = static_cast<size_t>(t.a) * 73856093ULL;
      h ^= static_cast<size_t>(t.b) * 19349663ULL;
      h ^= static_cast<size_t>(t.c) * 83492791ULL;
      return h;
    }
  };

  std::vector<RepairTri> tris;
  tris.reserve(ps.indices.size());
  // Track unordered vertex triples so both same-oriented and opposite-oriented duplicate faces drop.
  std::unordered_set<UnorderedTriKey, UnorderedTriHash> seenTriVertexSets;
  seenTriVertexSets.reserve(ps.indices.size());

  double totalInputArea = 0.0;
  for (size_t fi = 0; fi < ps.indices.size(); ++fi) {
    const auto& poly = ps.indices[fi];
    if (poly.size() < 3) continue;
    std::optional<Color4f> col;
    if (fi < ps.color_indices.size()) {
      const int32_t ci = ps.color_indices[fi];
      if (ci >= 0 && static_cast<size_t>(ci) < ps.colors.size() && ps.colors[ci].isValid()) {
        col = ps.colors[ci];
      }
    }
    const int i0 = vRemap[poly[0]];
    for (size_t k = 1; k + 1 < poly.size(); ++k) {
      const int i1 = vRemap[poly[k]];
      const int i2 = vRemap[poly[k + 1]];
      if (i0 == i1 || i1 == i2 || i2 == i0) continue;
      totalInputArea +=
        0.5 * (weldedVerts[i1] - weldedVerts[i0]).cross(weldedVerts[i2] - weldedVerts[i0]).norm();
      int s0 = i0, s1 = i1, s2 = i2;
      if (s0 > s1) std::swap(s0, s1);
      if (s1 > s2) std::swap(s1, s2);
      if (s0 > s1) std::swap(s0, s1);
      if (!seenTriVertexSets.insert(UnorderedTriKey{s0, s1, s2}).second) continue;
      tris.push_back({{i0, i1, i2}, col});
    }
  }
  outInputNonDecalArea = totalInputArea;
  if (tris.empty()) return nullptr;

  // 2. Partition into connected components across edges shared by exactly 2 triangles,
  // enforcing locally consistent winding via BFS.
  std::unordered_map<uint64_t, std::pair<uint32_t, std::array<uint32_t, 2>>> edgeIncidence;
  edgeIncidence.reserve(tris.size() * 2);
  for (uint32_t ti = 0; ti < static_cast<uint32_t>(tris.size()); ++ti) {
    const auto& t = tris[ti];
    for (int e = 0; e < 3; ++e) {
      const uint64_t ek =
        packUndirectedEdge(static_cast<uint32_t>(t.v[e]), static_cast<uint32_t>(t.v[(e + 1) % 3]));
      auto& slot = edgeIncidence[ek];
      if (slot.first < 2) {
        slot.second[slot.first] = ti;
      }
      slot.first++;
    }
  }

  auto hasDirectedEdge = [](const RepairTri& t, int u, int v) -> bool {
    return (t.v[0] == u && t.v[1] == v) || (t.v[1] == u && t.v[2] == v) || (t.v[2] == u && t.v[0] == v);
  };

  std::vector<uint8_t> visited(tris.size(), 0);
  std::vector<manifold::Manifold> validManifolds;
  std::set<uint32_t> allOriginalIDs;
  std::map<uint32_t, Color4f> allOriginalIDToColor;

  std::vector<int> globalToLocal(weldedVerts.size(), -1);
  std::vector<int> touchedGlobal;
  std::vector<uint32_t> bfsQueue;
  double skippedDecalArea = 0.0;

  // Helper to convert one balanced component (in local verts/tris) to ManifoldGeometry
  auto finishClosedComponent = [&](std::vector<Vector3d>& compVerts, std::vector<RepairTri>& compTris,
                                   double compArea) {
    // Signed volume check (skip zero-volume flat double-sided sheets) & ensure outward CCW
    double vol6 = 0.0;
    for (const auto& t : compTris) {
      vol6 += compVerts[t.v[0]].dot(compVerts[t.v[1]].cross(compVerts[t.v[2]]));
    }
    if (std::abs(vol6) / 6.0 < 1e-4) return;
    if (vol6 < 0.0) {
      for (auto& t : compTris) std::swap(t.v[1], t.v[2]);
    }

    // Split bowtie / pinch vertices in O(deg) using local vertex-edge adjacency
    const size_t baseVCount = compVerts.size();
    std::vector<std::vector<int>> v2t(baseVCount);
    for (int ti = 0; ti < static_cast<int>(compTris.size()); ++ti) {
      for (int e = 0; e < 3; ++e) v2t[compTris[ti].v[e]].push_back(ti);
    }
    std::vector<uint8_t> tSeen(compTris.size(), 0);
    std::unordered_map<int, std::vector<int>> localEdgeAdj;
    for (size_t v = 0; v < baseVCount; ++v) {
      const auto& inc = v2t[v];
      if (inc.size() <= 2) continue;
      localEdgeAdj.clear();
      for (int ti : inc) {
        tSeen[ti] = 0;
        const auto& ct = compTris[ti];
        for (int e = 0; e < 3; ++e) {
          if (ct.v[e] != static_cast<int>(v)) localEdgeAdj[ct.v[e]].push_back(ti);
        }
      }
      int umbrellaIdx = 0;
      for (int seedTi : inc) {
        if (tSeen[seedTi]) continue;
        std::vector<int> group;
        std::vector<int> q{seedTi};
        tSeen[seedTi] = 1;
        for (size_t qi = 0; qi < q.size(); ++qi) {
          const int curTi = q[qi];
          group.push_back(curTi);
          const auto& ct = compTris[curTi];
          for (int e = 0; e < 3; ++e) {
            if (ct.v[e] == static_cast<int>(v)) continue;
            for (int nbTi : localEdgeAdj[ct.v[e]]) {
              if (!tSeen[nbTi]) {
                tSeen[nbTi] = 1;
                q.push_back(nbTi);
              }
            }
          }
        }
        if (umbrellaIdx > 0) {
          const int clonedV = static_cast<int>(compVerts.size());
          compVerts.push_back(compVerts[v]);
          for (int gTi : group) {
            for (int e = 0; e < 3; ++e) {
              if (compTris[gTi].v[e] == static_cast<int>(v)) compTris[gTi].v[e] = clonedV;
            }
          }
        }
        umbrellaIdx++;
      }
    }

    manifold::MeshGL64 compMesh;
    compMesh.numProp = 3;
    compMesh.vertProperties.reserve(compVerts.size() * 3);
    for (const auto& pt : compVerts) {
      compMesh.vertProperties.push_back(pt.x());
      compMesh.vertProperties.push_back(pt.y());
      compMesh.vertProperties.push_back(pt.z());
    }
    compMesh.triVerts.reserve(compTris.size() * 3);

    std::map<std::optional<Color4f>, std::vector<size_t>> colorBuckets;
    for (size_t ti = 0; ti < compTris.size(); ++ti) {
      colorBuckets[compTris[ti].color].push_back(ti);
    }
    auto nextId = manifold::Manifold::ReserveIDs(colorBuckets.size());
    for (const auto& [col, faceIdxs] : colorBuckets) {
      const uint32_t id = nextId++;
      if (col.has_value()) {
        allOriginalIDToColor[id] = col.value();
      }
      compMesh.runIndex.push_back(compMesh.triVerts.size());
      compMesh.runOriginalID.push_back(id);
      allOriginalIDs.insert(id);
      for (size_t ti : faceIdxs) {
        const auto& t = compTris[ti];
        compMesh.triVerts.push_back(static_cast<uint64_t>(t.v[0]));
        compMesh.triVerts.push_back(static_cast<uint64_t>(t.v[1]));
        compMesh.triVerts.push_back(static_cast<uint64_t>(t.v[2]));
      }
    }
    compMesh.runIndex.push_back(compMesh.triVerts.size());

    manifold::Manifold compMani(compMesh);
    if (compMani.Status() != Error::NoError) {
      compMesh.Merge();
      compMani = manifold::Manifold(compMesh);
    }
    if (compMani.Status() == Error::NoError && !compMani.IsEmpty()) {
      outOutputArea += compArea;
      validManifolds.push_back(std::move(compMani));
    }
  };

  struct OpenCompData {
    std::vector<RepairTri> global_tris;
    bool orientation_locked = false;
    bool has_interior_verts = false;
    double comp_area = 0.0;
    double single_cap_area = 0.0;
  };
  struct OpenLoopData {
    size_t comp_idx = 0;
    std::vector<int> verts;  // Global weldedVerts indices along boundary u -> v
    std::optional<Color4f> color;
    bool is_planar = false;
    bool consumed = false;
    Vector3d canon_n = Vector3d(0.0, 0.0, 1.0);
    double canon_d = 0.0;
    double loop_diag = 0.0;
    double loop_area = 0.0;
  };
  std::vector<OpenCompData> openComps;
  std::vector<OpenLoopData> openLoops;

  for (uint32_t seed = 0; seed < static_cast<uint32_t>(tris.size()); ++seed) {
    if (visited[seed]) continue;
    visited[seed] = 1;
    bfsQueue.clear();
    bfsQueue.push_back(seed);

    for (size_t qPos = 0; qPos < bfsQueue.size(); ++qPos) {
      const uint32_t curTi = bfsQueue[qPos];
      const RepairTri curT = tris[curTi];
      for (int e = 0; e < 3; ++e) {
        const int u = curT.v[e];
        const int v = curT.v[(e + 1) % 3];
        const auto& slot =
          edgeIncidence[packUndirectedEdge(static_cast<uint32_t>(u), static_cast<uint32_t>(v))];
        if (slot.first != 2) continue;
        const uint32_t nbTi = (slot.second[0] == curTi) ? slot.second[1] : slot.second[0];
        if (visited[nbTi]) continue;
        visited[nbTi] = 1;
        // Across an edge where curT has u -> v, neighbor must have v -> u to match orientation.
        if (hasDirectedEdge(tris[nbTi], u, v)) {
          std::swap(tris[nbTi].v[1], tris[nbTi].v[2]);
        }
        bfsQueue.push_back(nbTi);
      }
    }

    // Check directed halfedge balance in GLOBAL vertex IDs
    double compArea = 0.0;
    std::unordered_map<uint64_t, int> dirCount;
    dirCount.reserve(bfsQueue.size() * 3);
    std::unordered_map<uint64_t, std::optional<Color4f>> edgeColorHint;
    std::unordered_set<int> compVertIds;
    compVertIds.reserve(bfsQueue.size());

    for (uint32_t ti : bfsQueue) {
      const RepairTri& gt = tris[ti];
      compArea += 0.5 * (weldedVerts[gt.v[1]] - weldedVerts[gt.v[0]])
                          .cross(weldedVerts[gt.v[2]] - weldedVerts[gt.v[0]])
                          .norm();
      for (int e = 0; e < 3; ++e) {
        compVertIds.insert(gt.v[e]);
        const uint64_t dk =
          packDirectedEdge(static_cast<uint32_t>(gt.v[e]), static_cast<uint32_t>(gt.v[(e + 1) % 3]));
        dirCount[dk]++;
        if (gt.color.has_value()) edgeColorHint.try_emplace(dk, gt.color);
      }
    }

    std::unordered_map<int, std::vector<int>> outAdj;
    size_t unmatchedCount = 0;
    for (const auto& [dk, cnt] : dirCount) {
      const uint32_t u = static_cast<uint32_t>(dk >> 32);
      const uint32_t v = static_cast<uint32_t>(dk & 0xFFFFFFFFu);
      const auto revIt = dirCount.find(packDirectedEdge(v, u));
      const int revCnt = (revIt != dirCount.end()) ? revIt->second : 0;
      if (cnt > revCnt) {
        const int rem = cnt - revCnt;
        auto& vec = outAdj[static_cast<int>(u)];
        for (int r = 0; r < rem; ++r) {
          vec.push_back(static_cast<int>(v));
          unmatchedCount++;
        }
      }
    }

    if (unmatchedCount == 0) {
      // Closed component fast path: compact to local vertices & emit directly
      touchedGlobal.clear();
      std::vector<Vector3d> compVerts;
      std::vector<RepairTri> compTris;
      compTris.reserve(bfsQueue.size());
      auto internLocal = [&](int gv) -> int {
        if (globalToLocal[gv] < 0) {
          globalToLocal[gv] = static_cast<int>(compVerts.size());
          compVerts.push_back(weldedVerts[gv]);
          touchedGlobal.push_back(gv);
        }
        return globalToLocal[gv];
      };
      for (uint32_t ti : bfsQueue) {
        RepairTri lt = tris[ti];
        lt.v[0] = internLocal(lt.v[0]);
        lt.v[1] = internLocal(lt.v[1]);
        lt.v[2] = internLocal(lt.v[2]);
        compTris.push_back(lt);
      }
      for (int gv : touchedGlobal) globalToLocal[gv] = -1;
      finishClosedComponent(compVerts, compTris, compArea);
      continue;
    }

    // Skip purely flat 2D decal/silkscreen sheets (<= 2 micron out-of-plane extent)
    double maxArea2 = 0.0;
    Vector3d planePt = weldedVerts[tris[bfsQueue[0]].v[0]];
    Vector3d planeNormal(0.0, 0.0, 1.0);
    for (uint32_t ti : bfsQueue) {
      const RepairTri& gt = tris[ti];
      const Vector3d n =
        (weldedVerts[gt.v[1]] - weldedVerts[gt.v[0]]).cross(weldedVerts[gt.v[2]] - weldedVerts[gt.v[0]]);
      const double a2 = n.norm();
      if (a2 > maxArea2) {
        maxArea2 = a2;
        planePt = weldedVerts[gt.v[0]];
        planeNormal = n / a2;
      }
    }
    if (maxArea2 <= 1e-12) continue;
    double maxPlaneDev = 0.0;
    for (int gv : compVertIds) {
      maxPlaneDev = std::max(maxPlaneDev, std::abs((weldedVerts[gv] - planePt).dot(planeNormal)));
      if (maxPlaneDev > 2e-3) break;
    }
    if (maxPlaneDev <= 2e-3) {
      skippedDecalArea += compArea;
      continue;
    }

    // Extract simple directed boundary cycles in GLOBAL vertex indices
    std::vector<std::vector<int>> loops;
    std::vector<int> trail;
    std::unordered_map<int, int> posInTrail;
    bool openChainFailed = false;

    for (auto& [startV, vec] : outAdj) {
      while (!vec.empty() && !openChainFailed) {
        trail.clear();
        posInTrail.clear();
        int cur = startV;
        posInTrail[cur] = 0;
        trail.push_back(cur);

        while (!trail.empty()) {
          cur = trail.back();
          auto adjIt = outAdj.find(cur);
          if (adjIt == outAdj.end() || adjIt->second.empty()) {
            openChainFailed = true;
            break;
          }
          const int nxt = adjIt->second.back();
          adjIt->second.pop_back();
          auto pit = posInTrail.find(nxt);
          if (pit != posInTrail.end()) {
            const int loopStart = pit->second;
            std::vector<int> loop(trail.begin() + loopStart, trail.end());
            for (size_t k = loopStart + 1; k < trail.size(); ++k) {
              posInTrail.erase(trail[k]);
            }
            trail.resize(loopStart + 1);
            if (loop.size() >= 3) {
              loops.push_back(std::move(loop));
            }
            if (trail.size() == 1) {
              auto tIt = outAdj.find(trail[0]);
              if (tIt == outAdj.end() || tIt->second.empty()) {
                posInTrail.erase(trail[0]);
                trail.clear();
              }
            }
          } else {
            posInTrail[nxt] = static_cast<int>(trail.size());
            trail.push_back(nxt);
          }
        }
      }
      if (openChainFailed) break;
    }
    if (openChainFailed) continue;

    const size_t openIdx = openComps.size();
    std::unordered_set<int> boundaryVerts;
    for (const auto& lp : loops) {
      for (int vi : lp) boundaryVerts.insert(vi);
    }
    OpenCompData oc;
    oc.has_interior_verts = (compVertIds.size() > boundaryVerts.size());
    oc.comp_area = compArea;
    oc.global_tris.reserve(bfsQueue.size());
    for (uint32_t ti : bfsQueue) oc.global_tris.push_back(tris[ti]);
    openComps.push_back(std::move(oc));

    for (auto& lp : loops) {
      std::optional<Color4f> capColor;
      const size_t k = lp.size();
      for (size_t i = 0; i < k && !capColor.has_value(); ++i) {
        const auto hit = edgeColorHint.find(
          packDirectedEdge(static_cast<uint32_t>(lp[i]), static_cast<uint32_t>(lp[(i + 1) % k])));
        if (hit != edgeColorHint.end()) capColor = hit->second;
      }
      BoundingBox loopBb;
      Vector3d centroid = Vector3d::Zero();
      for (int vi : lp) {
        loopBb.extend(weldedVerts[vi]);
        centroid += weldedVerts[vi];
      }
      centroid /= static_cast<double>(k);
      const double loopDiag = loopBb.isNull() ? 0.0 : loopBb.sizes().norm();

      // Newell normal of loop
      Vector3d lNorm = Vector3d::Zero();
      for (size_t i = 0; i < k; ++i) {
        const Vector3d& a = weldedVerts[lp[i]];
        const Vector3d& b = weldedVerts[lp[(i + 1) % k]];
        lNorm.x() += (a.y() - b.y()) * (a.z() + b.z());
        lNorm.y() += (a.z() - b.z()) * (a.x() + b.x());
        lNorm.z() += (a.x() - b.x()) * (a.y() + b.y());
      }
      bool isPlanar = false;
      Vector3d canonN(0.0, 0.0, 1.0);
      double canonD = 0.0;
      const double ln = lNorm.norm();
      if (ln > 1e-10) {
        canonN = lNorm / ln;
        double dev = 0.0;
        for (int vi : lp) {
          dev = std::max(dev, std::abs((weldedVerts[vi] - centroid).dot(canonN)));
        }
        if (dev <= std::max(0.05, 0.015 * loopDiag)) {
          isPlanar = true;
          canonD = canonN.dot(centroid);
          bool flip = false;
          if (std::abs(canonN.x()) > 1e-4) flip = (canonN.x() < 0.0);
          else if (std::abs(canonN.y()) > 1e-4) flip = (canonN.y() < 0.0);
          else flip = (canonN.z() < 0.0);
          if (flip) {
            canonN = -canonN;
            canonD = -canonD;
          }
        }
      }

      OpenLoopData old;
      old.comp_idx = openIdx;
      old.verts = std::move(lp);
      old.color = capColor;
      old.is_planar = isPlanar;
      old.canon_n = canonN;
      old.canon_d = canonD;
      old.loop_diag = loopDiag;
      old.loop_area = 0.5 * ln;
      openLoops.push_back(std::move(old));
    }
  }

  // Stitch coplanar loop groups across open components using Manifold::TriangulateIdx so
  // nested outer walls + inner bores (e.g., gear splines & wheels) seal cleanly without plugging bores!
  if (!openComps.empty()) {
    std::vector<RepairTri> capTrisPool;
    const double kSlitMaxWidth = std::max(0.25, diag * 0.005);

    auto makePlaneBasis = [](const Vector3d& n, Vector3d& u, Vector3d& v) {
      const Vector3d seedAx =
        (std::abs(n.x()) < 0.9) ? Vector3d(1.0, 0.0, 0.0) : Vector3d(0.0, 1.0, 0.0);
      u = n.cross(seedAx).normalized();
      v = n.cross(u).normalized();
    };

    auto pointInPoly2d = [](const Eigen::Vector2d& pt,
                            const std::vector<Eigen::Vector2d>& poly) -> bool {
      bool inside = false;
      const size_t n = poly.size();
      for (size_t i = 0, j = n - 1; i < n; j = i++) {
        const double yi = poly[i].y(), yj = poly[j].y();
        const bool intersect =
          ((yi > pt.y()) != (yj > pt.y())) &&
          (pt.x() < (poly[j].x() - poly[i].x()) * (pt.y() - yi) / ((yj - yi) + 0.0) + poly[i].x());
        if (intersect) inside = !inside;
      }
      return inside;
    };

    // Group planar loops by coplanarity
    struct PlaneGroup {
      Vector3d n;
      double d = 0.0;
      std::vector<size_t> loop_idxs;
    };
    std::vector<PlaneGroup> planeGroups;
    for (size_t li = 0; li < openLoops.size(); ++li) {
      if (!openLoops[li].is_planar) continue;
      bool placed = false;
      for (auto& pg : planeGroups) {
        if (pg.n.dot(openLoops[li].canon_n) > 0.999 && std::abs(pg.d - openLoops[li].canon_d) <= 0.05) {
          pg.loop_idxs.push_back(li);
          placed = true;
          break;
        }
      }
      if (!placed) {
        planeGroups.push_back({openLoops[li].canon_n, openLoops[li].canon_d, {li}});
      }
    }

    auto flipOpenComponent = [&](size_t compIdx) {
      for (auto& gt : openComps[compIdx].global_tris) {
        std::swap(gt.v[1], gt.v[2]);
      }
      for (auto& ol : openLoops) {
        if (ol.comp_idx == compIdx) {
          std::reverse(ol.verts.begin(), ol.verts.end());
        }
      }
      openComps[compIdx].orientation_locked = true;
    };

    std::vector<size_t> singleLoopCompCount(openComps.size(), 0);
    for (const auto& pg : planeGroups) {
      if (pg.loop_idxs.size() == 1 && openLoops[pg.loop_idxs[0]].verts.size() > 4) {
        singleLoopCompCount[openLoops[pg.loop_idxs[0]].comp_idx]++;
      }
    }

    for (auto& pg : planeGroups) {
      if (pg.loop_idxs.empty()) continue;
      if (pg.loop_idxs.size() == 1) {
        auto& onlyOl = openLoops[pg.loop_idxs[0]];
        // Never cap a pure unclosed single-wall tube/bore (zero interior vertices, open at >= 2 ends)
        if (onlyOl.verts.size() > 4 && singleLoopCompCount[onlyOl.comp_idx] >= 2 &&
            !openComps[onlyOl.comp_idx].has_interior_verts) {
          onlyOl.consumed = true;
          continue;
        }
        auto& oc = openComps[onlyOl.comp_idx];
        if (oc.comp_area > 0.0 && oc.single_cap_area + onlyOl.loop_area > 0.05 * oc.comp_area) {
          onlyOl.consumed = true;
          continue;
        }
        oc.single_cap_area += onlyOl.loop_area;
      }
      Vector3d u, v;
      makePlaneBasis(pg.n, u, v);

      const size_t m = pg.loop_idxs.size();
      struct ProjLoop {
        size_t loop_idx = 0;
        std::vector<Eigen::Vector2d> pts;
        double area2 = 0.0;
        int depth = 0;
      };
      std::vector<ProjLoop> projs(m);
      auto buildProj = [&](size_t pi) {
        const auto& ol = openLoops[pg.loop_idxs[pi]];
        const size_t k = ol.verts.size();
        projs[pi].loop_idx = pg.loop_idxs[pi];
        projs[pi].pts.resize(k);
        // Cap winding is reversed relative to boundary u->v: rev[i] = ol.verts[k - 1 - i]
        for (size_t i = 0; i < k; ++i) {
          const Vector3d& wp = weldedVerts[ol.verts[k - 1 - i]];
          projs[pi].pts[i] = Eigen::Vector2d(wp.dot(u), wp.dot(v));
        }
        double a2 = 0.0;
        for (size_t i = 0; i < k; ++i) {
          const auto& p0 = projs[pi].pts[i];
          const auto& p1 = projs[pi].pts[(i + 1) % k];
          a2 += p0.x() * p1.y() - p1.x() * p0.y();
        }
        projs[pi].area2 = a2;
      };
      for (size_t pi = 0; pi < m; ++pi) buildProj(pi);

      // Compute nesting depth per loop
      size_t largestRootPi = 0;
      double largestRootArea = -1.0;
      for (size_t pi = 0; pi < m; ++pi) {
        int depth = 0;
        const Eigen::Vector2d testPt = projs[pi].pts[0];
        const double absA = std::abs(projs[pi].area2);
        for (size_t pj = 0; pj < m; ++pj) {
          if (pj == pi) continue;
          if (std::abs(projs[pj].area2) > absA * 1.0001 && pointInPoly2d(testPt, projs[pj].pts)) {
            depth++;
          }
        }
        projs[pi].depth = depth;
        if (depth == 0 && absA > largestRootArea) {
          largestRootArea = absA;
          largestRootPi = pi;
        }
      }

      // Choose cap plane orientation (+canonN or -canonN) so largest outer loop has positive CCW cap
      // winding
      if (projs[largestRootPi].area2 < 0.0) {
        pg.n = -pg.n;
        v = -v;
        for (auto& pr : projs) {
          for (auto& pt : pr.pts) pt.y() = -pt.y();
          pr.area2 = -pr.area2;
        }
      }
      openComps[openLoops[projs[largestRootPi].loop_idx].comp_idx].orientation_locked = true;

      // Ensure every other component in this plane group matches its nesting parity
      for (size_t pi = 0; pi < m; ++pi) {
        const size_t cIdx = openLoops[projs[pi].loop_idx].comp_idx;
        const bool wantCCW = (projs[pi].depth % 2 == 0);
        const bool isCCW = (projs[pi].area2 >= 0.0);
        if (isCCW != wantCCW && !openComps[cIdx].orientation_locked) {
          flipOpenComponent(cIdx);
          buildProj(pi);
        } else {
          openComps[cIdx].orientation_locked = true;
        }
      }

      std::optional<Color4f> grpColor;
      for (size_t pi = 0; pi < m && !grpColor.has_value(); ++pi) {
        grpColor = openLoops[projs[pi].loop_idx].color;
      }

      manifold::PolygonsIdx polysIdx;
      std::unordered_set<uint64_t> expectedCapEdges;
      for (size_t pi = 0; pi < m; ++pi) {
        const auto& ol = openLoops[projs[pi].loop_idx];
        const size_t k = ol.verts.size();
        const bool wantCCW = (projs[pi].depth % 2 == 0);
        const bool isCCW = (projs[pi].area2 >= 0.0);
        if (k < 3 || std::abs(projs[pi].area2) < 1e-8) continue;
        // Skip only if locked component STILL violently disagrees in multi-contour group
        if (m > 1 && isCCW != wantCCW) continue;

        manifold::SimplePolygonIdx sp;
        sp.reserve(k);
        for (size_t i = 0; i < k; ++i) {
          const int gv = ol.verts[k - 1 - i];
          const int gvNext = ol.verts[k - 1 - ((i + 1) % k)];
          expectedCapEdges.insert(
            packDirectedEdge(static_cast<uint32_t>(gv), static_cast<uint32_t>(gvNext)));
          sp.push_back(
            manifold::PolyVert{manifold::vec2(projs[pi].pts[i].x(), projs[pi].pts[i].y()), gv});
        }
        polysIdx.push_back(std::move(sp));
        openLoops[projs[pi].loop_idx].consumed = true;
      }

      if (!polysIdx.empty()) {
        std::vector<manifold::ivec3> capTris;
        try {
          capTris = manifold::TriangulateIdx(polysIdx, 1e-6);
        } catch (...) {
          capTris.clear();
        }
        if (!capTris.empty()) {
          for (const auto& ct : capTris) {
            if (ct.x == ct.y || ct.y == ct.z || ct.z == ct.x) continue;
            capTrisPool.push_back({{ct.x, ct.y, ct.z}, grpColor});
          }
        }
      }
    }

    // Fallback handling for any non-planar or unconsumed remaining loops
    for (auto& ol : openLoops) {
      if (ol.consumed) continue;
      auto& oc = openComps[ol.comp_idx];
      if (oc.comp_area > 0.0 && oc.single_cap_area + ol.loop_area > 0.05 * oc.comp_area) {
        continue;
      }
      oc.single_cap_area += ol.loop_area;
      const auto& loop = ol.verts;
      const size_t k = loop.size();
      if (k == 3) {
        capTrisPool.push_back({{loop[0], loop[2], loop[1]}, ol.color});
      } else if (k == 4) {
        capTrisPool.push_back({{loop[0], loop[3], loop[2]}, ol.color});
        capTrisPool.push_back({{loop[0], loop[2], loop[1]}, ol.color});
      } else {
        double maxMinNonAdj = 0.0;
        for (size_t i = 0; i < k; ++i) {
          double bestD2 = std::numeric_limits<double>::infinity();
          for (size_t j = 0; j < k; ++j) {
            const size_t diff = (i < j) ? (j - i) : (i - j);
            if (diff <= 1 || diff + 1 >= k) continue;
            const double d2 = (weldedVerts[loop[i]] - weldedVerts[loop[j]]).squaredNorm();
            if (d2 < bestD2) bestD2 = d2;
          }
          if (std::isfinite(bestD2)) maxMinNonAdj = std::max(maxMinNonAdj, std::sqrt(bestD2));
        }
        if (maxMinNonAdj <= kSlitMaxWidth) {
          std::vector<int> rem = loop;
          while (rem.size() > 3) {
            size_t bestIdx = rem.size();
            double bestSpan = std::numeric_limits<double>::infinity();
            for (size_t i = 0; i < rem.size(); ++i) {
              const int a = rem[i];
              const int b = rem[(i + 1) % rem.size()];
              const int c = rem[(i + 2) % rem.size()];
              if (a == b || b == c || a == c) continue;
              const double span = (weldedVerts[c] - weldedVerts[a]).norm();
              if (span < bestSpan) {
                bestSpan = span;
                bestIdx = i;
              }
            }
            if (bestIdx >= rem.size()) break;
            const size_t rmPos = (bestIdx + 1) % rem.size();
            capTrisPool.push_back(
              {{rem[bestIdx], rem[(bestIdx + 2) % rem.size()], rem[rmPos]}, ol.color});
            rem.erase(rem.begin() + static_cast<std::ptrdiff_t>(rmPos));
          }
          if (rem.size() == 3) {
            capTrisPool.push_back({{rem[0], rem[2], rem[1]}, ol.color});
          }
        } else {
          // Best-fit Newell plane triangulation for curved open loops (never adds centroid vertex)
          Vector3d u, v;
          makePlaneBasis(ol.canon_n, u, v);
          manifold::SimplePolygonIdx sp;
          sp.reserve(k);
          double a2 = 0.0;
          std::vector<Eigen::Vector2d> pts(k);
          for (size_t i = 0; i < k; ++i) {
            const Vector3d& wp = weldedVerts[loop[k - 1 - i]];
            pts[i] = Eigen::Vector2d(wp.dot(u), wp.dot(v));
          }
          for (size_t i = 0; i < k; ++i) {
            a2 += pts[i].x() * pts[(i + 1) % k].y() - pts[(i + 1) % k].x() * pts[i].y();
          }
          if (a2 < 0.0) {
            for (auto& p : pts) p.y() = -p.y();
          }
          for (size_t i = 0; i < k; ++i) {
            sp.push_back(manifold::PolyVert{manifold::vec2(pts[i].x(), pts[i].y()), loop[k - 1 - i]});
          }
          try {
            const auto tris2d = manifold::TriangulateIdx({sp}, 1e-6);
            for (const auto& ct : tris2d) {
              if (ct.x == ct.y || ct.y == ct.z || ct.z == ct.x) continue;
              if (a2 < 0.0) capTrisPool.push_back({{ct.x, ct.z, ct.y}, ol.color});
              else capTrisPool.push_back({{ct.x, ct.y, ct.z}, ol.color});
            }
          } catch (...) {
          }
        }
      }
    }

    // Merge all open components + stitched caps and re-extract closed manifold shells
    std::vector<RepairTri> stitchedTris;
    for (const auto& oc : openComps) {
      stitchedTris.insert(stitchedTris.end(), oc.global_tris.begin(), oc.global_tris.end());
    }
    stitchedTris.insert(stitchedTris.end(), capTrisPool.begin(), capTrisPool.end());

    std::unordered_map<uint64_t, std::pair<uint32_t, std::array<uint32_t, 2>>> sEdgeInc;
    sEdgeInc.reserve(stitchedTris.size() * 2);
    for (uint32_t ti = 0; ti < static_cast<uint32_t>(stitchedTris.size()); ++ti) {
      const auto& t = stitchedTris[ti];
      for (int e = 0; e < 3; ++e) {
        const uint64_t ek =
          packUndirectedEdge(static_cast<uint32_t>(t.v[e]), static_cast<uint32_t>(t.v[(e + 1) % 3]));
        auto& slot = sEdgeInc[ek];
        if (slot.first < 2) slot.second[slot.first] = ti;
        slot.first++;
      }
    }
    std::vector<uint8_t> sVis(stitchedTris.size(), 0);
    for (uint32_t seed = 0; seed < static_cast<uint32_t>(stitchedTris.size()); ++seed) {
      if (sVis[seed]) continue;
      sVis[seed] = 1;
      bfsQueue.clear();
      bfsQueue.push_back(seed);
      for (size_t qPos = 0; qPos < bfsQueue.size(); ++qPos) {
        const uint32_t curTi = bfsQueue[qPos];
        const RepairTri curT = stitchedTris[curTi];
        for (int e = 0; e < 3; ++e) {
          const int u = curT.v[e];
          const int v = curT.v[(e + 1) % 3];
          const auto& slot =
            sEdgeInc[packUndirectedEdge(static_cast<uint32_t>(u), static_cast<uint32_t>(v))];
          if (slot.first != 2) continue;
          const uint32_t nbTi = (slot.second[0] == curTi) ? slot.second[1] : slot.second[0];
          if (sVis[nbTi]) continue;
          sVis[nbTi] = 1;
          if (hasDirectedEdge(stitchedTris[nbTi], u, v)) {
            std::swap(stitchedTris[nbTi].v[1], stitchedTris[nbTi].v[2]);
          }
          bfsQueue.push_back(nbTi);
        }
      }

      std::unordered_map<uint64_t, int> dc;
      for (uint32_t ti : bfsQueue) {
        const auto& t = stitchedTris[ti];
        for (int e = 0; e < 3; ++e) {
          dc[packDirectedEdge(static_cast<uint32_t>(t.v[e]), static_cast<uint32_t>(t.v[(e + 1) % 3]))]++;
        }
      }
      bool balanced = true;
      for (const auto& [dk, cnt] : dc) {
        const auto revIt = dc.find(
          packDirectedEdge(static_cast<uint32_t>(dk & 0xFFFFFFFFu), static_cast<uint32_t>(dk >> 32)));
        if (revIt == dc.end() || revIt->second != cnt) {
          balanced = false;
          break;
        }
      }
      if (!balanced) continue;

      touchedGlobal.clear();
      std::vector<Vector3d> compVerts;
      std::vector<RepairTri> compTris;
      compTris.reserve(bfsQueue.size());
      double compArea = 0.0;
      auto internLocal = [&](int gv) -> int {
        if (globalToLocal[gv] < 0) {
          globalToLocal[gv] = static_cast<int>(compVerts.size());
          compVerts.push_back(weldedVerts[gv]);
          touchedGlobal.push_back(gv);
        }
        return globalToLocal[gv];
      };
      for (uint32_t ti : bfsQueue) {
        RepairTri lt = stitchedTris[ti];
        compArea += 0.5 * (weldedVerts[lt.v[1]] - weldedVerts[lt.v[0]])
                            .cross(weldedVerts[lt.v[2]] - weldedVerts[lt.v[0]])
                            .norm();
        lt.v[0] = internLocal(lt.v[0]);
        lt.v[1] = internLocal(lt.v[1]);
        lt.v[2] = internLocal(lt.v[2]);
        compTris.push_back(lt);
      }
      for (int gv : touchedGlobal) globalToLocal[gv] = -1;
      finishClosedComponent(compVerts, compTris, compArea);
    }
  }

  outInputNonDecalArea = std::max(0.0, totalInputArea - skippedDecalArea);
  if (validManifolds.empty()) return nullptr;
  manifold::Manifold combined = (validManifolds.size() == 1) ? std::move(validManifolds[0])
                                                             : manifold::Manifold::BatchBoolean(
                                                                 validManifolds, manifold::OpType::Add);
  if (combined.Status() != Error::NoError || combined.IsEmpty()) return nullptr;
  return std::make_shared<ManifoldGeometry>(combined, allOriginalIDs, allOriginalIDToColor);
}

std::shared_ptr<ManifoldGeometry> tryRepairPolySetForManifold(const PolySet& ps)
{
  if (ps.indices.empty() || ps.vertices.empty()) return nullptr;
  const BoundingBox bbox = ps.getBoundingBox();
  const double diag = bbox.isNull() ? 100.0 : std::max(1e-3, bbox.sizes().norm());
  const double tolFine = std::clamp(diag * 1e-5, 1e-6, 2.5e-3);
  const double tolCoarse = std::clamp(diag * 2e-4, 5e-3, 0.025);

  double nonDecal1 = 0.0, out1 = 0.0;
  auto res1 = tryRepairPolySetForManifoldWithTol(ps, tolFine, nonDecal1, out1);
  if (res1 && (nonDecal1 <= 1e-3 || out1 >= 0.85 * nonDecal1)) {
    return res1;
  }

  if (tolCoarse > tolFine * 1.5) {
    double nonDecal2 = 0.0, out2 = 0.0;
    auto res2 = tryRepairPolySetForManifoldWithTol(ps, tolCoarse, nonDecal2, out2);
    if (res2 && out2 > out1) {
      if (nonDecal2 > 1e-3 && out2 < 0.85 * nonDecal2) {
        LOG(message_group::Warning, "Mesh manifold repair dropped %1$.1f%% of non-decal surface area",
            100.0 * (1.0 - out2 / nonDecal2));
      }
      return res2;
    }
  }

  if (res1 && nonDecal1 > 1e-3 && out1 < 0.85 * nonDecal1) {
    LOG(message_group::Warning, "Mesh manifold repair dropped %1$.1f%% of non-decal surface area",
        100.0 * (1.0 - out1 / nonDecal1));
  }
  return res1;
}

}  // namespace

namespace ManifoldUtils {

const char *statusToString(Error status)
{
  switch (status) {
  case Error::NoError:                      return "NoError";
  case Error::NonFiniteVertex:              return "NonFiniteVertex";
  case Error::NotManifold:                  return "NotManifold";
  case Error::VertexOutOfBounds:            return "VertexOutOfBounds";
  case Error::PropertiesWrongLength:        return "PropertiesWrongLength";
  case Error::MissingPositionProperties:    return "MissingPositionProperties";
  case Error::MergeVectorsDifferentLengths: return "MergeVectorsDifferentLengths";
  case Error::MergeIndexOutOfBounds:        return "MergeIndexOutOfBounds";
  case Error::TransformWrongLength:         return "TransformWrongLength";
  case Error::RunIndexWrongLength:          return "RunIndexWrongLength";
  case Error::FaceIDWrongLength:            return "FaceIDWrongLength";
  default:                                  return "unknown";
  }
}

std::shared_ptr<ManifoldGeometry> createManifoldFromPolySet(const PolySet& ps)
{
  // 1. If the PolySet is already manifold, we should be able to build a Manifold object directly
  // (through using manifold::Mesh).
  // We need to make sure our PolySet is triangulated before doing that.
  // Note: We currently don't have a way of directly checking if a PolySet is manifold,
  // so we just try converting to a Manifold object and check its status.
  std::unique_ptr<const PolySet> triangulated;
  if (!ps.isTriangular()) {
    triangulated = PolySetUtils::tessellate_faces(ps);
  }
  const PolySet& triangle_set = ps.isTriangular() ? ps : *triangulated;

  // Note: This function also performs a merge if the first attempt fails.
  auto mani = createManifoldFromTriangularPolySet(triangle_set);
  if (mani->getManifold().Status() == Error::NoError) {
    return mani;
  }

  if (auto fastRepaired = tryRepairPolySetForManifold(triangle_set)) {
    return fastRepaired;
  }

  LOG(message_group::Warning,
      "PolySet -> Manifold conversion failed: %1$s\n"
      "Trying to repair and reconstruct mesh..",
      ManifoldUtils::statusToString(mani->getManifold().Status()));

  // 2. If the PolySet couldn't be converted into a Manifold object, let's try to repair it.
  // We currently have to utilize some CGAL functions to do this.
#ifdef ENABLE_CGAL
  try {
    PolySet psq(ps);
    std::vector<Vector3d> points3d;
    psq.quantizeVertices(&points3d);
    auto ps_tri = PolySetUtils::tessellate_faces(psq);

    CGAL_DoubleMesh m;

    if (ps_tri->isConvex()) {
      using K = CGAL::Epick;
      // Collect point cloud
      std::vector<K::Point_3> points(points3d.size());
      for (size_t i = 0, n = points3d.size(); i < n; i++) {
        points[i] = CGALUtils::vector_convert<K::Point_3>(points3d[i]);
      }
      if (points.size() <= 3) return std::make_shared<ManifoldGeometry>();

      // Apply hull
      CGAL::Surface_mesh<CGAL::Point_3<K>> r;
      CGAL::convex_hull_3(points.begin(), points.end(), r);
      CGALUtils::copyMesh(r, m);
    } else {
      m = CGALUtils::repairPolySet(*ps_tri);
    }

    if (!ps_tri->isConvex()) {
      if (CGALUtils::isClosed(m)) {
        CGALUtils::orientToBoundAVolume(m);
      } else {
        LOG(message_group::Error, "[manifold] Input mesh is not closed!");
      }
    }

    auto geom = createManifoldFromSurfaceMesh(m);
    // TODO: preserve color if polyset is fully monochrome, or maybe pass colors around in surface mesh?
    return geom;
  } catch (const std::exception& e) {
    LOG(message_group::Error, "[manifold] CGAL error: %1$s", e.what());
  }
#endif
  return std::make_shared<ManifoldGeometry>();
}

std::shared_ptr<const ManifoldGeometry> createManifoldFromGeometry(
  const std::shared_ptr<const Geometry>& geom)
{
  if (auto mani = std::dynamic_pointer_cast<const ManifoldGeometry>(geom)) {
    return mani;
  }
  if (auto ps = PolySetUtils::getGeometryAsPolySet(geom)) {
    return createManifoldFromPolySet(*ps);
  }
  return nullptr;
}

std::shared_ptr<const ManifoldGeometry> createManifoldFromGeometryFast(
  const std::shared_ptr<const Geometry>& geom)
{
  if (auto mani = std::dynamic_pointer_cast<const ManifoldGeometry>(geom)) {
    return mani;
  }
  if (auto ps = PolySetUtils::getGeometryAsPolySet(geom)) {
    std::unique_ptr<const PolySet> triangulated;
    if (!ps->isTriangular()) {
      triangulated = PolySetUtils::tessellate_faces(*ps);
    }
    const PolySet& triangle_set = ps->isTriangular() ? *ps : *triangulated;
    auto mani = createManifoldFromTriangularPolySet(triangle_set);
    if (mani && mani->getManifold().Status() == Error::NoError && !mani->isEmpty()) {
      return mani;
    }
  }
  return nullptr;
}

Polygon2d polygonsToPolygon2d(const manifold::Polygons& polygons)
{
  Polygon2d poly2d;
  for (const auto& polygon : polygons) {
    Outline2d outline;
    for (const auto& v : polygon) {
      outline.vertices.emplace_back(v[0], v[1]);
    }
    poly2d.addOutline(std::move(outline));
  }
  return poly2d;
}

std::unique_ptr<PolySet> createTriangulatedPolySetFromPolygon2d(const Polygon2d& polygon2d)
{
  auto polyset = std::make_unique<PolySet>(2);
  polyset->setTriangular(true);

  manifold::Polygons polygons;
  for (const auto& outline : polygon2d.outlines()) {
    manifold::SimplePolygon simplePolygon;
    for (const auto& vertex : outline.vertices) {
      polyset->vertices.emplace_back(vertex[0], vertex[1], 0.0);
      simplePolygon.emplace_back(vertex[0], vertex[1]);
    }
    polygons.push_back(std::move(simplePolygon));
  }

  const auto triangles = manifold::Triangulate(polygons);

  for (const auto& triangle : triangles) {
    polyset->indices.push_back({triangle[0], triangle[1], triangle[2]});
  }
  return polyset;
}

template <class SurfaceMesh>
std::shared_ptr<ManifoldGeometry> createManifoldFromSurfaceMesh(const SurfaceMesh& tm)
{
  using vertex_descriptor = typename SurfaceMesh::Vertex_index;

  manifold::MeshGL64 meshgl;

  meshgl.numProp = 3;
  meshgl.vertProperties.resize(tm.number_of_vertices() * 3);
  for (vertex_descriptor vd : tm.vertices()) {
    const auto& v = tm.point(vd);
    meshgl.vertProperties[3 * vd] = v.x();
    meshgl.vertProperties[3 * vd + 1] = v.y();
    meshgl.vertProperties[3 * vd + 2] = v.z();
  }

  meshgl.triVerts.reserve(tm.number_of_faces() * 3);
  for (const auto& f : tm.faces()) {
    size_t idx[3];
    size_t i = 0;
    for (vertex_descriptor vd : vertices_around_face(tm.halfedge(f), tm)) {
      if (i >= 3) break;
      idx[i++] = vd;
    }
    if (i < 3) continue;
    for (size_t j : {0, 1, 2}) meshgl.triVerts.emplace_back(idx[j]);
  }

  assert((meshgl.triVerts.size() == tm.number_of_faces() * 3) || !"Mesh was not triangular!");

  auto mani = manifold::Manifold(meshgl).AsOriginal();
  if (mani.Status() != Error::NoError) {
    LOG(message_group::Error, "[manifold] Surface_mesh -> Manifold conversion failed: %1$s",
        ManifoldUtils::statusToString(mani.Status()));
    return nullptr;
  }
  std::set<uint32_t> originalIDs;
  auto id = mani.OriginalID();
  if (id >= 0) {
    originalIDs.insert(id);
  }
  return std::make_shared<ManifoldGeometry>(mani, originalIDs);
}

template <class SurfaceMesh>
std::shared_ptr<SurfaceMesh> createSurfaceMeshFromManifold(const manifold::Manifold& mani)
{
  const auto meshgl = mani.GetMeshGL64();
  auto mesh = std::make_shared<SurfaceMesh>();
  mesh->reserve(meshgl.NumVert(), meshgl.NumTri() * 3, meshgl.NumTri());
  for (size_t i = 0; i < meshgl.NumVert(); i++) {
    const auto& v = meshgl.GetVertPos(i);
    mesh->add_vertex(typename SurfaceMesh::Point(v[0], v[1], v[2]));
  }
  for (size_t i = 0; i < meshgl.NumTri(); i++) {
    const auto& tri = meshgl.GetTriVerts(i);
    mesh->add_face(typename SurfaceMesh::Vertex_index(tri[0]),
                   typename SurfaceMesh::Vertex_index(tri[1]),
                   typename SurfaceMesh::Vertex_index(tri[2]));
  }
  return mesh;
}

#ifdef ENABLE_CGAL
template std::shared_ptr<ManifoldGeometry> createManifoldFromSurfaceMesh(
  const CGAL::Surface_mesh<CGAL::Point_3<CGAL::Epick>>& tm);
template std::shared_ptr<ManifoldGeometry> createManifoldFromSurfaceMesh(const CGAL_DoubleMesh& tm);
template std::shared_ptr<CGAL::Surface_mesh<manifold::vec3>>
createSurfaceMeshFromManifold<CGAL::Surface_mesh<manifold::vec3>>(const manifold::Manifold& mani);
template std::shared_ptr<CGAL::Surface_mesh<CGAL_Point_3>>
createSurfaceMeshFromManifold<CGAL::Surface_mesh<CGAL_Point_3>>(const manifold::Manifold& mani);
#endif

};  // namespace ManifoldUtils
