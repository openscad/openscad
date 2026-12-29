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
#include <boost/property_tree/ptree.hpp>
#include <catch2/catch_all.hpp>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/customizer/ParameterObject.h"
#include "core/customizer/ParameterSet.h"
#include "gui/parameter/ParameterTableWidget.h"

namespace {

ParameterObjects makeParameters()
{
  ParameterObjects params;
  params.push_back(std::make_unique<NumberParameter>("downspout_w", "Width", "Dimensions", 2.0,
                                                     1.0, 10.0, 0.5));
  params.push_back(std::make_unique<BoolParameter>("include_flange", "Add flange", "Options", true));
  return params;
}

ParameterSet makeSet(const std::string& name, double width)
{
  ParameterSet set;
  set.setName(name);
  boost::property_tree::ptree w;
  w.put_value<double>(width);
  set["downspout_w"] = w;
  return set;
}

}  // namespace

TEST_CASE("ParameterTableModel layout", "[parameter][table]")
{
  ParameterObjects params = makeParameters();
  ParameterSets sets;
  sets.push_back(makeSet("2x3_Standard", 2.0));
  sets.push_back(makeSet("3x4_Offset50", 3.0));

  ParameterTableModel model;
  model.setSourceData(&params, &sets);

  REQUIRE(model.rowCount() == 3);  // <design default> + 2 sets
  REQUIRE(model.columnCount() == ParameterTableModel::kFirstParamColumn + 2);
  REQUIRE(model.headerData(ParameterTableModel::kExportColumn, Qt::Horizontal).toString() == "Export");
  REQUIRE(model.headerData(ParameterTableModel::kConfigurationColumn, Qt::Horizontal).toString() ==
          "Configuration");
  REQUIRE(model.headerData(ParameterTableModel::kFirstParamColumn, Qt::Horizontal).toString() ==
          "downspout_w");
  REQUIRE(model.columnForParameter("include_flange") == ParameterTableModel::kFirstParamColumn + 1);

  REQUIRE(model.data(model.index(2, ParameterTableModel::kConfigurationColumn)).toString() ==
          "3x4_Offset50");
  REQUIRE(model.data(model.index(2, ParameterTableModel::kFirstParamColumn)).toString() == "3");

  SECTION("Overrides are detected against script defaults")
  {
    REQUIRE_FALSE(model.isCellOverridden(1, ParameterTableModel::kFirstParamColumn));  // 2 == default
    REQUIRE(model.isCellOverridden(2, ParameterTableModel::kFirstParamColumn));        // 3 != default
    REQUIRE_FALSE(model.isCellOverridden(2, ParameterTableModel::kFirstParamColumn + 1));  // not set
  }

  SECTION("Export column is checkable on every row, other columns are not")
  {
    for (int row = 0; row < model.rowCount(); ++row) {
      REQUIRE(model.flags(model.index(row, ParameterTableModel::kExportColumn)) &
              Qt::ItemIsUserCheckable);
      REQUIRE_FALSE(model.flags(model.index(row, ParameterTableModel::kExportColumn)) &
                    Qt::ItemIsEditable);
    }
    REQUIRE_FALSE(model.flags(model.index(1, ParameterTableModel::kFirstParamColumn)) &
                  Qt::ItemIsUserCheckable);
    REQUIRE(model.flags(model.index(0, ParameterTableModel::kFirstParamColumn)) &
            Qt::ItemIsEditable);
    REQUIRE_FALSE(model.flags(model.index(0, ParameterTableModel::kConfigurationColumn)) &
                  Qt::ItemIsEditable);
  }
}

