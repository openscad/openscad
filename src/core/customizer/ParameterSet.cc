#include "core/customizer/ParameterSet.h"

#include <boost/property_tree/json_parser.hpp>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#include "core/str_utf8_wrapper.h"
#include "utils/printutils.h"

static std::string parameterSetsKey("parameterSets");
static std::string fileFormatVersionKey("fileFormatVersion");
static std::string fileFormatVersionValue("1");

bool ParameterSets::readFile(const std::string& filename)
{
  boost::property_tree::ptree root;

  std::ifstream f(std::filesystem::u8path(filename));
  if (!f.good()) {
    LOG(message_group::Error, "Cannot open Parameter Set '%1$s' for reading", filename);
    return false;
  }
  try {
    boost::property_tree::read_json(f, root);
  } catch (const boost::property_tree::json_parser_error& e) {
    LOG(message_group::Error, "Cannot open Parameter Set '%1$s': %2$s", filename, e.what());
    return false;
  }

  boost::optional<boost::property_tree::ptree&> sets = root.get_child_optional(parameterSetsKey);
  if (!sets) {
    LOG(message_group::Error, "Parameter Set '%1$s' is not valid: no '%2$s' entry", filename,
        parameterSetsKey);
    return false;
  }

  extra.clear();
  for (const auto& entry : root) {
    if (entry.first != parameterSetsKey && entry.first != fileFormatVersionKey) {
      extra.push_back(entry);
    }
  }

  for (const auto& entry : *sets) {
    ParameterSet set;
    set.setName(entry.first);
    for (const auto& value : entry.second) {
      // Parameter names are compared against identifiers from the AST, which the
      // lexer normalises to NFC. A key written in any other normalisation would
      // silently fail to match and leave the parameter at its design default.
      set[normalize_utf8_nfc(value.first)] = value.second;
    }
    push_back(set);
  }
  return true;
}

void ParameterSets::writeFile(const std::string& filename) const
{
  boost::property_tree::ptree sets;
  for (const auto& set : *this) {
    boost::property_tree::ptree setTree;
    for (const auto& parameter : set) {
      setTree.push_back(boost::property_tree::ptree::value_type(parameter.first, parameter.second));
    }
    sets.push_back(boost::property_tree::ptree::value_type(set.name(), setTree));
  }

  boost::property_tree::ptree root;
  root.put<std::string>(fileFormatVersionKey, fileFormatVersionValue);
  root.push_back(boost::property_tree::ptree::value_type(parameterSetsKey, sets));
  for (const auto& entry : extra) root.push_back(entry);

  std::ofstream f(std::filesystem::u8path(filename));
  if (!f.good()) {
    LOG(message_group::Error, "Cannot open Parameter Set '%1$s' for writing", filename);
    return;
  }
  try {
    boost::property_tree::write_json(f, root);
  } catch (const boost::property_tree::json_parser_error& e) {
    LOG(message_group::Error, "Cannot write Parameter Set '%1$s': %2$s", filename, e.what());
  }
}

// Remove a parameter set file. A file that doesn't exist is not an error.
void ParameterSets::removeFile(const std::string& filename)
{
  std::error_code ec;
  std::filesystem::remove(std::filesystem::u8path(filename), ec);
  if (ec) {
    LOG(message_group::Error, "Cannot remove Parameter Set '%1$s': %2$s", filename, ec.message());
  }
}
