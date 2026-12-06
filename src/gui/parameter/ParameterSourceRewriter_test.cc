/*
 *  OpenSCAD (www.openscad.org)
 *  Copyright (C) 2009-2014 Clifford Wolf <clifford@clifford.at> and
 *                          Marius Kintel <marius@kintel.net>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  As a special exception, you have permission to link this program
 *  with the CGAL library and distribute executables, as long as you
 *  follow the requirements of the GNU GPL in regard to all of the
 *  software in the executable aside from CGAL.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 *
 */
#include "gui/parameter/ParameterSourceRewriter.h"

#include <QString>
#include <boost/property_tree/ptree.hpp>
#include <catch2/catch_all.hpp>
#include <memory>
#include <string>

#include "core/customizer/ParameterObject.h"
#include "core/customizer/ParameterSet.h"
#include "gui/parameter/ParameterCsvCodec.h"

namespace {

const std::string kSource =
  "// Downspout\n"
  "/* [Dimensions] */\n"
  "downspout_w = 2;          // [1:0.5:6]\n"
  "wall = 1.60; // keep this comment\n"
  "offset_vec = [0, 0, 0];\n"
  "neg = -5; // [-10:10]\n"
  "/* [Options] */\n"
  "add_flange = true;\n"
  "label = \"STD\";\n"
  "profile = \"rect\"; // [rect, round]\n"
  "\n"
  "cube([downspout_w, wall, 1]);\n";

ParameterSet defaultsFrom(std::initializer_list<std::pair<std::string, std::string>> values)
{
  ParameterSet set;
  set.setName("<design default>");
  for (const auto& [name, value] : values) {
    boost::property_tree::ptree pt;
    pt.put_value(value);
    set[name] = pt;
  }
  return set;
}

}  // namespace

TEST_CASE("ParameterSourceRewriter rewrites only the changed literals", "[parameter][rewriter]")
{
  const auto result = ParameterSourceRewriter::rewriteDefaults(
    kSource, "",
    defaultsFrom({{"downspout_w", "3"},
                  {"wall", "1.6"},  // same value, different spelling: untouched
                  {"offset_vec", "[50, 0, -2.5]"},
                  {"neg", "7"},
                  {"add_flange", "false"},
                  {"label", "Say \"hi\""},
                  {"profile", "round"},
                  {"not_a_param", "1"}}));

  REQUIRE(result.ok);
  REQUIRE(result.warnings.empty());
  REQUIRE(result.changed.size() == 6);
  REQUIRE(result.text ==
          "// Downspout\n"
          "/* [Dimensions] */\n"
          "downspout_w = 3;          // [1:0.5:6]\n"
          "wall = 1.60; // keep this comment\n"
          "offset_vec = [50, 0, -2.5];\n"
          "neg = 7; // [-10:10]\n"
          "/* [Options] */\n"
          "add_flange = false;\n"
          "label = \"Say \\\"hi\\\"\";\n"
          "profile = \"round\"; // [rect, round]\n"
          "\n"
          "cube([downspout_w, wall, 1]);\n");
}

TEST_CASE("ParameterSourceRewriter leaves the source alone when nothing changes", "[parameter][rewriter]")
{
  const auto same = ParameterSourceRewriter::rewriteDefaults(kSource, "",
                                                             defaultsFrom({{"downspout_w", "2"}}));
  REQUIRE(same.ok);
  REQUIRE(same.changed.empty());
  REQUIRE(same.text == kSource);

  const auto bad = ParameterSourceRewriter::rewriteDefaults(kSource, "",
                                                            defaultsFrom({{"downspout_w", "abc"}}));
  REQUIRE(bad.ok);
  REQUIRE(bad.changed.empty());
  REQUIRE(bad.warnings.size() == 1);
  REQUIRE(bad.text == kSource);
}

TEST_CASE("ParameterSourceRewriter handles CRLF sources", "[parameter][rewriter]")
{
  const std::string crlf = "a = 1; // [0:10]\r\nb = 2; // [0:10]\r\ncube(a);\r\n";
  const auto result =
    ParameterSourceRewriter::rewriteDefaults(crlf, "", defaultsFrom({{"b", "9"}}));
  REQUIRE(result.ok);
  REQUIRE(result.text == "a = 1; // [0:10]\r\nb = 9; // [0:10]\r\ncube(a);\r\n");
}