TEST_CASE("ParameterTableModel batch-export selection", "[parameter][table]")
{
  ParameterObjects params = makeParameters();
  ParameterSets sets;
  sets.push_back(makeSet("A", 2.0));
  sets.push_back(makeSet("B", 3.0));
  sets.push_back(makeSet("C", 4.0));

  ParameterTableModel model;
  model.setSourceData(&params, &sets);
  const auto exportIdx = [&](int row) { return model.index(row, ParameterTableModel::kExportColumn); };

  REQUIRE(model.checkedRowCount() == 0);
  REQUIRE(model.data(exportIdx(1), Qt::CheckStateRole).toInt() == Qt::Unchecked);

  REQUIRE(model.setData(exportIdx(1), Qt::Checked, Qt::CheckStateRole));
  REQUIRE(model.setData(exportIdx(3), Qt::Checked, Qt::CheckStateRole));
  REQUIRE(model.data(exportIdx(1), Qt::CheckStateRole).toInt() == Qt::Checked);
  REQUIRE(model.checkedRows() == std::vector<int>{1, 3});

  SECTION("Default row can be selected")
  {
    model.setRowChecked(0, true);
    REQUIRE(model.checkedRows() == std::vector<int>{0, 1, 3});
  }

  SECTION("Check state follows a rename")
  {
    REQUIRE(model.setData(model.index(1, ParameterTableModel::kConfigurationColumn), "A_renamed"));
    REQUIRE(sets[0].name() == "A_renamed");
    REQUIRE(model.isRowChecked(1));
  }

  SECTION("Check state follows rows when one above is removed")
  {
    sets.erase(sets.begin());  // remove "A" (row 1)
    model.notifyRowRemoved(1);
    REQUIRE(model.rowCount() == 3);
    REQUIRE(model.checkedRows() == std::vector<int>{2});  // "C" moved from row 3 to 2
  }

  SECTION("Toggle all")
  {
    model.setAllRowsChecked(true);
    REQUIRE(model.checkedRowCount() == 4);
    model.setAllRowsChecked(false);
    REQUIRE(model.checkedRowCount() == 0);
  }

  SECTION("Selection-changed signal reports the count")
  {
    int lastCount = -1;
    QObject::connect(&model, &ParameterTableModel::exportSelectionChanged,
                     [&lastCount](int count) { lastCount = count; });
    model.setRowChecked(2, true);
    REQUIRE(lastCount == 3);
    lastCount = -1;
    model.setRowChecked(2, true);  // no change, no signal
    REQUIRE(lastCount == -1);
  }
}

TEST_CASE("ParameterTableModel rejects invalid edits", "[parameter][table]")
{
  ParameterObjects params = makeParameters();
  ParameterSets sets;
  sets.push_back(makeSet("A", 2.0));
  ParameterTableModel model;
  model.setSourceData(&params, &sets);

  const QModelIndex widthIdx = model.index(1, ParameterTableModel::kFirstParamColumn);
  REQUIRE_FALSE(model.setData(widthIdx, "abc"));
  REQUIRE(model.data(widthIdx).toString() == "2");
  REQUIRE(model.setData(widthIdx, "5.5"));
  REQUIRE(model.data(widthIdx).toString() == "5.5");

  // Row 0 (script defaults) does not store edits itself: it requests a source
  // rewrite, and still shows the script default until the source is re-parsed.
  const QModelIndex defaultIdx = model.index(0, ParameterTableModel::kFirstParamColumn);
  REQUIRE(model.setData(defaultIdx, "4"));
  REQUIRE(model.data(defaultIdx).toString() != "4");
  REQUIRE_FALSE(model.setData(model.index(0, ParameterTableModel::kConfigurationColumn), "X"));
  // Duplicate or reserved names are refused.
  sets.push_back(makeSet("B", 3.0));
  model.refresh();
  REQUIRE_FALSE(model.setData(model.index(2, ParameterTableModel::kConfigurationColumn), "A"));
  REQUIRE_FALSE(model.setData(model.index(2, ParameterTableModel::kConfigurationColumn), "  "));
}

TEST_CASE("ParameterTableModel sanitizes configuration names for file names", "[parameter][table]")
{
  REQUIRE(ParameterTableModel::sanitizeFileComponent("2x3_Downspout_Standard") ==
          "2x3_Downspout_Standard");
  REQUIRE(ParameterTableModel::sanitizeFileComponent("3x4 Offset/50") == "3x4_Offset_50");
  REQUIRE(ParameterTableModel::sanitizeFileComponent("a:b*c?\"<>|d") == "a_b_c_d");
  REQUIRE(ParameterTableModel::sanitizeFileComponent("../evil") == "evil");
  REQUIRE(ParameterTableModel::sanitizeFileComponent("trailing.") == "trailing");
  REQUIRE(ParameterTableModel::sanitizeFileComponent("  ") == "config");
  REQUIRE(ParameterTableModel::sanitizeFileComponent("Größe 2") == "Größe_2");
}

