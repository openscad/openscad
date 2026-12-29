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
#include "gui/parameter/ParameterRenameDetector.h"

#include <catch2/catch_all.hpp>
#include <memory>
#include <string>
#include <vector>

#include "gui/parameter/ParameterTableWidget.h"

namespace {

std::unique_ptr<ParameterObject> number(const std::string& name)
{
  return std::make_unique<NumberParameter>(name, "", "G", 1.0, boost::none, boost::none,
                                           boost::none);
}

std::unique_ptr<ParameterObject> boolean(const std::string& name)
{
  return std::make_unique<BoolParameter>(name, "", "G", true);
}

ParameterSet makeSet(const std::string& setName,
                     const std::vector<std::pair<std::string, std::string>>& values)
{
  ParameterSet set;
  set.setName(setName);
  for (const auto& [key, value] : values) set[key].put_value(value);
  return set;
}

}  // namespace

TEST_CASE("ParameterRenameDetector pairs renamed parameters", "[parameter][rename]")
{
  ParameterObjects before;
  before.push_back(number("width"));
  before.push_back(number("height"));
  before.push_back(boolean("flange"));

  SECTION("Rename in place")
  {
    ParameterObjects after;
    after.push_back(number("w"));
    after.push_back(number("height"));
    after.push_back(boolean("flange"));
    const auto renames = ParameterRenameDetector::detect(before, after);
    REQUIRE(renames.size() == 1);
    CHECK(renames[0].from == "width");
    CHECK(renames[0].to == "w");
  }

  SECTION("Rename and move, unique by type")
  {
    ParameterObjects after;
    after.push_back(number("width"));
    after.push_back(number("height"));
    after.push_back(boolean("has_flange"));  // same position anyway
    after.push_back(number("depth"));        // new parameter, nothing removed of this type
    const auto renames = ParameterRenameDetector::detect(before, after);
    REQUIRE(renames.size() == 1);
    CHECK(renames[0].from == "flange");
    CHECK(renames[0].to == "has_flange");
  }

  SECTION("Moved to another position, only candidate of its type")
  {
    ParameterObjects after;
    after.push_back(boolean("use_flange"));
    after.push_back(number("width"));
    after.push_back(number("height"));
    const auto renames = ParameterRenameDetector::detect(before, after);
    REQUIRE(renames.size() == 1);
    CHECK(renames[0].from == "flange");
    CHECK(renames[0].to == "use_flange");
  }

  SECTION("Type change is not a rename")
  {
    ParameterObjects after;
    after.push_back(boolean("width2"));
    after.push_back(number("height"));
    after.push_back(boolean("flange"));
    CHECK(ParameterRenameDetector::detect(before, after).empty());
  }

  SECTION("Ambiguous additions are not paired")
  {
    ParameterObjects after;
    after.push_back(number("height"));
    after.push_back(boolean("flange"));
    after.push_back(number("a"));
    after.push_back(number("b"));
    CHECK(ParameterRenameDetector::detect(before, after).empty());
  }

  SECTION("Plain additions and removals are not renames")
  {
    ParameterObjects added;
    added.push_back(number("width"));
    added.push_back(number("height"));
    added.push_back(boolean("flange"));
    added.push_back(number("depth"));
    CHECK(ParameterRenameDetector::detect(before, added).empty());

    ParameterObjects removed;
    removed.push_back(number("width"));
    removed.push_back(boolean("flange"));
    CHECK(ParameterRenameDetector::detect(before, removed).empty());
  }
}

TEST_CASE("ParameterRenameDetector moves saved values", "[parameter][rename]")
{
  ParameterSets sets;
  sets.push_back(makeSet("A", {{"width", "3"}, {"height", "4"}}));
  sets.push_back(makeSet("B", {{"height", "5"}}));
  sets.push_back(makeSet("C", {{"width", "6"}, {"w", "7"}}));

  const int moved = ParameterRenameDetector::applyToSets(sets, {{"width", "w"}});
  CHECK(moved == 1);
  CHECK(sets[0].count("width") == 0);
  CHECK(sets[0].at("w").data() == "3");
  CHECK(sets[0].at("height").data() == "4");
  CHECK(sets[1].count("w") == 0);
  CHECK(sets[2].count("width") == 0);
  CHECK(sets[2].at("w").data() == "7");  // existing value is kept

  SECTION("Chained renames do not collide")
  {
    ParameterSets chain;
    chain.push_back(makeSet("A", {{"a", "1"}, {"b", "2"}}));
    ParameterRenameDetector::applyToSets(chain, {{"a", "b"}, {"b", "c"}});
    CHECK(chain[0].at("b").data() == "1");
    CHECK(chain[0].at("c").data() == "2");
    CHECK(chain[0].count("a") == 0);
  }
}

TEST_CASE("Editing a design default cell requests a source update", "[parameter][table]")
{
  ParameterObjects params;
  params.push_back(number("width"));
  ParameterSets sets;
  ParameterTableModel model;
  model.setSourceData(&params, &sets);

  const QModelIndex cell = model.index(0, ParameterTableModel::kFirstParamColumn);
  CHECK((model.flags(cell) & Qt::ItemIsEditable));
  CHECK_FALSE((model.flags(model.index(0, ParameterTableModel::kConfigurationColumn)) &
               Qt::ItemIsEditable));

  QString editedName, editedValue;
  int emitted = 0;
  QObject::connect(&model, &ParameterTableModel::designDefaultEdited,
                   [&](const QString& name, const QString& value) {
                     ++emitted;
                     editedName = name;
                     editedValue = value;
                   });

  CHECK(model.setData(cell, QString("2.5")));
  CHECK(emitted == 1);
  CHECK(editedName == "width");
  CHECK(editedValue == "2.5");

  CHECK_FALSE(model.setData(cell, QString("1")));  // unchanged
  CHECK_FALSE(model.setData(cell, QString("abc")));  // invalid
  CHECK(emitted == 1);
}