TEST_CASE("ParameterCsvCodec exports and imports the design default row", "[parameter][csv]")
{
  ParameterObjects params;
  params.push_back(std::make_unique<NumberParameter>("downspout_w", "Width", "Dimensions", 2.0,
                                                     1.0, 10.0, 0.5));
  params.push_back(std::make_unique<BoolParameter>("add_flange", "Flange", "Options", true));
  ParameterSets sets;

  const QString csv = ParameterCsvCodec::exportToString(params, sets);
  REQUIRE(csv == "Configuration,downspout_w,add_flange\r\n<design default>,2,true\r\n");

  const QString edited = "Configuration,downspout_w,add_flange\r\n<design default>,3,false\r\n"
                         "Std,2.5,true\r\n";
  const auto result = ParameterCsvCodec::importFromString(edited, params, sets);
  REQUIRE(result.ok);
  REQUIRE(result.rowsAdded == 1);  // the default row is not added as a configuration
  REQUIRE(sets.size() == 1);
  REQUIRE(sets[0].name() == "Std");
  REQUIRE(result.hasDesignDefaults);
  REQUIRE(result.designDefaults.at("downspout_w").data() == "3");
  REQUIRE(result.designDefaults.at("add_flange").data() == "false");
}

TEST_CASE("ParameterSourceRewriter replaces whole vector literals", "[parameter][rewriter]")
{
  const std::string src = "v = [ 1,  2 ,3 ]; // [0:10]\nw = [\n  4,\n  5\n];\ncube(1);\n";
  const auto result = ParameterSourceRewriter::rewriteDefaults(
    src, "", defaultsFrom({{"v", "[7, 8, 9]"}, {"w", "[1, 2]"}}));
  REQUIRE(result.ok);
  REQUIRE(result.warnings.empty());
  REQUIRE(result.text == "v = [7, 8, 9]; // [0:10]\nw = [1, 2];\ncube(1);\n");
}

TEST_CASE("ParameterSourceRewriter renames a parameter throughout the file",
          "[parameter][rewriter]")
{
  using ParameterSourceRewriter::renameParameter;

  SECTION("Plain rename keeps strings, comments, member access and similar names")
  {
    const std::string src =
      "/* [Size] */\n"
      "width = 2; // width of the part [1:10]\n"
      "width2 = width * 2;\n"
      "v = [1, 2, 3];\n"
      "echo(\"width is\", width, v.x);\n"
      "/* width in a block comment */\n"
      "module part(a = width) { cube([a, width, 1]); }\n"
      "part();\n";
    const auto r = renameParameter(src, "width", "w");
    REQUIRE(r.ok);
    REQUIRE(r.errors.empty());
    CHECK(r.replacements == 5);
    CHECK(r.text ==
          "/* [Size] */\n"
          "w = 2; // width of the part [1:10]\n"
          "width2 = w * 2;\n"
          "v = [1, 2, 3];\n"
          "echo(\"width is\", w, v.x);\n"
          "/* width in a block comment */\n"
          "module part(a = w) { cube([a, w, 1]); }\n"
          "part();\n");
  }

  SECTION("Member access is never renamed")
  {
    const auto r = renameParameter("x = 1;\np = [1, 2];\necho(p.x + x);\n", "x", "xx");
    REQUIRE(r.ok);
    CHECK(r.text == "xx = 1;\np = [1, 2];\necho(p.x + xx);\n");
  }

  SECTION("Module and function names are a separate namespace")
  {
    const auto r =
      renameParameter("size = 3;\nmodule size() { cube(size); }\nsize();\n", "size", "s");
    REQUIRE(r.ok);
    CHECK(r.text == "s = 3;\nmodule size() { cube(s); }\nsize();\n");
  }

  SECTION("include/use paths are not touched")
  {
    const auto r = renameParameter("use <lib/width.scad>\nwidth = 1;\ncube(width);\n", "width", "w");
    REQUIRE(r.ok);
    CHECK(r.text == "use <lib/width.scad>\nw = 1;\ncube(w);\n");
  }

  SECTION("CRLF line endings are preserved")
  {
    const auto r = renameParameter("width = 2;\r\ncube(width);\r\n", "width", "w");
    REQUIRE(r.ok);
    CHECK(r.text == "w = 2;\r\ncube(w);\r\n");
  }

  SECTION("Comparison is not an assignment")
  {
    const auto r = renameParameter("n = 1;\nif (n == 1) cube(n);\n", "n", "count");
    REQUIRE(r.ok);
    CHECK(r.replacements == 3);
  }
}

