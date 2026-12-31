#include "core/customizer/ParameterSet.h"

#include <boost/property_tree/ptree.hpp>
#include <catch2/catch_all.hpp>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

namespace {

struct TempFileGuard {
  std::filesystem::path path;
  ~TempFileGuard()
  {
    std::error_code ec;
    std::filesystem::remove(path, ec);
  }
};

ParameterSet make_preset(const std::string& name, const std::string& key, const std::string& value)
{
  ParameterSet set;
  set.setName(name);
  boost::property_tree::ptree val;
  val.put_value(value);
  set[key] = val;
  return set;
}

std::string preset_value(const ParameterSet& set, const std::string& key)
{
  return set.at(key).get_value<std::string>();
}

}  // namespace

TEST_CASE("ParameterSets export/import round-trip preserves preset as-is", "[customizer][ParameterSet]")
{
  const TempFileGuard tmp{std::filesystem::temp_directory_path() /
                          "openscad_test_preset_roundtrip.json"};

  ParameterSets exported;
  ParameterSet original = make_preset("MyPreset", "width", "42");
  boost::property_tree::ptree extra;
  extra.put_value("kept");
  original["unused_param"] = extra;
  exported.push_back(original);

  REQUIRE(exported.writeFile(tmp.path.string()));

  ParameterSets imported;
  REQUIRE(imported.readFile(tmp.path.string()));
  REQUIRE(imported.size() == 1);
  CHECK(imported[0].name() == "MyPreset");
  CHECK(preset_value(imported[0], "width") == "42");
  CHECK(preset_value(imported[0], "unused_param") == "kept");
}

TEST_CASE("ParameterSets writeFile returns false on unwritable path", "[customizer][ParameterSet]")
{
  const auto bad_path =
    std::filesystem::temp_directory_path() / "openscad_nonexistent_dir_3137" / "preset.json";
  ParameterSets sets;
  sets.push_back(make_preset("Demo", "x", "1"));
  CHECK_FALSE(sets.writeFile(bad_path.string()));
}

TEST_CASE("ParameterSets readFile rejects invalid JSON and missing parameterSets key",
          "[customizer][ParameterSet]")
{
  SECTION("invalid JSON")
  {
    const TempFileGuard tmp{std::filesystem::temp_directory_path() / "openscad_test_bad_json.json"};
    {
      std::ofstream out(tmp.path);
      REQUIRE(out.good());
      out << "{ not valid json";
    }
    ParameterSets imported;
    CHECK_FALSE(imported.readFile(tmp.path.string()));
    CHECK(imported.empty());
  }

  SECTION("missing parameterSets key")
  {
    const TempFileGuard tmp{std::filesystem::temp_directory_path() / "openscad_test_no_sets_key.json"};
    {
      std::ofstream out(tmp.path);
      REQUIRE(out.good());
      out << R"({"fileFormatVersion": "1"})";
    }
    ParameterSets imported;
    CHECK_FALSE(imported.readFile(tmp.path.string()));
    CHECK(imported.empty());
  }

  SECTION("empty parameterSets object succeeds with zero presets")
  {
    const TempFileGuard tmp{std::filesystem::temp_directory_path() / "openscad_test_empty_sets.json"};
    {
      std::ofstream out(tmp.path);
      REQUIRE(out.good());
      out << R"({"fileFormatVersion": "1", "parameterSets": {}})";
    }
    ParameterSets imported;
    REQUIRE(imported.readFile(tmp.path.string()));
    CHECK(imported.empty());
  }
}

TEST_CASE("ParameterSets conflict detection and batch merge policies", "[customizer][ParameterSet]")
{
  ParameterSets existing;
  existing.push_back(make_preset("Alpha", "w", "10"));
  existing.push_back(make_preset("Beta", "w", "20"));

  ParameterSets incoming;
  incoming.push_back(make_preset("Beta", "w", "99"));
  incoming.push_back(make_preset("Gamma", "w", "30"));
  incoming.push_back(make_preset("Beta", "w", "123"));

  SECTION("findConflictingNames preserves order and deduplicates")
  {
    const auto conflicts = existing.findConflictingNames(incoming);
    REQUIRE(conflicts == std::vector<std::string>{"Beta"});
  }

  SECTION("Replace All overwrites matching preset and flags selectedReplaced")
  {
    ParameterSets target = existing;
    const auto result = target.merge(incoming, ParameterSetConflictPolicy::Replace, 1);
    CHECK(result.added == 1);
    CHECK(result.replaced == 2);
    CHECK(result.skipped == 0);
    CHECK(result.selectedReplaced);
    REQUIRE(target.size() == 3);
    CHECK(preset_value(target[1], "w") == "123");
    CHECK(target[2].name() == "Gamma");
  }

  SECTION("Replace All does not flag selectedReplaced when another preset is selected")
  {
    ParameterSets target = existing;
    const auto result = target.merge(incoming, ParameterSetConflictPolicy::Replace, 0);
    CHECK_FALSE(result.selectedReplaced);
    CHECK(preset_value(target[0], "w") == "10");
  }

  SECTION("Keep Both appends next unused numeric suffix")
  {
    ParameterSets target = existing;
    target.push_back(make_preset("Beta (2)", "w", "22"));
    const auto result = target.merge(incoming, ParameterSetConflictPolicy::KeepBoth, std::nullopt);
    CHECK(result.added == 3);
    CHECK(result.replaced == 0);
    CHECK(result.skipped == 0);
    CHECK_FALSE(result.selectedReplaced);
    REQUIRE(target.size() == 6);
    CHECK(preset_value(target[1], "w") == "20");
    CHECK(target[3].name() == "Beta (3)");
    CHECK(preset_value(target[3], "w") == "99");
    CHECK(target[4].name() == "Gamma");
    CHECK(target[5].name() == "Beta (4)");
    CHECK(preset_value(target[5], "w") == "123");
  }

  SECTION("Skip All leaves existing presets untouched and adds only new ones")
  {
    ParameterSets target = existing;
    const auto result = target.merge(incoming, ParameterSetConflictPolicy::Skip, 1);
    CHECK(result.added == 1);
    CHECK(result.replaced == 0);
    CHECK(result.skipped == 2);
    CHECK_FALSE(result.selectedReplaced);
    REQUIRE(target.size() == 3);
    CHECK(preset_value(target[1], "w") == "20");
    CHECK(target[2].name() == "Gamma");
  }
}

TEST_CASE("ParameterSets treats NFD and NFC equivalent names as conflicts", "[customizer][ParameterSet]")
{
  // "café" in NFC (U+00E9) vs NFD (e + U+0301)
  ParameterSets existing;
  existing.push_back(make_preset("caf\xC3\xA9", "x", "1"));

  ParameterSets incoming;
  incoming.push_back(make_preset("cafe\xCC\x81", "x", "2"));

  const auto conflicts = existing.findConflictingNames(incoming);
  REQUIRE(conflicts.size() == 1);
  CHECK(conflicts[0] == "caf\xC3\xA9");
}
