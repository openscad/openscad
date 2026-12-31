#pragma once

#include <boost/property_tree/ptree.hpp>
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/str_utf8_wrapper.h"

enum class ParameterSetConflictPolicy { Replace, KeepBoth, Skip };

struct ParameterSetMergeResult {
  size_t added = 0;
  size_t replaced = 0;
  size_t skipped = 0;
  bool selectedReplaced = false;
};

class ParameterSet : public std::map<std::string, boost::property_tree::ptree>
{
public:
  [[nodiscard]] const std::string& name() const { return _name; }
  // Normalised here rather than at the call sites, so that a name is in NFC no
  // matter whether it came from a parameter set file or from the customizer.
  void setName(const std::string& name) { _name = normalize_utf8_nfc(name); }

private:
  std::string _name;
};

class ParameterSets : public std::vector<ParameterSet>
{
public:
  bool readFile(const std::string& filename);
  bool writeFile(const std::string& filename) const;
  static void removeFile(const std::string& filename);

  [[nodiscard]] std::vector<std::string> findConflictingNames(const ParameterSets& incoming) const;
  ParameterSetMergeResult merge(const ParameterSets& incoming, ParameterSetConflictPolicy policy,
                                std::optional<size_t> selectedIndex = std::nullopt);
};