TEST_CASE("ParameterSourceRewriter refuses unsafe parameter renames", "[parameter][rewriter]")
{
  using ParameterSourceRewriter::renameParameter;

  auto refused = [](const std::string& src, const std::string& from, const std::string& to,
                    const std::string& expectInError) {
    const auto r = renameParameter(src, from, to);
    CHECK_FALSE(r.ok);
    CHECK(r.text == src);
    REQUIRE_FALSE(r.errors.empty());
    bool found = false;
    for (const auto& e : r.errors) found = found || e.find(expectInError) != std::string::npos;
    CHECK(found);
  };

  SECTION("Module parameter") { refused("w = 1;\nmodule m(w) { cube(w); }\n", "w", "width", "line 2"); }
  SECTION("Function parameter")
  {
    refused("w = 1;\nfunction f(a, w) = a + w;\n", "w", "width", "line 2");
  }
  SECTION("Local assignment")
  {
    refused("w = 1;\nmodule m() {\n  w = 2;\n  cube(w);\n}\n", "w", "width", "line 3");
  }
  SECTION("let binding") { refused("w = 1;\nx = let (w = 3) w;\n", "w", "width", "line 2"); }
  SECTION("for binding") { refused("w = 1;\nfor (w = [1:3]) cube(w);\n", "w", "width", "line 2"); }
  SECTION("Named argument") { refused("size = 1;\ncube(size = 2);\n", "size", "s", "line 2"); }
  SECTION("Reassigned at top level") { refused("w = 1;\nw = 2;\n", "w", "width", "line 2"); }
  SECTION("New name already used")
  {
    refused("w = 1;\nwidth = 3;\ncube(w);\n", "w", "width", "already used");
  }
  SECTION("Invalid new names")
  {
    refused("w = 1;\n", "w", "2wide", "not a valid");
    refused("w = 1;\n", "w", "$fn", "not a valid");
    refused("w = 1;\n", "w", "my width", "not a valid");
    refused("w = 1;\n", "w", "module", "reserved");
    refused("w = 1;\n", "w", "true", "reserved");
  }
  SECTION("No top-level definition") { refused("cube(w);\n", "w", "width", "no top-level"); }
}

// ---------------------------------------------------------------------------
// D1 / D2 / D4: parameter definitions.

namespace {

using ParamType = ParameterObject::ParameterType;
using ParameterSourceRewriter::EnumChoice;
using ParameterSourceRewriter::ParameterDefinition;

const std::string kDefSource =
  "// Downspout\n"
  "/* [Dimensions] */\n"
  "// Width of the downspout\n"
  "downspout_w = 2; // [1:0.5:6]\n"
  "wall = 1.60; // keep this comment\n"
  "/* [Options] */\n"
  "add_flange = true;\n"
  "profile = \"rect\"; // [rect, round]\n"
  "/* [Extras] */\n"
  "// Not used anywhere\n"
  "unused_p = 5;\n"
  "/* [Hidden] */\n"
  "secret = 3;\n"
  "\n"
  "// mentions unused_p in a comment\n"
  "echo(\"unused_p\");\n"
  "cube([downspout_w, wall, add_flange ? 1 : 2]);\n"
  "if (profile == \"round\") sphere(secret);\n";

ParameterDefinition makeDef(const std::string& name, ParamType type, const std::string& value)
{
  ParameterDefinition def;
  def.name = name;
  def.type = type;
  def.defaultValue = value;
  return def;
}

// Inserts `def`, parses it back, and checks every property survives the round trip.
void requireRoundTrip(const ParameterDefinition& def)
{
  const auto inserted = ParameterSourceRewriter::insertParameter(kDefSource, "", def);
  INFO(inserted.text);
  for (const auto& e : inserted.errors) INFO(e);
  REQUIRE(inserted.ok);
  REQUIRE(inserted.parameter);

  const auto parsed = ParameterSourceRewriter::findParameter(inserted.text, "", def.name);
  REQUIRE(parsed);
  const ParameterDefinition back = ParameterSourceRewriter::definitionFromParameter(*parsed);
  CHECK(back.name == def.name);
  CHECK(back.type == def.type);
  CHECK(back.description == def.description);
  CHECK(back.group == (def.group.empty() ? "Parameters" : def.group));
  CHECK(back.minimum == def.minimum);
  CHECK(back.maximum == def.maximum);
  CHECK(back.step == def.step);
  CHECK(back.maxLength == def.maxLength);
  REQUIRE(back.choices.size() == def.choices.size());
  for (size_t i = 0; i < def.choices.size(); ++i) {
    CHECK(back.choices[i].value == def.choices[i].value);
    CHECK(back.choices[i].label == def.choices[i].label);
  }

  // The same text comes out when formatting the parsed definition again.
  std::string literal, annotation, backLiteral, backAnnotation, error;
  REQUIRE(ParameterSourceRewriter::formatDefinition(def, literal, annotation, error));
  REQUIRE(ParameterSourceRewriter::formatDefinition(back, backLiteral, backAnnotation, error));
  CHECK(backLiteral == literal);
  CHECK(backAnnotation == annotation);
}

}  // namespace

