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

#include <cstddef>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace ParameterRenameDetector {

std::vector<Rename> detect(const ParameterObjects& before, const ParameterObjects& after)
{
  std::set<std::string> beforeNames, afterNames;
  for (const auto& p : before) beforeNames.insert(p->name());
  for (const auto& p : after) afterNames.insert(p->name());

  std::vector<size_t> removed, added;  // indices into before / after
  for (size_t i = 0; i < before.size(); ++i) {
    if (!afterNames.count(before[i]->name())) removed.push_back(i);
  }
  for (size_t i = 0; i < after.size(); ++i) {
    if (!beforeNames.count(after[i]->name())) added.push_back(i);
  }

  std::vector<Rename> renames;
  std::vector<bool> removedUsed(removed.size(), false), addedUsed(added.size(), false);

  // Same position, same type.
  for (size_t r = 0; r < removed.size(); ++r) {
    for (size_t a = 0; a < added.size(); ++a) {
      if (!addedUsed[a] && added[a] == removed[r] &&
          after[added[a]]->type() == before[removed[r]]->type()) {
        renames.push_back({before[removed[r]]->name(), after[added[a]]->name()});
        removedUsed[r] = addedUsed[a] = true;
        break;
      }
    }
  }

  // Otherwise only an unambiguous one-to-one pairing per type.
  for (size_t r = 0; r < removed.size(); ++r) {
    if (removedUsed[r]) continue;
    const auto type = before[removed[r]]->type();
    int removedOfType = 0, addedOfType = 0;
    size_t candidate = 0;
    for (size_t i = 0; i < removed.size(); ++i) {
      if (!removedUsed[i] && before[removed[i]]->type() == type) ++removedOfType;
    }
    for (size_t a = 0; a < added.size(); ++a) {
      if (!addedUsed[a] && after[added[a]]->type() == type) {
        ++addedOfType;
        candidate = a;
      }
    }
    if (removedOfType == 1 && addedOfType == 1) {
      renames.push_back({before[removed[r]]->name(), after[added[candidate]]->name()});
      removedUsed[r] = addedUsed[candidate] = true;
    }
  }
  return renames;
}

int applyToSets(ParameterSets& sets, const std::vector<Rename>& renames)
{
  int moved = 0;
  for (ParameterSet& set : sets) {
    // Take all old values first so chained renames (a->b, b->c) do not collide.
    std::vector<std::pair<std::string, boost::property_tree::ptree>> taken;
    for (const Rename& rename : renames) {
      auto it = set.find(rename.from);
      if (it != set.end()) {
        taken.emplace_back(rename.to, std::move(it->second));
        set.erase(it);
      }
    }
    for (auto& [to, value] : taken) {
      if (set.emplace(to, std::move(value)).second) ++moved;
    }
  }
  return moved;
}

}  // namespace ParameterRenameDetector
