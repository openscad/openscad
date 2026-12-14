#include "geometry/nurbs/NurbsSpec.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace {

void writeSharpness(std::ostream& os, double s)
{
  if (std::isinf(s)) os << "\"sharp\"";
  else os << s;
}

}  // namespace

double NurbsSpec::creaseOf(int a, int b) const
{
  auto it = crease.find(edgeKey(a, b));
  return it == crease.end() ? default_crease : it->second;
}

double NurbsSpec::weightOf(int v) const
{
  auto it = weight.find(v);
  return it == weight.end() ? 1.0 : it->second;
}

bool NurbsSpec::isCorner(int v) const
{
  return std::binary_search(corner.begin(), corner.end(), v);
}

std::string NurbsSpec::toString() const
{
  std::ostringstream os;
  os << std::setprecision(12);
  os << "{degree = " << degree << ", level = " << level << ", default_crease = ";
  writeSharpness(os, default_crease);
  if (!crease.empty()) {
    os << ", crease = [";
    bool first = true;
    for (const auto& [key, s] : crease) {
      if (!first) os << ", ";
      first = false;
      os << "[" << key.first << ", " << key.second << ", ";
      writeSharpness(os, s);
      os << "]";
    }
    os << "]";
  }
  if (!weight.empty()) {
    os << ", weight = [";
    bool first = true;
    for (const auto& [v, w] : weight) {
      if (!first) os << ", ";
      first = false;
      os << "[" << v << ", " << w << "]";
    }
    os << "]";
  }
  if (!corner.empty()) {
    os << ", corner = [";
    for (size_t i = 0; i < corner.size(); i++) os << (i ? ", " : "") << corner[i];
    os << "]";
  }
  if (exact) os << ", exact = true";
  os << "}";
  return os.str();
}