TEST_CASE("ParameterSourceRewriter formats definitions in customizer syntax", "[parameter][rewriter]")
{
  std::string literal, annotation, error;

  auto number = makeDef("n", ParamType::Number, "2.50");
  number.minimum = 1;
  number.maximum = 10;
  number.step = 0.5;
  REQUIRE(ParameterSourceRewriter::formatDefinition(number, literal, annotation, error));
  CHECK(literal == "2.5");
  CHECK(annotation == "[1:0.5:10]");

  number.step.reset();
  REQUIRE(ParameterSourceRewriter::formatDefinition(number, literal, annotation, error));
  CHECK(annotation == "[1:10]");

  number.minimum.reset();
  REQUIRE(ParameterSourceRewriter::formatDefinition(number, literal, annotation, error));
  CHECK(annotation == "[10]");

  number.maximum.reset();
  number.step = 0.25;
  REQUIRE(ParameterSourceRewriter::formatDefinition(number, literal, annotation, error));
  CHECK(annotation == "0.25");

  auto text = makeDef("s", ParamType::String, "say \"hi\"\\");
  text.maxLength = 20;
  REQUIRE(ParameterSourceRewriter::formatDefinition(text, literal, annotation, error));
  CHECK(literal == "\"say \\\"hi\\\"\\\\\"");
  CHECK(annotation == "20");

  auto vec = makeDef("v", ParamType::Vector, "1, -2,3");
  REQUIRE(ParameterSourceRewriter::formatDefinition(vec, literal, annotation, error));
  CHECK(literal == "[1, -2, 3]");
  CHECK(annotation.empty());

  auto dropdown = makeDef("d", ParamType::Enum, "2");
  dropdown.choices = {{"1", "Small"}, {"2", "Large size"}, {"\"3\"", ""}};
  REQUIRE(ParameterSourceRewriter::formatDefinition(dropdown, literal, annotation, error));
  CHECK(literal == "2");
  CHECK(annotation == "[1:Small, 2:\"Large size\", \"3\"]");

  SECTION("Invalid definitions are rejected")
  {
    CHECK_FALSE(ParameterSourceRewriter::formatDefinition(makeDef("b", ParamType::Bool, "yes"),
                                                          literal, annotation, error));
    CHECK_FALSE(ParameterSourceRewriter::formatDefinition(makeDef("n", ParamType::Number, "abc"),
                                                          literal, annotation, error));
    CHECK_FALSE(ParameterSourceRewriter::formatDefinition(
      makeDef("v", ParamType::Vector, "1,2,3,4,5"), literal, annotation, error));
    auto minOnly = makeDef("n", ParamType::Number, "1");
    minOnly.minimum = 0;
    CHECK_FALSE(ParameterSourceRewriter::formatDefinition(minOnly, literal, annotation, error));
    auto outside = makeDef("n", ParamType::Number, "11");
    outside.minimum = 0;
    outside.maximum = 10;
    CHECK_FALSE(ParameterSourceRewriter::formatDefinition(outside, literal, annotation, error));
    auto badDefault = dropdown;
    badDefault.defaultValue = "4";
    CHECK_FALSE(ParameterSourceRewriter::formatDefinition(badDefault, literal, annotation, error));
    auto duplicate = dropdown;
    duplicate.choices.push_back({"1.0", ""});
    CHECK_FALSE(ParameterSourceRewriter::formatDefinition(duplicate, literal, annotation, error));
  }
}

