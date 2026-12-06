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

#include <QFile>
#include <QLocale>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "core/str_utf8_wrapper.h"
#include "gui/qtgettext.h"  // IWYU pragma: keep
#include "utils/printutils.h"

namespace {

QString formatDouble(double v)
{
  if (v == 0.0) {
    v = 0.0;
  }
  return QString::number(v, 'g', 15);
}

QString formatVector(const std::vector<double>& values)
{
  QStringList parts;
  parts.reserve(static_cast<int>(values.size()));
  for (double v : values) {
    parts.append(formatDouble(v));
  }
  return QStringLiteral("[%1]").arg(parts.join(QStringLiteral(", ")));
}

double clampOptional(double v, const boost::optional<double>& minimum,
                     const boost::optional<double>& maximum)
{
  if (minimum && v < *minimum) {
    v = *minimum;
  }
  if (maximum && v > *maximum) {
    v = *maximum;
  }
  return v;
}

}  // namespace

QString ParameterCsvCodec::escapeField(const QString& field)
{
  const bool needsQuotes = field.contains(',') || field.contains('"') || field.contains('\n') ||
                           field.contains('\r');
  if (!needsQuotes) {
    return field;
  }
  QString escaped = field;
  escaped.replace(QStringLiteral("\""), QStringLiteral("\"\""));
  return QStringLiteral("\"%1\"").arg(escaped);
}

QString ParameterCsvCodec::encodeRow(const QStringList& fields)
{
  QStringList escaped;
  escaped.reserve(fields.size());
  for (const QString& field : fields) {
    escaped.append(escapeField(field));
  }
  return escaped.join(QStringLiteral(","));
}

bool ParameterCsvCodec::parseCsv(const QString& text, std::vector<QStringList>& outRows,
                                 QString& outErrorMessage)
{
  outRows.clear();
  outErrorMessage.clear();

  QString input = text;
  if (!input.isEmpty() && input.at(0) == QChar(0xFEFF)) {
    input.remove(0, 1);
  }
  if (input.isEmpty()) {
    return true;
  }

  enum class State { StartOfField, UnquotedField, QuotedField, QuoteInQuotedField };
  State state = State::StartOfField;

  QStringList currentRow;
  QString currentField;

  const auto finishRow = [&]() {
    currentRow.append(currentField);
    currentField.clear();
    // Ignore a completely empty trailing line produced by trailing newline at EOF.
    const bool singleEmpty = currentRow.size() == 1 && currentRow[0].isEmpty();
    if (!singleEmpty) {
      outRows.push_back(std::move(currentRow));
    }
    currentRow.clear();
    state = State::StartOfField;
  };

  const int n = input.size();
  for (int i = 0; i < n; ++i) {
    const QChar ch = input.at(i);

    switch (state) {
    case State::StartOfField:
      if (ch == '"') {
        state = State::QuotedField;
      } else if (ch == ',') {
        currentRow.append(QString());
      } else if (ch == '\r') {
        if (i + 1 < n && input.at(i + 1) == '\n') {
          ++i;
        }
        finishRow();
      } else if (ch == '\n') {
        finishRow();
      } else {
        currentField.append(ch);
        state = State::UnquotedField;
      }
      break;

    case State::UnquotedField:
      if (ch == ',') {
        currentRow.append(currentField);
        currentField.clear();
        state = State::StartOfField;
      } else if (ch == '\r') {
        if (i + 1 < n && input.at(i + 1) == '\n') {
          ++i;
        }
        finishRow();
      } else if (ch == '\n') {
        finishRow();
      } else if (ch == '"') {
        outErrorMessage = QString(_("Unexpected quote in unquoted CSV field"));
        return false;
      } else {
        currentField.append(ch);
      }
      break;

    case State::QuotedField:
      if (ch == '"') {
        state = State::QuoteInQuotedField;
      } else {
        currentField.append(ch);
      }
      break;

    case State::QuoteInQuotedField:
      if (ch == '"') {
        currentField.append('"');
        state = State::QuotedField;
      } else if (ch == ',') {
        currentRow.append(currentField);
        currentField.clear();
        state = State::StartOfField;
      } else if (ch == '\r') {
        if (i + 1 < n && input.at(i + 1) == '\n') {
          ++i;
        }
        finishRow();
      } else if (ch == '\n') {
        finishRow();
      } else {
        outErrorMessage = QString(_("Unexpected character after closing quote in CSV field"));
        return false;
      }
      break;
    }
  }

  if (state == State::QuotedField) {
    outErrorMessage = QString(_("Unterminated quoted field in CSV"));
    return false;
  }

  if (state == State::UnquotedField || state == State::QuoteInQuotedField || !currentRow.isEmpty()) {
    currentRow.append(currentField);
    outRows.push_back(std::move(currentRow));
  }

  return true;
}

