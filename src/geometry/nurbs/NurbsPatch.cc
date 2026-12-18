#include "geometry/nurbs/NurbsPatch.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace nurbs {

namespace {

// Index of the knot span containing t, clamped to the valid domain.
int findSpan(const std::vector<double>& knots, int n, int p, double t)
{
  if (t >= knots[n]) return n - 1;
  if (t <= knots[p]) {
    int span = p;
    while (span < n - 1 && knots[span + 1] <= t) span++;
    return span;
  }
  int lo = p, hi = n;
  while (hi - lo > 1) {
    const int mid = (lo + hi) / 2;
    if (t < knots[mid]) hi = mid;
    else lo = mid;
  }
  return lo;
}

// The p+1 non-zero basis functions N[span-p .. span] at t (Piegl & Tiller A2.2).
std::vector<double> basisFuns(const std::vector<double>& knots, int span, int p, double t)
{
  std::vector<double> N(p + 1, 0.0), left(p + 1), right(p + 1);
  N[0] = 1.0;
  for (int j = 1; j <= p; j++) {
    left[j] = t - knots[span + 1 - j];
    right[j] = knots[span + j] - t;
    double saved = 0.0;
    for (int r = 0; r < j; r++) {
      const double denom = right[r + 1] + left[j - r];
      const double temp = denom == 0.0 ? 0.0 : N[r] / denom;
      N[r] = saved + right[r + 1] * temp;
      saved = left[j - r] * temp;
    }
    N[j] = saved;
  }
  return N;
}

// Parameter values: `segments` steps in every non-empty span of the domain.
std::vector<double> samples(const std::vector<double>& knots, int n, int p, int segments)
{
  std::vector<double> result;
  for (int k = p; k < n; k++) {
    const double a = knots[k], b = knots[k + 1];
    if (b <= a) continue;
    for (int s = 0; s < segments; s++) result.push_back(a + (b - a) * s / segments);
  }
  result.push_back(knots[n]);
  return result;
}

Vector3d curvePoint(const std::vector<Vector3d>& ctrl, const std::vector<double>& w,
                    const std::vector<double>& knots, int p, double t)
{
  const int n = static_cast<int>(ctrl.size());
  const int span = findSpan(knots, n, p, t);
  const auto N = basisFuns(knots, span, p, t);
  Vector3d sum = Vector3d::Zero();
  double wsum = 0.0;
  for (int a = 0; a <= p; a++) {
    const int i = span - p + a;
    sum += N[a] * w[i] * ctrl[i];
    wsum += N[a] * w[i];
  }
  return sum / wsum;
}

bool lexLess(const Vector3d& a, const Vector3d& b)
{
  for (int k = 0; k < 3; k++) {
    if (a[k] != b[k]) return a[k] < b[k];
  }
  return false;
}

// Sample a boundary curve in a canonical direction (from the lexicographically
// smaller end point), so that two patches sharing this border produce bitwise
// identical points and concat() welds them reliably.
std::vector<Vector3d> boundarySamples(std::vector<Vector3d> ctrl, std::vector<double> w,
                                      std::vector<double> knots, int p, int segments)
{
  const bool reversed = lexLess(ctrl.back(), ctrl.front());
  if (reversed) {
    std::reverse(ctrl.begin(), ctrl.end());
    std::reverse(w.begin(), w.end());
    const double lo = knots.front(), hi = knots.back();
    std::reverse(knots.begin(), knots.end());
    for (double& k : knots) k = lo + hi - k;
  }
  const int n = static_cast<int>(ctrl.size());
  std::vector<Vector3d> result;
  for (double t : samples(knots, n, p, segments)) result.push_back(curvePoint(ctrl, w, knots, p, t));
  if (reversed) std::reverse(result.begin(), result.end());
  return result;
}

}  // namespace

std::string toString(const NurbsPatch& p)
{
  std::ostringstream os;
  os << std::setprecision(17) << "{degree = [" << p.degree_u << ", " << p.degree_v << "], ctrl = [";
  for (size_t i = 0; i < p.ctrl.size(); i++) {
    for (size_t j = 0; j < p.ctrl[i].size(); j++) {
      const Vector3d& c = p.ctrl[i][j];
      os << (i || j ? ", " : "") << "[" << c[0] << ", " << c[1] << ", " << c[2] << ", "
         << p.weights[i][j] << "]";
    }
  }
  os << "], knots_u = [";
  for (size_t k = 0; k < p.knots_u.size(); k++) os << (k ? ", " : "") << p.knots_u[k];
  os << "], knots_v = [";
  for (size_t k = 0; k < p.knots_v.size(); k++) os << (k ? ", " : "") << p.knots_v[k];
  os << "]}";
  return os.str();
}

std::vector<double> clampedKnots(int n, int degree)
{
  std::vector<double> knots;
  const int spans = n - degree;
  for (int i = 0; i <= degree; i++) knots.push_back(0.0);
  for (int i = 1; i < spans; i++) knots.push_back(static_cast<double>(i) / spans);
  for (int i = 0; i <= degree; i++) knots.push_back(1.0);
  return knots;
}