TEST_CASE("ParameterSourceRewriter parses dropdown choice lines", "[parameter][rewriter]")
{
  const auto choices = ParameterSourceRewriter::parseChoices("1: Small\n\n 2:Large\n\"a:b\": Odd\nplain\n");
  REQUIRE(choices.size() == 4);
  CHECK(choices[0].value == "1");
  CHECK(choices[0].label == "Small");
  CHECK(choices[1].label == "Large");
  CHECK(choices[2].value == "\"a:b\"");
  CHECK(choices[2].label == "Odd");
  CHECK(choices[3].value == "plain");
  CHECK(choices[3].label.empty());
  CHECK(ParameterSourceRewriter::formatChoices(choices) == "1: Small\n2: Large\n\"a:b\": Odd\nplain");
}

TEST_CASE("ParameterSourceRewriter definitions round-trip through the comment parser",
          "[parameter][rewriter]")
{
  auto number = makeDef("height", ParamType::Number, "4");
  number.minimum = -10;
  number.maximum = 10;
  number.step = 0.5;
  number.description = "Height of the part";
  number.group = "Dimensions";
  requireRoundTrip(number);

  auto maxOnly = makeDef("depth", ParamType::Number, "3");
  maxOnly.maximum = 50;
  requireRoundTrip(maxOnly);

  auto stepOnly = makeDef("angle", ParamType::Number, "45");
  stepOnly.step = 15;
  stepOnly.group = "Options";
  requireRoundTrip(stepOnly);

  auto flag = makeDef("hollow", ParamType::Bool, "false");
  flag.description = "Make it hollow";
  requireRoundTrip(flag);

  auto label = makeDef("label_text", ParamType::String, "A \"quoted\" label");
  label.maxLength = 40;
  label.group = "Text";
  requireRoundTrip(label);

  auto plainText = makeDef("note", ParamType::String, "");
  requireRoundTrip(plainText);

  auto offset = makeDef("offset_vec", ParamType::Vector, "[0, 2.5, -1]");
  offset.minimum = -100;
  offset.maximum = 100;
  offset.description = "Offset";
  requireRoundTrip(offset);

  auto sizes = makeDef("size", ParamType::Enum, "2");
  sizes.choices = {{"1", "Small"}, {"2", "Large size"}, {"3", ""}};
  sizes.description = "Size";
  sizes.group = "Options";
  requireRoundTrip(sizes);

  auto shapes = makeDef("shape", ParamType::Enum, "round");
  shapes.choices = {{"rect", ""}, {"round", "Round (smooth)"}, {"\"10\"", "Ten"}, {"\"a:b\"", ""}};
  requireRoundTrip(shapes);
}