QString ParameterCsvCodec::formatDefaultValue(const ParameterObject *parameter)
{
  if (!parameter) {
    return {};
  }

  switch (parameter->type()) {
  case ParameterObject::ParameterType::Bool: {
    const auto *p = static_cast<const BoolParameter *>(parameter);
    return p->defaultValue ? QStringLiteral("true") : QStringLiteral("false");
  }
  case ParameterObject::ParameterType::String: {
    const auto *p = static_cast<const StringParameter *>(parameter);
    return QString::fromStdString(p->defaultValue);
  }
  case ParameterObject::ParameterType::Number: {
    const auto *p = static_cast<const NumberParameter *>(parameter);
    return formatDouble(p->defaultValue);
  }
  case ParameterObject::ParameterType::Vector: {
    const auto *p = static_cast<const VectorParameter *>(parameter);
    return formatVector(p->defaultValue);
  }
  case ParameterObject::ParameterType::Enum: {
    const auto *p = static_cast<const EnumParameter *>(parameter);
    if (p->defaultValueIndex < 0 ||
        static_cast<size_t>(p->defaultValueIndex) >= p->items.size()) {
      return {};
    }
    const EnumParameter::EnumValue& itemValue =
      p->items[static_cast<size_t>(p->defaultValueIndex)].value;
    if (const auto *doubleVal = std::get_if<double>(&itemValue)) {
      return formatDouble(*doubleVal);
    }
    return QString::fromStdString(std::get<std::string>(itemValue));
  }
  }
  return {};
}

QString ParameterCsvCodec::formatSetValue(const ParameterObject *parameter,
                                          const ParameterSet& set)
{
  if (!parameter) {
    return {};
  }

  const auto it = set.find(parameter->name());
  if (it == set.end()) {
    return formatDefaultValue(parameter);
  }
  return formatPropertyTreeValue(parameter, it->second);
}

QString ParameterCsvCodec::formatPropertyTreeValue(
  const ParameterObject *parameter, const boost::property_tree::ptree& encodedValue)
{
  if (!parameter) {
    return QString::fromStdString(encodedValue.data());
  }

  switch (parameter->type()) {
  case ParameterObject::ParameterType::Bool: {
    if (const auto decoded = encodedValue.get_value_optional<bool>()) {
      return *decoded ? QStringLiteral("true") : QStringLiteral("false");
    }
    break;
  }
  case ParameterObject::ParameterType::Number: {
    if (const auto decoded = encodedValue.get_value_optional<double>()) {
      return formatDouble(*decoded);
    }
    break;
  }
  case ParameterObject::ParameterType::Enum: {
    if (const auto decoded = encodedValue.get_value_optional<double>()) {
      return formatDouble(*decoded);
    }
    break;
  }
  case ParameterObject::ParameterType::Vector: {
    const QString raw = QString::fromStdString(encodedValue.data()).trimmed();
    if (raw.startsWith('[') && raw.endsWith(']')) {
      const QStringList parts = raw.mid(1, raw.size() - 2).split(',');
      std::vector<double> values;
      values.reserve(static_cast<size_t>(parts.size()));
      bool allValid = !parts.isEmpty();
      for (const QString& part : parts) {
        bool ok = false;
        const double v = QLocale::c().toDouble(part.trimmed(), &ok);
        if (!ok || !std::isfinite(v)) {
          allValid = false;
          break;
        }
        values.push_back(v);
      }
      if (allValid) {
        return formatVector(values);
      }
    }
    break;
  }
  case ParameterObject::ParameterType::String:
    break;
  }

  return QString::fromStdString(encodedValue.data());
}

