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
#pragma once

#include <QString>
#include <QStringList>
#include <boost/property_tree/ptree.hpp>
#include <vector>

#include "core/customizer/ParameterObject.h"
#include "core/customizer/ParameterSet.h"

class ParameterCsvCodec
{
public:
  struct ImportResult {
    bool ok = false;
    QString errorMessage;
    int rowsAdded = 0;
    int rowsUpdated = 0;
    int rowsSkipped = 0;
    QStringList unknownColumns;
    QStringList validationWarnings;
    // Values from a `<design default>` row, if the CSV had one. Only valid cells are
    // included; the caller decides how to apply them (they live in the .scad source).
    bool hasDesignDefaults = false;
    ParameterSet designDefaults;
  };

  // Configuration name used for the script-defaults row. Not translated, so CSV files
  // are portable between locales; imports also accept the translated label.
  static QString designDefaultName();
  static bool isDesignDefaultName(const QString& name);

  // Low-level RFC-4180 CSV helpers
  static QString escapeField(const QString& field);
  static QString encodeRow(const QStringList& fields);
  static bool parseCsv(const QString& text, std::vector<QStringList>& outRows,
                       QString& outErrorMessage);

  // Parameter value formatting and validation shared across table and CSV codec
  static QString formatDefaultValue(const ParameterObject *parameter);
  static QString formatSetValue(const ParameterObject *parameter, const ParameterSet& set);
  static QString formatPropertyTreeValue(const ParameterObject *parameter,
                                          const boost::property_tree::ptree& encodedValue);
  static bool parseAndValidateValue(const ParameterObject *parameter, const QString& input,
                                      boost::property_tree::ptree& outValue, QString& errorReason);

  // High-level ParameterSets <-> CSV serialization
  static QString exportToString(const ParameterObjects& parameters, const ParameterSets& sets);
  static bool exportToFile(const QString& filePath, const ParameterObjects& parameters,
                           const ParameterSets& sets, QString& outErrorMessage);

  static ImportResult importFromString(const QString& csvText, const ParameterObjects& parameters,
                                       ParameterSets& sets);
  static ImportResult importFromFile(const QString& filePath, const ParameterObjects& parameters,
                                     ParameterSets& sets);
};