TEST_CASE("ParameterTableModel ignores edits that keep the value", "[parameter][table]")
{
  ParameterObjects params = makeParameters();
  ParameterSets sets;
  sets.push_back(makeSet("A", 5.0));
  ParameterTableModel model;
  model.setSourceData(&params, &sets);

  int edited = 0;
  QObject::connect(&model, &ParameterTableModel::parameterCellEdited, [&] { ++edited; });
  const QModelIndex widthIdx = model.index(1, ParameterTableModel::kFirstParamColumn);
  REQUIRE_FALSE(model.setData(widthIdx, "5.00"));
  REQUIRE_FALSE(model.setData(widthIdx, "5"));
  // A parameter the set doesn't store shows the script default; typing that default is a no-op too.
  const QModelIndex flangeIdx = model.index(1, ParameterTableModel::kFirstParamColumn + 1);
  REQUIRE_FALSE(model.setData(flangeIdx, "true"));
  CHECK(edited == 0);
  CHECK(sets[0].find("include_flange") == sets[0].end());

  REQUIRE(model.setData(widthIdx, "6"));
  CHECK(edited == 1);
}

TEST_CASE("ParameterSets keeps extra top-level entries such as the viewport", "[parameter][table]")
{
  const auto path =
    (std::filesystem::temp_directory_path() / "openscad_paramsets_extra_test.json").string();
  {
    std::ofstream out(path);
    out << R"({"fileFormatVersion": "1", "parameterSets": {"A": {"downspout_w": "3"}},)"
        << R"( "viewport": {"vpt": "1, 2, 3", "vpd": "140"}})";
  }
  ParameterSets sets;
  REQUIRE(sets.readFile(path));
  REQUIRE(sets.size() == 1);
  CHECK(sets.extra.get<std::string>("viewport.vpt") == "1, 2, 3");

  sets.extra.put("viewport.vpd", "200");
  sets.writeFile(path);

  ParameterSets reread;
  REQUIRE(reread.readFile(path));
  REQUIRE(reread.size() == 1);
  CHECK(reread[0].name() == "A");
  CHECK(reread.extra.get<std::string>("viewport.vpt") == "1, 2, 3");
  CHECK(reread.extra.get<std::string>("viewport.vpd") == "200");
  CHECK(reread.extra.count("parameterSets") == 0);
  std::filesystem::remove(path);
}

TEST_CASE("ParameterTableModel hides columns by parameter name", "[parameter][table]")
{
  ParameterObjects params = makeParameters();
  ParameterSets sets;
  ParameterTableModel model;
  model.setSourceData(&params, &sets);
  const int width = ParameterTableModel::kFirstParamColumn;
  const int flange = width + 1;

  int changes = 0;
  QObject::connect(&model, &ParameterTableModel::hiddenColumnsChanged, [&] { ++changes; });

  // Without configurations there is nothing to compare.
  CHECK(model.constantColumns().empty());

  sets.push_back(makeSet("Same", 2.0));
  model.refresh();
  CHECK(model.constantColumns() == std::vector<int>{width, flange});
  sets.push_back(makeSet("Wide", 3.0));
  model.refresh();
  CHECK(model.constantColumns() == std::vector<int>{flange});

  model.setColumnsHidden(model.constantColumns(), true);
  CHECK(changes == 1);
  CHECK(model.isColumnHidden(flange));
  CHECK_FALSE(model.isColumnHidden(width));
  CHECK(model.hiddenColumnCount() == 1);
  // The column is still there, with its values.
  CHECK(model.columnCount() == flange + 1);
  CHECK(model.data(model.index(1, flange)).toString() == "true");

  // The Export and Configuration columns can't be hidden; no change, no signal.
  model.setColumnsHidden({ParameterTableModel::kExportColumn,
                          ParameterTableModel::kConfigurationColumn, flange, 99}, true);
  CHECK(changes == 1);
  CHECK(model.hiddenColumnCount() == 1);

  // The setting follows the name, not the position.
  std::swap(params[0], params[1]);
  model.refresh();
  CHECK(model.isColumnHidden(width));
  CHECK_FALSE(model.isColumnHidden(flange));

  model.setColumnsHidden({width, flange}, false);
  CHECK(changes == 2);
  CHECK(model.hiddenColumnCount() == 0);
}