bool ParameterCsvCodec::parseAndValidateValue(const ParameterObject *parameter,
                                              const QString& input,
                                              boost::property_tree::ptree& outValue,
                                              QString& errorReason)
{
  if (!parameter) {
    errorReason = QString(_("unknown parameter"));
    return false;
  }

  switch (parameter->type()) {
  case ParameterObject::ParameterType::Bool: {
    const QString lowered = input.trimmed().toLower();
    if (lowered == QStringLiteral("true") || lowered == QStringLiteral("1")) {
      outValue.put_value<bool>(true);
      return true;
    }
    if (lowered == QStringLiteral("false") || lowered == QStringLiteral("0")) {
      outValue.put_value<bool>(false);
      return true;
    }
    errorReason = QString(_("expected 'true' or 'false'"));
    return false;
  }
  case ParameterObject::ParameterType::String: {
    const auto *strParam = static_cast<const StringParameter *>(parameter);
    std::string val = input.toStdString();
    if (strParam->maximumSize && val.size() > *strParam->maximumSize) {
      val = val.substr(0, *strParam->maximumSize);
    }
    outValue.data() = val;
    return true;
  }
  case ParameterObject::ParameterType::Number: {
    const auto *numParam = static_cast<const NumberParameter *>(parameter);
    bool ok = false;
    const double parsed = QLocale::c().toDouble(input.trimmed(), &ok);
    if (!ok || !std::isfinite(parsed)) {
      errorReason = QString(_("expected a finite number"));
      return false;
    }
    const double clamped = clampOptional(parsed, numParam->minimum, numParam->maximum);
    outValue.put_value<double>(clamped);
    return true;
  }
  case ParameterObject::ParameterType::Vector: {
    const auto *vecParam = static_cast<const VectorParameter *>(parameter);
    const QString trimmed = input.trimmed();
    if (!trimmed.startsWith('[') || !trimmed.endsWith(']')) {
      errorReason = QString(_("expected bracketed vector like [1, 2, 3]"));
      return false;
    }
    const QString inner = trimmed.mid(1, trimmed.size() - 2).trimmed();
    const QStringList parts = inner.isEmpty() ? QStringList() : inner.split(',');
    if (static_cast<size_t>(parts.size()) != vecParam->defaultValue.size()) {
      errorReason = QString(_("expected %1 vector elements")).arg(vecParam->defaultValue.size());
      return false;
    }
    std::vector<double> values;
    values.reserve(vecParam->defaultValue.size());
    for (const QString& part : parts) {
      bool ok = false;
      const double v = QLocale::c().toDouble(part.trimmed(), &ok);
      if (!ok || !std::isfinite(v)) {
        errorReason = QString(_("expected finite numbers inside vector"));
        return false;
      }
      values.push_back(clampOptional(v, vecParam->minimum, vecParam->maximum));
    }
    outValue.data() = formatVector(values).toStdString();
    return true;
  }
  case ParameterObject::ParameterType::Enum: {
    const auto *enumParam = static_cast<const EnumParameter *>(parameter);
    const QString trimmed = input.trimmed();
    bool okDouble = false;
    const double asDouble = QLocale::c().toDouble(trimmed, &okDouble);
    const std::string asString = input.toStdString();
    const std::string trimmedString = trimmed.toStdString();

    for (const auto& item : enumParam->items) {
      if (const auto *itemDouble = std::get_if<double>(&item.value)) {
        if ((okDouble && std::isfinite(asDouble) && *itemDouble == asDouble) ||
            item.key == trimmedString) {
          outValue.put_value<double>(*itemDouble);
          return true;
        }
      } else {
        const auto& itemString = std::get<std::string>(item.value);
        if (itemString == asString || item.key == trimmedString) {
          outValue.data() = itemString;
          return true;
        }
      }
    }
    errorReason = QString(_("value is not a valid enum option"));
    return false;
  }
  }

  errorReason = QString(_("unsupported parameter type"));
  return false;
}

QString ParameterCsvCodec::designDefaultName()
{
  return QStringLiteral("<design default>");
}

bool ParameterCsvCodec::isDesignDefaultName(const QString& name)
{
  return name == designDefaultName() || name == QString(_("<design default>"));
}

QString ParameterCsvCodec::exportToString(const ParameterObjects& parameters,
                                          const ParameterSets& sets)
{
  QStringList lines;
  lines.reserve(2 + static_cast<int>(sets.size()));

  QStringList header;
  header.reserve(1 + static_cast<int>(parameters.size()));
  header.append(QStringLiteral("Configuration"));
  for (const auto& param : parameters) {
    header.append(QString::fromStdString(param->name()));
  }
  lines.append(encodeRow(header));

  QStringList defaultsRow;
  defaultsRow.reserve(1 + static_cast<int>(parameters.size()));
  defaultsRow.append(designDefaultName());
  for (const auto& param : parameters) {
    defaultsRow.append(formatDefaultValue(param.get()));
  }
  lines.append(encodeRow(defaultsRow));

  for (const ParameterSet& set : sets) {
    QStringList row;
    row.reserve(1 + static_cast<int>(parameters.size()));
    row.append(QString::fromStdString(set.name()));
    for (const auto& param : parameters) {
      row.append(formatSetValue(param.get(), set));
    }
    lines.append(encodeRow(row));
  }

  return lines.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n");
}

