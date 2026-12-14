#include "geometry/nurbs/NurbsCage.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <map>
#include <numeric>
#include <sstream>
#include <string>
#include <vector>

namespace nurbs {

namespace {

constexpr double INF = NurbsSpec::SHARP;
using EdgeKey = NurbsSpec::EdgeKey;

struct Edge {
  int v0, v1;    // as first seen
  int f0 = -1;   // face that uses the edge as (v0 -> v1)
  int f1 = -1;   // second face, -1 for a boundary edge
  int dir0 = 0;  // +1 if f0 walks v0->v1, -1 otherwise
  int dir1 = 0;
  bool boundary() const { return f1 < 0; }
};

struct Topology {
  std::vector<Edge> edges;
  std::map<EdgeKey, int> index;
  std::vector<std::vector<int>> faceEdges;  // faceEdges[f][i]: edge face[i] -> face[i+1]
  std::vector<std::vector<int>> vertEdges;
  std::vector<std::vector<int>> vertFaces;
  std::string error;
};

std::string edgeName(int a, int b)
{
  std::ostringstream os;
  os << "(" << a << ", " << b << ")";
  return os.str();
}

Topology buildTopology(size_t nverts, const std::vector<Face>& faces)
{
  Topology t;
  t.faceEdges.resize(faces.size());
  t.vertEdges.resize(nverts);
  t.vertFaces.resize(nverts);
  for (size_t f = 0; f < faces.size(); f++) {
    const Face& face = faces[f];
    const size_t n = face.size();
    for (size_t i = 0; i < n; i++) {
      const int a = face[i], b = face[(i + 1) % n];
      const EdgeKey key = NurbsSpec::edgeKey(a, b);
      auto it = t.index.find(key);
      if (it == t.index.end()) {
        Edge e;
        e.v0 = a;
        e.v1 = b;
        e.f0 = static_cast<int>(f);
        e.dir0 = 1;
        t.index.emplace(key, static_cast<int>(t.edges.size()));
        t.faceEdges[f].push_back(static_cast<int>(t.edges.size()));
        t.vertEdges[a].push_back(static_cast<int>(t.edges.size()));
        t.vertEdges[b].push_back(static_cast<int>(t.edges.size()));
        t.edges.push_back(e);
      } else {
        Edge& e = t.edges[it->second];
        if (e.f1 >= 0) {
          if (t.error.empty()) t.error = "edge " + edgeName(a, b) + " is used by more than 2 faces";
        } else {
          e.f1 = static_cast<int>(f);
          e.dir1 = (a == e.v0) ? 1 : -1;
          if (e.dir1 == e.dir0 && t.error.empty()) {
            t.error = "faces next to edge " + edgeName(a, b) + " have inconsistent orientation";
          }
        }
        t.faceEdges[f].push_back(it->second);
      }
      t.vertFaces[a].push_back(static_cast<int>(f));
    }
  }
  return t;
}

// Sizes of the face groups around v, separated by edges for which isSharp() is true.
std::vector<int> sectorSizes(int v, const Topology& t, const std::function<bool(int)>& isSharp)
{
  const auto& vf = t.vertFaces[v];
  std::vector<int> parent(vf.size());
  std::iota(parent.begin(), parent.end(), 0);
  std::function<int(int)> find = [&](int i) { return parent[i] == i ? i : parent[i] = find(parent[i]); };
  auto local = [&](int f) { return static_cast<int>(std::find(vf.begin(), vf.end(), f) - vf.begin()); };
  for (int e : t.vertEdges[v]) {
    const Edge& ed = t.edges[e];
    if (ed.boundary() || isSharp(e)) continue;
    parent[find(local(ed.f0))] = find(local(ed.f1));
  }
  std::map<int, int> count;
  for (size_t i = 0; i < vf.size(); i++) count[find(static_cast<int>(i))]++;
  std::vector<int> sizes;
  for (const auto& [root, c] : count) sizes.push_back(c);
  return sizes;
}

// Corners derived from the cage: forced corners and vertices with 3 or more
// sharp edges. Two sharp edges use the crease rule, also when they enclose a
// single face: that face corner then rounds together with a smooth edge
// ending there (the profile of a rounded box edge).
std::vector<char> cageCorners(const NurbsCage& cage, const Topology& t)
{
  std::vector<char> corner(cage.points.size(), 0);
  for (size_t v = 0; v < cage.points.size(); v++) {
    if (t.vertEdges[v].empty()) continue;
    if (cage.spec.isCorner(static_cast<int>(v))) {
      corner[v] = 1;
      continue;
    }
    int ns = 0;
    for (int e : t.vertEdges[v]) {
      const Edge& ed = t.edges[e];
      if (ed.boundary() || std::isinf(cage.spec.creaseOf(ed.v0, ed.v1))) ns++;
    }
    if (ns >= 3) corner[v] = 1;
  }
  return corner;
}

struct Level {
  std::vector<Vector4d> P;  // homogeneous: (w*x, w*y, w*z, w)
  std::vector<Face> faces;
  std::vector<int> parent;
  std::map<EdgeKey, double> sharp;  // only edges with sharpness > 0
  std::vector<char> corner;
};

Level step(const Level& L)
{
  const Topology t = buildTopology(L.P.size(), L.faces);
  const size_t nv = L.P.size(), ne = t.edges.size(), nf = L.faces.size();

  auto edgeSharp = [&](int e) -> double {
    const Edge& ed = t.edges[e];
    if (ed.boundary()) return INF;
    auto it = L.sharp.find(NurbsSpec::edgeKey(ed.v0, ed.v1));
    return it == L.sharp.end() ? 0.0 : it->second;
  };

  std::vector<Vector4d> facePt(nf), edgePt(ne), vertPt(nv);
  for (size_t f = 0; f < nf; f++) {
    Vector4d sum = Vector4d::Zero();
    for (int v : L.faces[f]) sum += L.P[v];
    facePt[f] = sum / static_cast<double>(L.faces[f].size());
  }

  for (size_t e = 0; e < ne; e++) {
    const Edge& ed = t.edges[e];
    const Vector4d mid = (L.P[ed.v0] + L.P[ed.v1]) / 2.0;
    const double s = edgeSharp(static_cast<int>(e));
    if (s >= 1.0) {
      edgePt[e] = mid;
    } else {
      const Vector4d smooth = (L.P[ed.v0] + L.P[ed.v1] + facePt[ed.f0] + facePt[ed.f1]) / 4.0;
      edgePt[e] = (s <= 0.0) ? smooth : (1.0 - s) * smooth + s * mid;
    }
  }

  for (size_t v = 0; v < nv; v++) {
    const auto& ve = t.vertEdges[v];
    const size_t n = ve.size();
    if (n == 0) {
      vertPt[v] = L.P[v];
      continue;
    }
    std::vector<int> sharpEdges;
    bool boundary = false;
    double sharpSum = 0;
    bool anyInf = false;
    for (int e : ve) {
      const double s = edgeSharp(e);
      if (t.edges[e].boundary()) boundary = true;
      if (s > 0.0) {
        sharpEdges.push_back(e);
        if (std::isinf(s)) anyInf = true;
        else sharpSum += s;
      }
    }
    const size_t ns = sharpEdges.size();
    const bool isCorner = L.corner[v] || ns >= 3;
    const bool haveSmooth = !boundary && t.vertFaces[v].size() == n;

    Vector4d smooth = L.P[v];
    if (haveSmooth) {
      Vector4d Q = Vector4d::Zero(), R = Vector4d::Zero();
      for (int f : t.vertFaces[v]) Q += facePt[f];
      for (int e : ve) R += (L.P[t.edges[e].v0] + L.P[t.edges[e].v1]) / 2.0;
      Q /= static_cast<double>(n);
      R /= static_cast<double>(n);
      smooth = (Q + 2.0 * R + (static_cast<double>(n) - 3.0) * L.P[v]) / static_cast<double>(n);
    }
    if (!isCorner && ns < 2) {
      vertPt[v] = smooth;
      continue;
    }

    Vector4d sharpRule = L.P[v];
    if (!isCorner) {
      auto other = [&](int e) {
        return t.edges[e].v0 == static_cast<int>(v) ? t.edges[e].v1 : t.edges[e].v0;
      };
      sharpRule = (L.P[other(sharpEdges[0])] + 6.0 * L.P[v] + L.P[other(sharpEdges[1])]) / 8.0;
    }
    const double vs = (L.corner[v] || anyInf) ? INF : sharpSum / static_cast<double>(ns);
    if (vs >= 1.0 || !haveSmooth) vertPt[v] = sharpRule;
    else vertPt[v] = (1.0 - vs) * smooth + vs * sharpRule;
  }

  Level out;
  out.P.reserve(nv + ne + nf);
  out.P.insert(out.P.end(), vertPt.begin(), vertPt.end());
  out.P.insert(out.P.end(), edgePt.begin(), edgePt.end());
  out.P.insert(out.P.end(), facePt.begin(), facePt.end());

  for (size_t f = 0; f < nf; f++) {
    const Face& face = L.faces[f];
    const size_t n = face.size();
    for (size_t i = 0; i < n; i++) {
      const int eNext = t.faceEdges[f][i];
      const int ePrev = t.faceEdges[f][(i + n - 1) % n];
      out.faces.push_back({face[i], static_cast<int>(nv + eNext), static_cast<int>(nv + ne + f),
                           static_cast<int>(nv + ePrev)});
      out.parent.push_back(L.parent[f]);
    }
  }

  for (size_t e = 0; e < ne; e++) {
    const Edge& ed = t.edges[e];
    if (ed.boundary()) continue;  // child boundary edges stay boundary edges
    const double s = edgeSharp(static_cast<int>(e));
    if (s <= 0.0) continue;
    const double child = std::isinf(s) ? INF : s - 1.0;
    if (child <= 0.0) continue;
    const int mid = static_cast<int>(nv + e);
    out.sharp[NurbsSpec::edgeKey(ed.v0, mid)] = child;
    out.sharp[NurbsSpec::edgeKey(mid, ed.v1)] = child;
  }

  out.corner.assign(out.P.size(), 0);
  std::copy(L.corner.begin(), L.corner.end(), out.corner.begin());
  return out;
}

}  // namespace

std::string CageAnalysis::summary() const
{
  if (isExact()) return "NURBS limit surface is exact";
  std::ostringstream os;
  auto list = [&](const std::vector<int>& v) {
    os << "[";
    for (size_t i = 0; i < v.size() && i < 10; i++) os << (i ? ", " : "") << v[i];
    if (v.size() > 10) os << ", ...";
    os << "]";
  };
  os << "NURBS limit surface is approximated";
  if (!inexactVertices.empty()) {
    os << " at " << inexactVertices.size() << " vertices ";
    list(inexactVertices);
  }
  if (!nonQuadFaces.empty()) {
    os << (inexactVertices.empty() ? " at " : " and at ") << nonQuadFaces.size() << " non-quad faces ";
    list(nonQuadFaces);
  }
  return os.str();
}

std::string validate(const NurbsCage& cage)
{
  const NurbsSpec& spec = cage.spec;
  const int np = static_cast<int>(cage.points.size());
  if (spec.degree != 3) return "nurbs: only degree 3 is supported";
  if (spec.level < 0 || spec.level > 6) return "nurbs: level must be between 0 (auto) and 6";
  if (!(spec.default_crease >= 0.0)) return "nurbs: default_crease must be >= 0";

  for (size_t f = 0; f < cage.faces.size(); f++) {
    const Face& face = cage.faces[f];
    if (face.size() < 3) return "nurbs: face " + std::to_string(f) + " has less than 3 vertices";
    for (size_t i = 0; i < face.size(); i++) {
      if (face[i] < 0 || face[i] >= np)
        return "nurbs: face " + std::to_string(f) + " index out of range";
      for (size_t j = i + 1; j < face.size(); j++) {
        if (face[i] == face[j]) {
          return "nurbs: face " + std::to_string(f) + " uses vertex " + std::to_string(face[i]) +
                 " twice";
        }
      }
    }
  }

  const Topology t = buildTopology(cage.points.size(), cage.faces);
  if (!t.error.empty()) return "nurbs: " + t.error;

  for (const auto& [key, s] : spec.crease) {
    if (t.index.find(key) == t.index.end()) {
      return "nurbs: crease edge " + edgeName(key.first, key.second) +
             " is not an edge of the polyhedron";
    }
    if (!(s >= 0.0)) return "nurbs: crease of edge " + edgeName(key.first, key.second) + " must be >= 0";
  }
  for (const auto& [v, w] : spec.weight) {
    if (v < 0 || v >= np) return "nurbs: weight index " + std::to_string(v) + " out of range";
    if (!(w > 0.0) || std::isinf(w))
      return "nurbs: weight of vertex " + std::to_string(v) + " must be > 0";
  }
  for (int v : spec.corner) {
    if (v < 0 || v >= np) return "nurbs: corner index " + std::to_string(v) + " out of range";
  }
  return {};
}

CageAnalysis analyze(const NurbsCage& cage)
{
  CageAnalysis result;
  const Topology t = buildTopology(cage.points.size(), cage.faces);
  const std::vector<char> corner = cageCorners(cage, t);
  auto infSharp = [&](int e) {
    const Edge& ed = t.edges[e];
    return ed.boundary() || std::isinf(cage.spec.creaseOf(ed.v0, ed.v1));
  };

  for (size_t f = 0; f < cage.faces.size(); f++) {
    if (cage.faces[f].size() != 4) result.nonQuadFaces.push_back(static_cast<int>(f));
  }

  for (size_t v = 0; v < cage.points.size(); v++) {
    if (t.vertEdges[v].empty()) continue;
    int ns = 0;
    for (int e : t.vertEdges[v]) ns += infSharp(e) ? 1 : 0;
    const auto sizes = sectorSizes(static_cast<int>(v), t, infSharp);
    auto all = [&](int k) {
      return std::all_of(sizes.begin(), sizes.end(), [k](int s) { return s == k; });
    };

    bool exact;
    if (corner[v]) exact = all(1);
    else if (ns == 2) exact = all(2);
    else if (ns == 0) exact = t.vertEdges[v].size() == 4;
    else exact = false;  // dart: a crease ending inside a smooth region
    if (!exact) result.inexactVertices.push_back(static_cast<int>(v));
  }
  return result;
}

namespace {

Level runLevels(const NurbsCage& cage, int level)
{
  const Topology t = buildTopology(cage.points.size(), cage.faces);

  Level L;
  L.P.reserve(cage.points.size());
  for (size_t v = 0; v < cage.points.size(); v++) {
    const double w = cage.spec.weightOf(static_cast<int>(v));
    L.P.emplace_back(w * cage.points[v][0], w * cage.points[v][1], w * cage.points[v][2], w);
  }
  L.faces = cage.faces;
  L.parent.resize(cage.faces.size());
  std::iota(L.parent.begin(), L.parent.end(), 0);
  for (const Edge& ed : t.edges) {
    if (ed.boundary()) continue;
    const double s = cage.spec.creaseOf(ed.v0, ed.v1);
    if (s > 0.0) L.sharp[NurbsSpec::edgeKey(ed.v0, ed.v1)] = s;
  }
  L.corner = cageCorners(cage, t);

  for (int i = 0; i < level; i++) L = step(L);
  return L;
}

Vector3d cart(const Vector4d& p)
{
  return Vector3d(p[0] / p[3], p[1] / p[3], p[2] / p[3]);
}

using Curve = std::array<Vector4d, 4>;

}  // namespace

SubdivisionResult subdivide(const NurbsCage& cage, int level)
{
  Level L = runLevels(cage, level);
  SubdivisionResult result;
  result.points.reserve(L.P.size());
  for (const Vector4d& p : L.P) result.points.push_back(cart(p));
  result.faces = std::move(L.faces);
  result.parentFace = std::move(L.parent);
  return result;
}

std::vector<NurbsPatch> extractPatches(const NurbsCage& cage, int level)
{
  // After one step every face is a quad, so each face becomes one bicubic patch.
  const Level L = runLevels(cage, std::max(level, 1));
  const Topology t = buildTopology(L.P.size(), L.faces);
  const size_t nv = L.P.size(), nf = L.faces.size();

  auto edgeIndex = [&](int a, int b) { return t.index.at(NurbsSpec::edgeKey(a, b)); };
  auto edgeSharp = [&](int e) -> double {
    const Edge& ed = t.edges[e];
    if (ed.boundary()) return INF;
    auto it = L.sharp.find(NurbsSpec::edgeKey(ed.v0, ed.v1));
    return it == L.sharp.end() ? 0.0 : it->second;
  };
  auto otherEnd = [&](int e, int v) { return t.edges[e].v0 == v ? t.edges[e].v1 : t.edges[e].v0; };
  auto at = [&](int f, int k) {
    const Face& face = L.faces[f];
    const int n = static_cast<int>(face.size());
    return face[((k % n) + n) % n];
  };
  auto pos = [&](int f, int v) {
    const Face& face = L.faces[f];
    return static_cast<int>(std::find(face.begin(), face.end(), v) - face.begin());
  };
  auto across = [&](int f, int a, int b) {
    const Edge& ed = t.edges[edgeIndex(a, b)];
    return ed.f0 == f ? ed.f1 : ed.f0;
  };
  auto outer = [&](int g, int v, int w) {  // neighbour of v in face g that is not w
    const int k = pos(g, v);
    return at(g, k + 1) == w ? at(g, k - 1) : at(g, k + 1);
  };
  auto opposite = [&](int g, int v) { return at(g, pos(g, v) + 2); };

  // Vertex classification at the final level
  std::vector<std::vector<int>> sharpEdges(nv);
  std::vector<char> regular(nv, 0);
  for (size_t v = 0; v < nv; v++) {
    for (int e : t.vertEdges[v]) {
      if (edgeSharp(e) > 0.0) sharpEdges[v].push_back(e);
    }
    regular[v] =
      !L.corner[v] && sharpEdges[v].empty() && t.vertEdges[v].size() == 4 && t.vertFaces[v].size() == 4;
  }

  // Limit positions (homogeneous) and normals, used where no exact patch exists
  std::vector<Vector4d> limit(nv);
  std::vector<Vector3d> normal(nv, Vector3d::Zero());
  for (size_t v = 0; v < nv; v++) {
    const int vi = static_cast<int>(v);
    const size_t ns = sharpEdges[v].size();
    const size_t n = t.vertEdges[v].size();
    if (L.corner[v] || ns >= 3 || n == 0) {
      limit[v] = L.P[v];
    } else if (ns == 2) {
      limit[v] =
        (L.P[otherEnd(sharpEdges[v][0], vi)] + 4.0 * L.P[v] + L.P[otherEnd(sharpEdges[v][1], vi)]) / 6.0;
    } else if (t.vertFaces[v].size() == n) {
      Vector4d sumE = Vector4d::Zero(), sumF = Vector4d::Zero();
      for (int e : t.vertEdges[v]) sumE += L.P[otherEnd(e, vi)];
      for (int f : t.vertFaces[v]) sumF += L.P[opposite(f, vi)];
      const double dn = static_cast<double>(n);
      limit[v] = (dn * dn * L.P[v] + 4.0 * sumE + sumF) / (dn * (dn + 5.0));
    } else {
      limit[v] = L.P[v];
    }
    for (int f : t.vertFaces[v]) {
      const Vector3d d0 = cart(L.P[at(f, 2)]) - cart(L.P[at(f, 0)]);
      const Vector3d d1 = cart(L.P[at(f, 3)]) - cart(L.P[at(f, 1)]);
      normal[v] += d0.cross(d1);
    }
    if (normal[v].norm() > 0.0) normal[v].normalize();
  }

  // Boundary curves shared by both neighbour patches, stored from edge v0 to v1
  std::map<int, Curve> curves;
  // One value per vertex for all curves ending there: regular patches and
  // Hermite curves compute the same point with different rounding.
  std::map<int, Vector4d> cornerValue;
  auto canonical = [&](int v, const Vector4d& value) {
    return cornerValue.emplace(v, value).first->second;
  };
  auto storeCurve = [&](int a, int b, const Curve& curve) {
    const int e = edgeIndex(a, b);
    if (curves.count(e)) return;
    Curve c = curve;
    c[0] = canonical(a, c[0]);
    c[3] = canonical(b, c[3]);
    curves[e] = (t.edges[e].v0 == a) ? c : Curve{c[3], c[2], c[1], c[0]};
  };
  auto creaseNeighbour = [&](int v, int other) -> Vector4d {
    if (!L.corner[v] && sharpEdges[v].size() == 2) {
      for (int e : sharpEdges[v]) {
        if (otherEnd(e, v) != other) return L.P[otherEnd(e, v)];
      }
    }
    return 2.0 * L.P[v] - L.P[other];  // phantom point: clamped end
  };
  auto faceNormal = [&](int f) {
    const Vector3d d0 = cart(L.P[at(f, 2)]) - cart(L.P[at(f, 0)]);
    const Vector3d d1 = cart(L.P[at(f, 3)]) - cart(L.P[at(f, 1)]);
    return d0.cross(d1);
  };
  // At a vertex on a crease or corner the tangent plane differs per side:
  // use the faces next to edge e only. Smooth vertices use the full ring.
  auto sideNormal = [&](int v, int e) -> Vector3d {
    if (!L.corner[v] && sharpEdges[v].empty()) return normal[v];
    Vector3d n = faceNormal(t.edges[e].f0);
    if (!t.edges[e].boundary()) n += faceNormal(t.edges[e].f1);
    return n.norm() > 0.0 ? Vector3d(n.normalized()) : normal[v];
  };
  auto getCurve = [&](int a, int b) -> Curve {
    const int e = edgeIndex(a, b);
    if (!curves.count(e)) {
      Curve c;
      if (std::isinf(edgeSharp(e))) {
        // sharp crease: exact cubic B-spline curve along the crease
        const Vector4d pa = creaseNeighbour(a, b), nb = creaseNeighbour(b, a);
        c = {(pa + 4.0 * L.P[a] + L.P[b]) / 6.0, (2.0 * L.P[a] + L.P[b]) / 3.0,
             (L.P[a] + 2.0 * L.P[b]) / 3.0, (L.P[a] + 4.0 * L.P[b] + nb) / 6.0};
      } else {
        // Hermite from limit positions, tangents projected into the tangent planes
        const Vector3d xa = cart(limit[a]), xb = cart(limit[b]);
        const Vector3d d = xb - xa;
        const Vector3d na = sideNormal(a, e), nb = sideNormal(b, e);
        const Vector3d ta = d - d.dot(na) * na;
        const Vector3d tb = d - d.dot(nb) * nb;
        const double wa = limit[a][3], wb = limit[b][3];
        const double w1 = (2.0 * wa + wb) / 3.0, w2 = (wa + 2.0 * wb) / 3.0;
        const Vector3d p1 = xa + ta / 3.0, p2 = xb - tb / 3.0;
        c = {limit[a], Vector4d(w1 * p1[0], w1 * p1[1], w1 * p1[2], w1),
             Vector4d(w2 * p2[0], w2 * p2[1], w2 * p2[2], w2), limit[b]};
      }
      storeCurve(a, b, c);
    }
    const Curve& c = curves[e];
    return (t.edges[e].v0 == a) ? c : Curve{c[3], c[2], c[1], c[0]};
  };

  // Uniform cubic B-spline segment -> Bezier
  static const double M[4][4] = {{1.0 / 6, 4.0 / 6, 1.0 / 6, 0},
                                 {0, 4.0 / 6, 2.0 / 6, 0},
                                 {0, 2.0 / 6, 4.0 / 6, 0},
                                 {0, 1.0 / 6, 4.0 / 6, 1.0 / 6}};

  std::vector<std::array<std::array<Vector4d, 4>, 4>> bez(nf);
  std::vector<char> exact(nf, 0);

  // Pass 1: regular faces are exact bicubic pieces of the limit surface
  for (size_t f = 0; f < nf; f++) {
    const int fi = static_cast<int>(f);
    const int c0 = at(fi, 0), c1 = at(fi, 1), c2 = at(fi, 2), c3 = at(fi, 3);
    if (!(regular[c0] && regular[c1] && regular[c2] && regular[c3])) continue;
    int g[4][4];
    const int g01 = across(fi, c0, c1), g12 = across(fi, c1, c2);
    const int g23 = across(fi, c2, c3), g30 = across(fi, c3, c0);
    g[1][1] = c0;
    g[2][1] = c1;
    g[2][2] = c2;
    g[1][2] = c3;
    g[1][0] = outer(g01, c0, c1);
    g[2][0] = outer(g01, c1, c0);
    g[3][1] = outer(g12, c1, c2);
    g[3][2] = outer(g12, c2, c1);
    g[2][3] = outer(g23, c2, c3);
    g[1][3] = outer(g23, c3, c2);
    g[0][2] = outer(g30, c3, c0);
    g[0][1] = outer(g30, c0, c3);
    g[0][0] = opposite(across(g01, c0, g[1][0]), c0);
    g[3][0] = opposite(across(g01, c1, g[2][0]), c1);
    g[3][3] = opposite(across(g12, c2, g[3][2]), c2);
    g[0][3] = opposite(across(g23, c3, g[1][3]), c3);

    auto& B = bez[f];
    for (int a = 0; a < 4; a++) {
      for (int b = 0; b < 4; b++) {
        Vector4d sum = Vector4d::Zero();
        for (int i = 0; i < 4; i++) {
          for (int j = 0; j < 4; j++) sum += M[a][i] * M[b][j] * L.P[g[i][j]];
        }
        B[a][b] = sum;
      }
    }
    exact[f] = 1;
    storeCurve(c0, c1, {B[0][0], B[1][0], B[2][0], B[3][0]});
    storeCurve(c1, c2, {B[3][0], B[3][1], B[3][2], B[3][3]});
    storeCurve(c3, c2, {B[0][3], B[1][3], B[2][3], B[3][3]});
    storeCurve(c0, c3, {B[0][0], B[0][1], B[0][2], B[0][3]});
  }

  // Pass 2: all faces take their borders from the shared table (bitwise
  // identical seams), non-regular faces also get a Coons interior.
  for (size_t f = 0; f < nf; f++) {
    const int fi = static_cast<int>(f);
    const int c0 = at(fi, 0), c1 = at(fi, 1), c2 = at(fi, 2), c3 = at(fi, 3);
    auto& B = bez[f];
    const Curve e01 = getCurve(c0, c1), e12 = getCurve(c1, c2);
    const Curve e32 = getCurve(c3, c2), e03 = getCurve(c0, c3);
    for (int k = 0; k < 4; k++) {
      B[k][0] = e01[k];
      B[3][k] = e12[k];
      B[k][3] = e32[k];
      B[0][k] = e03[k];
    }
    if (exact[f]) continue;
    B[1][1] = B[1][0] + B[0][1] - B[0][0];
    B[2][1] = B[2][0] + B[3][1] - B[3][0];
    B[1][2] = B[1][3] + B[0][2] - B[0][3];
    B[2][2] = B[2][3] + B[3][2] - B[3][3];
  }

  std::vector<NurbsPatch> result(nf);
  for (size_t f = 0; f < nf; f++) {
    NurbsPatch& p = result[f];
    p.ctrl.assign(4, std::vector<Vector3d>(4));
    p.weights.assign(4, std::vector<double>(4));
    for (int a = 0; a < 4; a++) {
      for (int b = 0; b < 4; b++) {
        p.ctrl[a][b] = cart(bez[f][a][b]);
        p.weights[a][b] = bez[f][a][b][3];
      }
    }
    p.knots_u = clampedKnots(4, 3);
    p.knots_v = clampedKnots(4, 3);
    p.face = L.parent[f];
    p.exact = exact[f];
  }
  return result;
}

double maxEdgeLength(const NurbsCage& cage)
{
  double result = 0;
  for (const Face& face : cage.faces) {
    for (size_t i = 0; i < face.size(); i++) {
      const double d = (cage.points[face[i]] - cage.points[face[(i + 1) % face.size()]]).norm();
      result = std::max(result, d);
    }
  }
  return result;
}

}  // namespace nurbs
