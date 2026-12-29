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
#include "gui/parameter/ParameterCsvCodec.h"

#include <QTemporaryDir>
#include <catch2/catch_all.hpp>
#include <memory>
#include <string>
#include <vector>

namespace {

ParameterObjects makeDownspoutParameters()
{
  ParameterObjects params;
  params.push_back(std::make_unique<NumberParameter>("downspout_w", "Width", "Dimensions", 2.0,
                                                     1.0, 10.0, 0.5));
  params.push_back(std::make_unique<BoolParameter>("include_flange", "Add flange", "Options", true));
  params.push_back(std::make_unique<StringParameter>("label_text", "Label", "Options", "STD",
                                                     boost::optional<size_t>(32)));
  params.push_back(std::make_unique<VectorParameter>(
    "offset_vec", "Offset", "Position", std::vector<double>{0.0, 0.0, 0.0}, -100.0, 100.0, 1.0));
  params.push_back(std::make_unique<EnumParameter>(
    "profile", "Profile", "Options", 0,
    std::vector<EnumParameter::EnumItem>{{"rect", std::string("rect")},
                                         {"round", std::string("round")}}));
  return params;
}

}  // namespace

TEST_CASE("ParameterCsvCodec parses RFC-4180 records", "[parameter][csv]")
{
  SECTION("Handles CRLF, LF, quoted commas, and escaped double quotes")
  {
    const QString csv =
      "Configuration,offset_vec,label_text\r\n"
      "Cfg1,\"[50, 0, 0]\",\"Quote \"\"A\"\", B\"\n"
      "Cfg2,\"[-10, 20, 30]\",\"Line1\nLine2\"\r\n";

    std::vector<QStringList> rows;
    QString err;
    REQUIRE(ParameterCsvCodec::parseCsv(csv, rows, err));
    REQUIRE(err.isEmpty());
    REQUIRE(rows.size() == 3);
    REQUIRE(rows[0] == QStringList({"Configuration", "offset_vec", "label_text"}));
    REQUIRE(rows[1] == QStringList({"Cfg1", "[50, 0, 0]", "Quote \"A\", B"}));
    REQUIRE(rows[2] == QStringList({"Cfg2", "[-10, 20, 30]", "Line1\nLine2"}));
  }

  SECTION("Strips UTF-8 BOM")
  {
    const QString csv = QString(QChar(0xFEFF)) + "Configuration,downspout_w\r\nStd,2\r\n";
    std::vector<QStringList> rows;
    QString err;
    REQUIRE(ParameterCsvCodec::parseCsv(csv, rows, err));
    REQUIRE(rows.size() == 2);
    REQUIRE(rows[0][0] == "Configuration");
    REQUIRE(rows[1][1] == "2");
  }

  SECTION("Rejects unterminated quoted fields")
  {
    const QString csv = "Configuration,label_text\nCfg1,\"unterminated\n";
    std::vector<QStringList> rows;
    QString err;
    REQUIRE_FALSE(ParameterCsvCodec::parseCsv(csv, rows, err));
    REQUIRE_FALSE(err.isEmpty());
  }
}