TEST_CASE("ParameterSourceRewriter inserts parameters into their group", "[parameter][rewriter]")
{
  SECTION("After the last parameter of an existing group")
  {
    auto def = makeDef("height", ParamType::Number, "4");
    def.description = "Height";
    def.maximum = 10;
    def.group = "Dimensions";
    const auto r = ParameterSourceRewriter::insertParameter(kDefSource, "", def);
    REQUIRE(r.ok);
    CHECK(r.text.find("wall = 1.60; // keep this comment\n// Height\nheight = 4; // [10]\n/* [Options] */") !=
          std::string::npos);
  }

  SECTION("A new group goes after the last parameter, before [Hidden]")
  {
    auto def = makeDef("ribs", ParamType::Number, "3");
    def.group = "Ribs";
    const auto r = ParameterSourceRewriter::insertParameter(kDefSource, "", def);
    REQUIRE(r.ok);
    CHECK(r.text.find("unused_p = 5;\n\n/* [Ribs] */\nribs = 3;\n/* [Hidden] */") != std::string::npos);
    REQUIRE(r.parameter);
    CHECK(r.parameter->group() == "Ribs");
  }

  SECTION("A file without parameters gets the parameter at the top")
  {
    auto def = makeDef("w", ParamType::Number, "1");
    const auto r = ParameterSourceRewriter::insertParameter("cube(1);\n", "", def);
    REQUIRE(r.ok);
    CHECK(r.text == "/* [Parameters] */\nw = 1;\n\ncube(1);\n");
  }

  SECTION("CRLF sources stay CRLF")
  {
    std::string crlf;
    for (const char c : kDefSource) {
      if (c == '\n') crlf += '\r';
      crlf += c;
    }
    auto def = makeDef("height", ParamType::Number, "4");
    def.description = "Height";
    def.group = "Dimensions";
    const auto r = ParameterSourceRewriter::insertParameter(crlf, "", def);
    REQUIRE(r.ok);
    CHECK(r.text.find("// Height\r\nheight = 4;\r\n") != std::string::npos);
    CHECK(r.text.find("\r\r") == std::string::npos);
  }

  SECTION("Refusals")
  {
    auto existing = makeDef("wall", ParamType::Number, "1");
    CHECK_FALSE(ParameterSourceRewriter::insertParameter(kDefSource, "", existing).ok);
    auto hiddenName = makeDef("secret", ParamType::Number, "1");
    CHECK_FALSE(ParameterSourceRewriter::insertParameter(kDefSource, "", hiddenName).ok);
    CHECK_FALSE(ParameterSourceRewriter::insertParameter(
                  kDefSource, "", makeDef("2wide", ParamType::Number, "1"))
                  .ok);
    CHECK_FALSE(ParameterSourceRewriter::insertParameter(
                  kDefSource, "", makeDef("module", ParamType::Number, "1"))
                  .ok);
    auto hidden = makeDef("x", ParamType::Number, "1");
    hidden.group = "Hidden";
    CHECK_FALSE(ParameterSourceRewriter::insertParameter(kDefSource, "", hidden).ok);
    const auto r = ParameterSourceRewriter::insertParameter(kDefSource, "", existing);
    CHECK(r.text == kDefSource);
    REQUIRE_FALSE(r.errors.empty());
  }
}

TEST_CASE("ParameterSourceRewriter deletes unused parameters", "[parameter][rewriter]")
{
  SECTION("Removes the statement, its description, and the emptied group header")
  {
    const auto r = ParameterSourceRewriter::deleteParameter(kDefSource, "", "unused_p");
    for (const auto& e : r.errors) INFO(e);
    REQUIRE(r.ok);
    CHECK(r.text.find("unused_p =") == std::string::npos);
    CHECK(r.text.find("Not used anywhere") == std::string::npos);
    CHECK(r.text.find("[Extras]") == std::string::npos);
    CHECK(r.text.find("profile = \"rect\"; // [rect, round]\n/* [Hidden] */") != std::string::npos);
    // Mentions in strings and comments are not uses and stay untouched.
    CHECK(r.text.find("// mentions unused_p in a comment") != std::string::npos);
    CHECK(r.text.find("echo(\"unused_p\");") != std::string::npos);
  }

  SECTION("Keeps a group header that still has parameters")
  {
    const std::string src = "/* [G] */\na = 1;\nb = 2;\ncube(b);\n";
    const auto r = ParameterSourceRewriter::deleteParameter(src, "", "a");
    REQUIRE(r.ok);
    CHECK(r.text == "/* [G] */\nb = 2;\ncube(b);\n");
  }

  SECTION("Refuses a parameter that is still used, listing the lines")
  {
    const auto r = ParameterSourceRewriter::deleteParameter(kDefSource, "", "wall");
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.errors.size() == 1);
    CHECK(r.errors[0].find("line 17") != std::string::npos);
    CHECK(r.text == kDefSource);
  }

  SECTION("Refuses unknown names")
  {
    CHECK_FALSE(ParameterSourceRewriter::deleteParameter(kDefSource, "", "nope").ok);
    CHECK_FALSE(ParameterSourceRewriter::deleteParameter(kDefSource, "", "secret").ok);
  }
}

