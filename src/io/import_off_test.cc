#include "io/import.h"

#include <catch2/catch_all.hpp>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

#include "core/AST.h"
#include "geometry/PolySet.h"
#include "utils/printutils.h"

static std::string get_off_file_path(const std::string& name)
{
  return std::string(OPENSCAD_TEST_DATA_DIR) + "/off/" + name;
}

static const Location test_location{0, 0, 0, 0, nullptr};

TEST_CASE("OFF importer handles malformed files without crashing", "[io][OFF-Import]")
{
  SECTION("face indices beyond parsed vertex count are rejected, file with trailing newline")
  {
    // header declares 1000 vertices but the file is truncated
    auto ps = import_off(get_off_file_path("bogus-face-index.off"), test_location);
    REQUIRE(ps);
    CHECK(ps->isEmpty());
    CHECK(ps->vertices.empty());
  }

  SECTION("face indices beyond parsed vertex count are rejected, file with no trailing newline")
  {
    // header declares 1000 vertices but the file is truncated
    auto ps = import_off(get_off_file_path("bogus-face-index-no-nl.off"), test_location);
    REQUIRE(ps);
    CHECK(ps->isEmpty());
    CHECK(ps->vertices.size() == 4);  // Current state; improved validation should fix this.
  }

  SECTION("excessive header element counts are rejected without abort")
  {
    auto ps = import_off(get_off_file_path("huge-counts.off"), test_location);
    REQUIRE(ps);
    CHECK(ps->isEmpty());
  }

  SECTION("well-formed file is imported intact")
  {
    auto ps = import_off(get_off_file_path("valid-tetra.off"), test_location);
    REQUIRE(ps);
    REQUIRE_FALSE(ps->isEmpty());
    CHECK(ps->vertices.size() == 4);
    REQUIRE(ps->indices.size() == 2);
    for (const auto& face : ps->indices) {
      CHECK(face.size() == 3);
      for (const auto idx : face) {
        CHECK(idx < ps->vertices.size());
      }
    }
  }

  SECTION("negative face vertex index is reported without unsigned wraparound")
  {
    const auto temp_path = std::filesystem::temp_directory_path() / "openscad_test_neg_face_idx.off";
    {
      std::ofstream out(temp_path);
      REQUIRE(out.good());
      out << "OFF\n"
             "4 2 0\n"
             "0 0 0\n"
             "1 0 0\n"
             "0 1 0\n"
             "0 0 1\n"
             "3 0 1 -1\n"
             "3 0 2 3\n";
    }

    print_messages_push();
    auto ps = import_off(temp_path.string(), test_location);
    const std::string logged = print_messages_stack.back();
    print_messages_pop();
    std::filesystem::remove(temp_path);

    REQUIRE(ps);
    CHECK(logged.find("ignored bad face vertex index: -1") != std::string::npos);
    CHECK(logged.find("18446744073709551615") == std::string::npos);
    REQUIRE(ps->indices.size() == 2);
    CHECK(ps->indices[0].size() == 2);
  }
}

TEST_CASE("nOFF headers accept tabs around the dimension", "[io][OFF-Import]")
{
  auto ps = import_off(get_off_file_path("ndim-tab-separated.off"), test_location);
  REQUIRE(ps);
  REQUIRE_FALSE(ps->isEmpty());
  CHECK(ps->vertices.size() == 4);
  CHECK(ps->indices.size() == 2);
}
