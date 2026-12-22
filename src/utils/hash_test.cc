#include "utils/hash.h"

#include <boost/functional/hash.hpp>
#include <catch2/catch_all.hpp>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <unordered_set>
#include <vector>

#include "geometry/linalg.h"

TEMPLATE_TEST_CASE("equal vectors hash equally through every entry point", "[hash][Vector3]", Vector3f,
                   Vector3d, Vector3l)
{
  const TestType a(1, -2, 3);
  const TestType b(1, -2, 3);

  CHECK(Eigen::hash_value(a) == Eigen::hash_value(b));
  CHECK(std::hash<TestType>{}(a) == Eigen::hash_value(a));
  CHECK(boost::hash<TestType>{}(a) == Eigen::hash_value(a));
}

TEMPLATE_TEST_CASE("vectors differing in a component, their order or their sign hash differently",
                   "[hash][Vector3]", Vector3f, Vector3d, Vector3l)
{
  const TestType base(1, 2, 3);
  const std::vector<TestType> others = {
    TestType(9, 2, 3),    TestType(1, 9, 3), TestType(1, 2, 9),  // one component changed
    TestType(3, 2, 1),    TestType(2, 1, 3), TestType(1, 3, 2),  // components permuted
    TestType(-1, -2, -3),                                        // negated
  };

  for (const auto& other : others) {
    INFO("other = " << other.transpose());
    CHECK(Eigen::hash_value(base) != Eigen::hash_value(other));
  }
}

TEMPLATE_TEST_CASE("a small lattice of distinct vectors hashes without collisions", "[hash][Vector3]",
                   Vector3f, Vector3d, Vector3l)
{
  std::unordered_set<std::size_t> hashes;
  for (int x = -2; x <= 2; ++x) {
    for (int y = -2; y <= 2; ++y) {
      for (int z = -2; z <= 2; ++z) hashes.insert(Eigen::hash_value(TestType(x, y, z)));
    }
  }

  CHECK(hashes.size() == 5 * 5 * 5);
}

TEMPLATE_TEST_CASE("signed zeros hash equally, because they compare equal", "[hash][Vector3]", Vector3f,
                   Vector3d)
{
  // A hash that told 0.0 and -0.0 apart would break unordered containers keyed on vectors.
  const TestType positive(0.0f, 0.0f, 0.0f);
  const TestType negative(-0.0f, -0.0f, -0.0f);

  REQUIRE(positive == negative);
  CHECK(Eigen::hash_value(positive) == Eigen::hash_value(negative));
}

TEST_CASE("Vector3l hashes take all 64 bits of every component into account", "[hash][Vector3]")
{
  // Values that only differ above bit 31 would collide if the hash truncated to 32 bits.
  const std::int64_t high = std::int64_t{1} << 32;
  const std::vector<Vector3l> others = {Vector3l(high, 0, 0), Vector3l(0, high, 0),
                                        Vector3l(0, 0, high)};

  for (const auto& other : others) {
    INFO("other = " << other.transpose());
    CHECK(Eigen::hash_value(Vector3l(0, 0, 0)) != Eigen::hash_value(other));
  }
}

TEST_CASE("vectors can key unordered containers", "[hash][Vector3]")
{
  const std::unordered_set<Vector3d> points = {Vector3d(1, 2, 3), Vector3d(1, 2, 3), Vector3d(3, 2, 1)};

  CHECK(points.size() == 2);
  CHECK(points.count(Vector3d(1, 2, 3)) == 1);
  CHECK(points.count(Vector3d(3, 2, 1)) == 1);
  CHECK(points.count(Vector3d(1, 1, 1)) == 0);
}