TEST_CASE("ParameterSourceRewriter edits parameter definitions in place", "[parameter][rewriter]")
{
  auto wallDef = [] {
    const auto p = ParameterSourceRewriter::findParameter(kDefSource, "", "wall");
    REQUIRE(p);
    return ParameterSourceRewriter::definitionFromParameter(*p);
  };

  SECTION("Unchanged definition leaves the source byte-for-byte alone")
  {
    const auto r = ParameterSourceRewriter::editParameter(kDefSource, "", "wall", wallDef());
    REQUIRE(r.ok);
    CHECK(r.text == kDefSource);
  }

  SECTION("Description add, change and remove")
  {
    auto def = wallDef();
    def.description = "Wall thickness";
    auto r = ParameterSourceRewriter::editParameter(kDefSource, "", "wall", def);
    REQUIRE(r.ok);
    CHECK(r.text.find("// Wall thickness\nwall = 1.60; // keep this comment\n") != std::string::npos);

    const auto p = ParameterSourceRewriter::findParameter(kDefSource, "", "downspout_w");
    auto width = ParameterSourceRewriter::definitionFromParameter(*p);
    width.description = "Outer width";
    r = ParameterSourceRewriter::editParameter(kDefSource, "", "downspout_w", width);
    REQUIRE(r.ok);
    CHECK(r.text.find("// Outer width\ndownspout_w = 2; // [1:0.5:6]\n") != std::string::npos);
    CHECK(r.text.find("Width of the downspout") == std::string::npos);

    width.description.clear();
    r = ParameterSourceRewriter::editParameter(kDefSource, "", "downspout_w", width);
    REQUIRE(r.ok);
    CHECK(r.text.find("/* [Dimensions] */\ndownspout_w = 2; // [1:0.5:6]\n") != std::string::npos);
  }

  SECTION("Annotation replace, add and remove")
  {
    const auto p = ParameterSourceRewriter::findParameter(kDefSource, "", "downspout_w");
    auto width = ParameterSourceRewriter::definitionFromParameter(*p);
    width.minimum = 0;
    width.maximum = 12;
    width.step = 1;
    auto r = ParameterSourceRewriter::editParameter(kDefSource, "", "downspout_w", width);
    REQUIRE(r.ok);
    CHECK(r.text.find("downspout_w = 2; // [0:1:12]\n") != std::string::npos);

    width.minimum.reset();
    width.maximum.reset();
    width.step.reset();
    r = ParameterSourceRewriter::editParameter(kDefSource, "", "downspout_w", width);
    REQUIRE(r.ok);
    CHECK(r.text.find("downspout_w = 2;\nwall") != std::string::npos);

    // A free-text comment is replaced only when the annotation changes.
    auto wall = wallDef();
    wall.defaultValue = "2";
    r = ParameterSourceRewriter::editParameter(kDefSource, "", "wall", wall);
    REQUIRE(r.ok);
    CHECK(r.text.find("wall = 2; // keep this comment\n") != std::string::npos);
    wall.maximum = 5;
    r = ParameterSourceRewriter::editParameter(kDefSource, "", "wall", wall);
    REQUIRE(r.ok);
    CHECK(r.text.find("wall = 2; // [5]\n") != std::string::npos);
  }

  SECTION("Type change rewrites literal and annotation")
  {
    auto def = wallDef();
    def.type = ParamType::Enum;
    def.choices = {{"1.6", "Thin"}, {"3", "Thick"}};
    def.defaultValue = "1.6";
    const auto r = ParameterSourceRewriter::editParameter(kDefSource, "", "wall", def);
    for (const auto& e : r.errors) INFO(e);
    REQUIRE(r.ok);
    CHECK(r.text.find("wall = 1.6; // [1.6:Thin, 3:Thick]\n") != std::string::npos);
    REQUIRE(r.parameter);
    CHECK(r.parameter->type() == ParamType::Enum);
  }

  SECTION("Group change moves the parameter with its description")
  {
    const auto p = ParameterSourceRewriter::findParameter(kDefSource, "", "downspout_w");
    auto width = ParameterSourceRewriter::definitionFromParameter(*p);
    width.group = "Options";
    auto r = ParameterSourceRewriter::editParameter(kDefSource, "", "downspout_w", width);
    for (const auto& e : r.errors) INFO(e);
    REQUIRE(r.ok);
    CHECK(r.text.find("/* [Dimensions] */\nwall = 1.60;") != std::string::npos);
    CHECK(r.text.find("profile = \"rect\"; // [rect, round]\n// Width of the downspout\n"
                      "downspout_w = 2; // [1:0.5:6]\n/* [Extras] */") != std::string::npos);

    // Moving the only parameter of a group removes the emptied header.
    const auto unused = ParameterSourceRewriter::findParameter(kDefSource, "", "unused_p");
    auto u = ParameterSourceRewriter::definitionFromParameter(*unused);
    u.group = "Dimensions";
    r = ParameterSourceRewriter::editParameter(kDefSource, "", "unused_p", u);
    REQUIRE(r.ok);
    CHECK(r.text.find("[Extras]") == std::string::npos);
    CHECK(r.text.find("wall = 1.60; // keep this comment\n// Not used anywhere\nunused_p = 5;\n") !=
          std::string::npos);
  }

  SECTION("Name change goes through the rename")
  {
    auto def = wallDef();
    def.name = "wall_t";
    def.defaultValue = "2";
    const auto r = ParameterSourceRewriter::editParameter(kDefSource, "", "wall", def);
    REQUIRE(r.ok);
    CHECK(r.text.find("wall_t = 2; // keep this comment\n") != std::string::npos);
    CHECK(r.text.find("cube([downspout_w, wall_t,") != std::string::npos);
    REQUIRE(r.parameter);
    CHECK(r.parameter->name() == "wall_t");

    auto clash = wallDef();
    clash.name = "profile";
    CHECK_FALSE(ParameterSourceRewriter::editParameter(kDefSource, "", "wall", clash).ok);
  }

  SECTION("Refusals")
  {
    auto def = wallDef();
    def.defaultValue = "abc";
    CHECK_FALSE(ParameterSourceRewriter::editParameter(kDefSource, "", "wall", def).ok);
    CHECK_FALSE(ParameterSourceRewriter::editParameter(kDefSource, "", "nope", wallDef()).ok);
    const std::string shared = "a = 1; b = 2;\ncube(a + b);\n";
    const auto p = ParameterSourceRewriter::findParameter(shared, "", "b");
    REQUIRE(p);
    auto b = ParameterSourceRewriter::definitionFromParameter(*p);
    b.description = "B";
    CHECK_FALSE(ParameterSourceRewriter::editParameter(shared, "", "b", b).ok);
  }
}

