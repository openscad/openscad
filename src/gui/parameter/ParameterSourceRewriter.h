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

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/customizer/ParameterObject.h"
#include "core/customizer/ParameterSet.h"

// Rewrites the literal default values of customizable top-level assignments
// in .scad source text (e.g. `width = 2; // [1:10]` -> `width = 3; // [1:10]`).
// Only the value expression is replaced, so comments, customizer annotations,
// formatting and everything else in the file stay byte-for-byte identical.
namespace ParameterSourceRewriter {

struct Result {
  bool ok = false;                       // false if the source could not be parsed
  std::string text;                      // rewritten source (== input if nothing changed)
  std::vector<std::string> changed;      // parameter names whose default was rewritten
  std::vector<std::string> warnings;     // values that were rejected or could not be located
};

// `newDefaults` maps parameter names to encoded values, as stored in a ParameterSet.
// Parameters that are absent, unknown, or already equal to the script default are left alone.
Result rewriteDefaults(const std::string& source, const std::string& filename,
                       const ParameterSet& newDefaults);

struct RenameResult {
  bool ok = false;                  // false if the rename was refused (see errors)
  std::string text;                 // rewritten source (== input if refused)
  int replacements = 0;             // number of identifier occurrences renamed
  std::vector<std::string> errors;  // reasons for refusal, with line numbers where useful
};

// Renames the top-level variable `oldName` to `newName` throughout `source`.
// Pure text scan: whole identifiers only, outside string literals and comments;
// member access (`v.x`) and `include <...>`/`use <...>` paths are not touched.
// Refused if `newName` is not a valid identifier or is a keyword, if `newName` already
// appears as an identifier, if `oldName` has no top-level definition, or if `oldName`
// is bound anywhere else (another assignment, named argument, `let`/`for` binding, or a
// module/function parameter), since renaming those would change the program's meaning.
RenameResult renameParameter(const std::string& source, const std::string& oldName,
                             const std::string& newName);

// Finishes a rename typed in the editor: the definition already reads `newName`,
// and the remaining uses of `oldName` are renamed to match. Same scan as
// renameParameter. Refused (text unchanged) unless `oldName` has no binding left
// anywhere and `newName` is bound only by its top-level definition, so no use
// can be captured by a local variable. `replacements` is 0 if nothing used `oldName`.
RenameResult renameRemainingUses(const std::string& source, const std::string& oldName,
                                 const std::string& newName);


// ---------------------------------------------------------------------------
// Parameter definitions (add / edit / delete a customizer parameter).
//
// The generated text always uses the customizer comment syntax that
// CommentParser reads back:
//   /* [Group] */
//   // description
//   name = literal; // [annotation]

// One dropdown choice. `value` is a number (e.g. `2.5`) or a string; a string that
// looks like a number is written in double quotes (`"1"`). `label` is optional.
struct EnumChoice {
  std::string value;
  std::string label;
};

struct ParameterDefinition {
  std::string name;
  ParameterObject::ParameterType type = ParameterObject::ParameterType::Number;
  // Default value as typed by the user: `2.5`, `true`, `[1, 2, 3]` (brackets optional),
  // plain text for strings, or one of the choice values for dropdowns.
  std::string defaultValue;
  std::optional<double> minimum;  // number / vector
  std::optional<double> maximum;  // number / vector
  std::optional<double> step;     // number / vector
  std::optional<size_t> maxLength;  // string
  std::vector<EnumChoice> choices;  // dropdown
  std::string description;
  std::string group;  // empty means the implicit "Parameters" group
};

// Checks `name` is usable as a new parameter name (identifier, not a keyword).
bool validateName(const std::string& name, std::string& error);

// Validates `def` and produces the value literal and the trailing annotation
// (without the leading `// `; empty if there is none).
bool formatDefinition(const ParameterDefinition& def, std::string& literal,
                      std::string& annotation, std::string& error);

// The definition of an existing parameter, for pre-filling the edit dialog.
ParameterDefinition definitionFromParameter(const ParameterObject& parameter);

// Dropdown choices as edited in the dialog: one per line, `value` or `value: label`.
std::vector<EnumChoice> parseChoices(const std::string& text);
std::string formatChoices(const std::vector<EnumChoice>& choices);

// Customizer group names in source order (from `/* [Group] */` headers), without "Hidden".
std::vector<std::string> groupNames(const std::string& source);

// The customizer parameter `name` as parsed from `source`, or nullptr.
std::unique_ptr<ParameterObject> findParameter(const std::string& source,
                                               const std::string& filename,
                                               const std::string& name);

struct DefinitionResult {
  bool ok = false;
  std::string text;                    // rewritten source (== input if refused)
  std::vector<std::string> errors;     // reasons for refusal, with line numbers where useful
  std::shared_ptr<ParameterObject> parameter;  // the resulting parameter (add / edit)
};

// D1: inserts a new parameter after the last parameter of its group. A new
// group gets a `/* [Group] */` header after the last customizer parameter
// (before a `/* [Hidden] */` section).
DefinitionResult insertParameter(const std::string& source, const std::string& filename,
                                 const ParameterDefinition& def);

// D2: removes the parameter, its description line, and its group header if
// the group is left empty. Refused if the variable is used anywhere else.
DefinitionResult deleteParameter(const std::string& source, const std::string& filename,
                                 const std::string& name);

// D4: rewrites the literal, trailing annotation and description of `oldName`,
// moves it to another group if the group changed, then renames it (as
// renameParameter) if `def.name` differs. Parts that don't change are left
// byte-for-byte alone.
DefinitionResult editParameter(const std::string& source, const std::string& filename,
                               const std::string& oldName, const ParameterDefinition& def);

}  // namespace ParameterSourceRewriter
