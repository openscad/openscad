#include "core/customizer/ParameterSet.h"

#include <boost/property_tree/json_parser.hpp>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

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

bool ParameterSets::writeFile(const std::string& filename) const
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

  std::ofstream f(std::filesystem::u8path(filename));
  if (!f.good()) {
    LOG(message_group::Error, "Cannot open Parameter Set '%1$s' for writing", filename);
    return false;
  }
  try {
    boost::property_tree::write_json(f, root);
    f.flush();
  } catch (const boost::property_tree::json_parser_error& e) {
    LOG(message_group::Error, "Cannot write Parameter Set '%1$s': %2$s", filename, e.what());
    return false;
  }
  if (!f.good()) {
    LOG(message_group::Error, "Cannot write Parameter Set '%1$s'", filename);
    return false;
  }
  return true;
}

std::vector<std::string> ParameterSets::findConflictingNames(const ParameterSets& incoming) const
{
  std::set<std::string> existingNames;
  for (const auto& set : *this) {
    existingNames.insert(set.name());
  }

  std::set<std::string> seen;
  std::vector<std::string> conflicts;
  for (const auto& set : incoming) {
    const std::string& name = set.name();
    if (existingNames.count(name) > 0 && seen.insert(name).second) {
      conflicts.push_back(name);
    }
  }
  return conflicts;
}

ParameterSetMergeResult ParameterSets::merge(const ParameterSets& incoming,
                                             ParameterSetConflictPolicy policy,
                                             std::optional<size_t> selectedIndex)
{
  ParameterSetMergeResult result;
  std::map<std::string, size_t> nameToIndex;
  for (size_t i = 0; i < size(); ++i) {
    nameToIndex.emplace((*this)[i].name(), i);
  }

  for (const auto& set : incoming) {
    auto it = nameToIndex.find(set.name());
    if (it == nameToIndex.end()) {
      nameToIndex.emplace(set.name(), size());
      push_back(set);
      ++result.added;
      continue;
    }

    if (policy == ParameterSetConflictPolicy::Skip) {
      ++result.skipped;
    } else if (policy == ParameterSetConflictPolicy::Replace) {
      (*this)[it->second] = set;
      ++result.replaced;
      if (selectedIndex && *selectedIndex == it->second) {
        result.selectedReplaced = true;
      }
    } else {
      ParameterSet copy = set;
      std::string candidate;
      for (int suffix = 2;; ++suffix) {
        candidate = set.name() + " (" + std::to_string(suffix) + ")";
        if (nameToIndex.count(candidate) == 0) {
          break;
        }
      }
      copy.setName(candidate);
      nameToIndex.emplace(copy.name(), size());
      push_back(std::move(copy));
      ++result.added;
    }
  }

  return result;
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