TEST_CASE("ParameterSourceRewriter lists group names", "[parameter][rewriter]")
{
  const auto groups = ParameterSourceRewriter::groupNames(kDefSource);
  REQUIRE(groups == std::vector<std::string>{"Dimensions", "Options", "Extras"});
}

TEST_CASE("renameRemainingUses finishes a rename typed in the editor", "[parameter][rewriter]")
{
  using ParameterSourceRewriter::renameRemainingUses;
  const std::string typed =
    "duct_d = 75; // depth\n"
    "module m() { r = f(duct_w, downspout_d, \"downspout_d\"); } // downspout_d\n"
    "x = [downspout_d, v.downspout_d];\n";

  SECTION("uses are renamed; strings, comments and member access are not")
  {
    const auto r = renameRemainingUses(typed, "downspout_d", "duct_d");
    REQUIRE(r.ok);
    CHECK(r.replacements == 2);
    CHECK(r.text ==
          "duct_d = 75; // depth\n"
          "module m() { r = f(duct_w, duct_d, \"downspout_d\"); } // downspout_d\n"
          "x = [duct_d, v.downspout_d];\n");
  }
  SECTION("nothing left to rename")
  {
    const auto r = renameRemainingUses("duct_d = 75;\ncube(duct_d);\n", "downspout_d", "duct_d");
    REQUIRE(r.ok);
    CHECK(r.replacements == 0);
  }
  SECTION("refused while the old name is still defined or bound")
  {
    CHECK_FALSE(renameRemainingUses("a = 1;\nb = 2;\ncube(a);\n", "a", "b").ok);
    CHECK_FALSE(renameRemainingUses("b = 1;\nmodule m(a) { cube(a); }\n", "a", "b").ok);
    CHECK_FALSE(renameRemainingUses("b = 1;\nfor (a = [1:3]) cube(a);\n", "a", "b").ok);
  }
  SECTION("refused when a local binding of the new name would capture a use")
  {
    const auto r =
      renameRemainingUses("b = 1;\nmodule m(b) { cube(a); }\n", "a", "b");
    CHECK_FALSE(r.ok);
    CHECK(r.text == "b = 1;\nmodule m(b) { cube(a); }\n");
    CHECK_FALSE(renameRemainingUses("x = 1;\ncube(a);\n", "a", "b").ok);  // b not defined
  }
}