bool ParameterCsvCodec::exportToFile(const QString& filePath, const ParameterObjects& parameters,
                                     const ParameterSets& sets, QString& outErrorMessage)
{
  QFile file(filePath);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    outErrorMessage = file.errorString();
    return false;
  }

  const QByteArray utf8 = exportToString(parameters, sets).toUtf8();
  if (file.write(utf8) != utf8.size()) {
    outErrorMessage = file.errorString();
    return false;
  }
  file.close();
  return true;
}

ParameterCsvCodec::ImportResult ParameterCsvCodec::importFromString(
  const QString& csvText, const ParameterObjects& parameters, ParameterSets& sets)
{
  ImportResult result;

  std::vector<QStringList> rows;
  if (!parseCsv(csvText, rows, result.errorMessage)) {
    return result;
  }
  if (rows.empty()) {
    result.errorMessage = QString(_("CSV file is empty"));
    return result;
  }

  const QStringList& header = rows[0];
  if (header.isEmpty() || header[0].trimmed().compare(QStringLiteral("Configuration"),
                                                      Qt::CaseInsensitive) != 0) {
    result.errorMessage = QString(_("CSV header must start with 'Configuration' column"));
    return result;
  }

  std::map<std::string, const ParameterObject *> paramByName;
  for (const auto& param : parameters) {
    paramByName[param->name()] = param.get();
  }

  std::vector<const ParameterObject *> columnParams(static_cast<size_t>(header.size()), nullptr);
  for (int col = 1; col < header.size(); ++col) {
    const QString rawCol = header[col].trimmed();
    const std::string normalizedName = normalize_utf8_nfc(rawCol.toStdString());
    const auto it = paramByName.find(normalizedName);
    if (it != paramByName.end()) {
      columnParams[static_cast<size_t>(col)] = it->second;
    } else if (!rawCol.isEmpty()) {
      result.unknownColumns.append(rawCol);
    }
  }

  if (!result.unknownColumns.isEmpty()) {
    LOG(message_group::Warning,
        "CSV import skipped unknown column(s): %1$s",
        result.unknownColumns.join(QStringLiteral(", ")).toStdString());
  }

  std::map<std::string, size_t> existingByName;
  for (size_t i = 0; i < sets.size(); ++i) {
    existingByName[sets[i].name()] = i;
  }

  for (size_t r = 1; r < rows.size(); ++r) {
    const QStringList& row = rows[r];
    if (row.isEmpty()) {
      ++result.rowsSkipped;
      continue;
    }

    const QString configName = row[0].trimmed();
    if (configName.isEmpty()) {
      ++result.rowsSkipped;
      continue;
    }
    const bool isDefaultsRow = isDesignDefaultName(configName);

    ParameterSet importedSet;
    importedSet.setName(isDefaultsRow ? designDefaultName().toStdString() : configName.toStdString());

    const int maxCol = std::min<int>(row.size(), header.size());
    for (int col = 1; col < maxCol; ++col) {
      const ParameterObject *param = columnParams[static_cast<size_t>(col)];
      if (!param) {
        continue;
      }

      boost::property_tree::ptree parsedValue;
      QString errorReason;
      if (parseAndValidateValue(param, row[col], parsedValue, errorReason)) {
        importedSet[param->name()] = std::move(parsedValue);
      } else {
        const QString warning = QString(_("Row %1 ('%2'), column '%3': %4"))
                                  .arg(r + 1)
                                  .arg(configName)
                                  .arg(QString::fromStdString(param->name()))
                                  .arg(errorReason);
        result.validationWarnings.append(warning);
        LOG(message_group::Warning, "CSV import skipped invalid cell: %1$s", warning.toStdString());
      }
    }

    if (isDefaultsRow) {
      // Script defaults are not a parameter set; hand them back to the caller.
      result.hasDesignDefaults = true;
      result.designDefaults = std::move(importedSet);
      continue;
    }

    const auto existingIt = existingByName.find(importedSet.name());
    if (existingIt != existingByName.end()) {
      sets[existingIt->second] = std::move(importedSet);
      ++result.rowsUpdated;
    } else {
      existingByName[importedSet.name()] = sets.size();
      sets.push_back(std::move(importedSet));
      ++result.rowsAdded;
    }
  }

  result.ok = true;
  return result;
}

ParameterCsvCodec::ImportResult ParameterCsvCodec::importFromFile(const QString& filePath,
                                                                  const ParameterObjects& parameters,
                                                                  ParameterSets& sets)
{
  ImportResult result;
  QFile file(filePath);
  if (!file.open(QIODevice::ReadOnly)) {
    result.errorMessage = file.errorString();
    return result;
  }
  const QString text = QString::fromUtf8(file.readAll());
  file.close();
  return importFromString(text, parameters, sets);
}