std::string validate(const NurbsPatch& patch)
{
  const int n = static_cast<int>(patch.ctrl.size());
  if (n == 0) return "nurbs_surface: ctrl is empty";
  const int m = static_cast<int>(patch.ctrl[0].size());
  for (const auto& row : patch.ctrl) {
    if (static_cast<int>(row.size()) != m)
      return "nurbs_surface: all ctrl rows must have the same length";
  }
  if (patch.degree_u < 1 || patch.degree_v < 1) return "nurbs_surface: degree must be >= 1";
  if (n < patch.degree_u + 1 || m < patch.degree_v + 1) {
    return "nurbs_surface: need at least degree+1 control points in each direction";
  }
  if (static_cast<int>(patch.weights.size()) != n)
    return "nurbs_surface: weights must have the shape of ctrl";
  for (const auto& row : patch.weights) {
    if (static_cast<int>(row.size()) != m) return "nurbs_surface: weights must have the shape of ctrl";
    for (double w : row) {
      if (!(w > 0.0) || std::isinf(w)) return "nurbs_surface: weights must be > 0";
    }
  }
  auto checkKnots = [](const std::vector<double>& k, int count, int p, const char *name) -> std::string {
    if (static_cast<int>(k.size()) != count + p + 1) {
      return std::string("nurbs_surface: ") + name + " needs " + std::to_string(count + p + 1) +
             " values";
    }
    for (size_t i = 1; i < k.size(); i++) {
      if (k[i] < k[i - 1]) return std::string("nurbs_surface: ") + name + " must not decrease";
    }
    if (!(k[count] > k[p])) return std::string("nurbs_surface: ") + name + " has an empty domain";
    return {};
  };
  if (auto e = checkKnots(patch.knots_u, n, patch.degree_u, "knots_u"); !e.empty()) return e;
  if (auto e = checkKnots(patch.knots_v, m, patch.degree_v, "knots_v"); !e.empty()) return e;
  return {};
}

void tessellate(const NurbsPatch& patch, int segments_u, int segments_v, std::vector<Vector3d>& points,
                std::vector<std::vector<int>>& faces)
{
  const int n = static_cast<int>(patch.ctrl.size());
  const int m = static_cast<int>(patch.ctrl[0].size());
  const int pu = patch.degree_u, pv = patch.degree_v;
  const auto us = samples(patch.knots_u, n, pu, std::max(1, segments_u));
  const auto vs = samples(patch.knots_v, m, pv, std::max(1, segments_v));

  points.clear();
  faces.clear();
  for (double u : us) {
    const int su = findSpan(patch.knots_u, n, pu, u);
    const auto Nu = basisFuns(patch.knots_u, su, pu, u);
    for (double v : vs) {
      const int sv = findSpan(patch.knots_v, m, pv, v);
      const auto Nv = basisFuns(patch.knots_v, sv, pv, v);
      Vector3d sum = Vector3d::Zero();
      double wsum = 0.0;
      for (int a = 0; a <= pu; a++) {
        for (int b = 0; b <= pv; b++) {
          const int i = su - pu + a, j = sv - pv + b;
          const double f = Nu[a] * Nv[b] * patch.weights[i][j];
          sum += f * patch.ctrl[i][j];
          wsum += f;
        }
      }
      points.push_back(sum / wsum);
    }
  }

  const int nv = static_cast<int>(vs.size());
  const int nu = static_cast<int>(us.size());

  // Borders: recompute canonically (see boundarySamples)
  std::vector<Vector3d> rowCtrl;
  std::vector<double> rowW;
  for (int side = 0; side < 2; side++) {  // v = start / end
    const int j = side == 0 ? 0 : m - 1;
    rowCtrl.clear();
    rowW.clear();
    for (int i = 0; i < n; i++) {
      rowCtrl.push_back(patch.ctrl[i][j]);
      rowW.push_back(patch.weights[i][j]);
    }
    const auto b = boundarySamples(rowCtrl, rowW, patch.knots_u, pu, std::max(1, segments_u));
    for (int i = 0; i < nu; i++) points[i * nv + (side == 0 ? 0 : nv - 1)] = b[i];
  }
  for (int side = 0; side < 2; side++) {  // u = start / end
    const int i = side == 0 ? 0 : n - 1;
    const auto b =
      boundarySamples(patch.ctrl[i], patch.weights[i], patch.knots_v, pv, std::max(1, segments_v));
    for (int j = 0; j < nv; j++) points[(side == 0 ? 0 : nu - 1) * nv + j] = b[j];
  }

  for (int i = 0; i + 1 < static_cast<int>(us.size()); i++) {
    for (int j = 0; j + 1 < nv; j++) {
      const int p00 = i * nv + j, p10 = (i + 1) * nv + j, p11 = (i + 1) * nv + j + 1,
                p01 = i * nv + j + 1;
      faces.push_back({p00, p10, p11});
      faces.push_back({p00, p11, p01});
    }
  }
}

}  // namespace nurbs