TEST_CASE("ParameterCsvCodec round-trips ParameterSets", "[parameter][csv]")
{
  ParameterObjects params = makeDownspoutParameters();

  ParameterSet s1;
  s1.setName("2x3_Downspout_Standard");
  {
    boost::property_tree::ptree w;
    w.put_value<double>(2.5);
    s1["downspout_w"] = w;
    boost::property_tree::ptree b;
    b.put_value<bool>(false);
    s1["include_flange"] = b;
    boost::property_tree::ptree str;
    str.data() = "2x3, \"Std\"";
    s1["label_text"] = str;
    boost::property_tree::ptree vec;
    vec.data() = "[10, 20, 30]";
    s1["offset_vec"] = vec;
    boost::property_tree::ptree en;
    en.data() = "round";
    s1["profile"] = en;
  }

  ParameterSets original;
  original.push_back(s1);

  QTemporaryDir tempDir;
  REQUIRE(tempDir.isValid());
  const QString csvPath = tempDir.filePath("configs.csv");

  QString exportErr;
  REQUIRE(ParameterCsvCodec::exportToFile(csvPath, params, original, exportErr));
  REQUIRE(exportErr.isEmpty());

  ParameterSets imported;
  const auto res = ParameterCsvCodec::importFromFile(csvPath, params, imported);
  REQUIRE(res.ok);
  REQUIRE(res.rowsAdded == 1);
  REQUIRE(res.rowsUpdated == 0);
  REQUIRE(res.unknownColumns.isEmpty());
  REQUIRE(res.validationWarnings.isEmpty());
  REQUIRE(imported.size() == 1);
  REQUIRE(imported[0].name() == "2x3_Downspout_Standard");
  REQUIRE(ParameterCsvCodec::formatSetValue(params[0].get(), imported[0]) == "2.5");
  REQUIRE(ParameterCsvCodec::formatSetValue(params[1].get(), imported[0]) == "false");
  REQUIRE(ParameterCsvCodec::formatSetValue(params[2].get(), imported[0]) == "2x3, \"Std\"");
  REQUIRE(ParameterCsvCodec::formatSetValue(params[3].get(), imported[0]) == "[10, 20, 30]");
  REQUIRE(ParameterCsvCodec::formatSetValue(params[4].get(), imported[0]) == "round");
}

TEST_CASE("ParameterCsvCodec handles partial columns, unknown columns, and collisions",
          "[parameter][csv]")
{
  ParameterObjects params = makeDownspoutParameters();

  ParameterSet existing;
  existing.setName("ExistingCfg");
  {
    boost::property_tree::ptree w;
    w.put_value<double>(3.0);
    existing["downspout_w"] = w;
    boost::property_tree::ptree b;
    b.put_value<bool>(false);
    existing["include_flange"] = b;
  }

  ParameterSets sets;
  sets.push_back(existing);

  // CSV omits include_flange, profile, label_text; adds unknown_col1 & unknown_col2;
  // collides on ExistingCfg and adds NewCfg.
  const QString csv =
    "Configuration,downspout_w,unknown_col1,offset_vec,unknown_col2\r\n"
    "ExistingCfg,4,foo,\"[50, 0, 0]\",bar\r\n"
    "NewCfg,not_a_number,baz,\"[1, 2, 3]\",qux\r\n";

  const auto res = ParameterCsvCodec::importFromString(csv, params, sets);
  REQUIRE(res.ok);
  REQUIRE(res.rowsUpdated == 1);
  REQUIRE(res.rowsAdded == 1);
  REQUIRE(res.unknownColumns == QStringList({"unknown_col1", "unknown_col2"}));
  REQUIRE(res.validationWarnings.size() == 1);
  REQUIRE(sets.size() == 2);

  // ExistingCfg updated in place at index 0; omitted include_flange reverted to script default (true).
  REQUIRE(sets[0].name() == "ExistingCfg");
  REQUIRE(ParameterCsvCodec::formatSetValue(params[0].get(), sets[0]) == "4");
  REQUIRE(ParameterCsvCodec::formatSetValue(params[1].get(), sets[0]) == "true");
  REQUIRE(ParameterCsvCodec::formatSetValue(params[3].get(), sets[0]) == "[50, 0, 0]");

  // NewCfg appended at index 1; invalid downspout_w fell back to default (2), valid offset_vec kept.
  REQUIRE(sets[1].name() == "NewCfg");
  REQUIRE(ParameterCsvCodec::formatSetValue(params[0].get(), sets[1]) == "2");
  REQUIRE(ParameterCsvCodec::formatSetValue(params[3].get(), sets[1]) == "[1, 2, 3]");
}
