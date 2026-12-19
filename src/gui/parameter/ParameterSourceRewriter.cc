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
#include "gui/parameter/ParameterSourceRewriter.h"

#include <algorithm>
#include <cctype>
#include <climits>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "core/Assignment.h"
#include "core/Expression.h"
#include "core/SourceFile.h"
#include "core/customizer/CommentParser.h"
#include "core/customizer/ParameterObject.h"
#include "gui/parameter/ParameterCsvCodec.h"
#include "openscad.h"

namespace ParameterSourceRewriter {

namespace {

struct Edit {
  size_t begin;
  size_t end;
  std::string text;
};

// Parser locations are 1-based lines and 1-based byte columns, with an
// exclusive end column. Returns std::string::npos if out of range.
size_t offsetOf(const std::vector<size_t>& lineStarts, size_t sourceSize, int line, int column)
{
  if (line < 1 || column < 1 || static_cast<size_t>(line) > lineStarts.size()) {
    return std::string::npos;
  }
  const size_t offset = lineStarts[static_cast<size_t>(line - 1)] + static_cast<size_t>(column - 1);
  return offset <= sourceSize ? offset : std::string::npos;
}

// Given the offset of a '[', returns the offset just past its matching ']'
// (skipping string literals and comments), or std::string::npos.
size_t matchingBracketEnd(const std::string& source, size_t open)
{
  int depth = 0;
  for (size_t i = open; i < source.size(); ++i) {
    const char c = source[i];
    if (c == '"') {
      for (++i; i < source.size() && source[i] != '"'; ++i) {
        if (source[i] == '\\') ++i;
      }
    } else if (c == '/' && i + 1 < source.size() && source[i + 1] == '/') {
      i = source.find('\n', i);
      if (i == std::string::npos) return i;
    } else if (c == '/' && i + 1 < source.size() && source[i + 1] == '*') {
      i = source.find("*/", i + 2);
      if (i == std::string::npos) return i;
      ++i;
    } else if (c == '[') {
      ++depth;
    } else if (c == ']' && --depth == 0) {
      return i + 1;
    }
  }
  return std::string::npos;
}

std::vector<size_t> computeLineStarts(const std::string& source)
{
  std::vector<size_t> lineStarts{0};
  for (size_t i = 0; i < source.size(); ++i) {
    if (source[i] == '\n') lineStarts.push_back(i + 1);
  }
  return lineStarts;
}

// Byte range [begin, end) of an assignment's value expression. A vector
// literal's parser location covers its elements, not the brackets, so the
// range is widened to the '[' and its matching ']'.
bool locateValue(const std::string& source, const std::vector<size_t>& lineStarts,
                 const Assignment& assignment, size_t& begin, size_t& end)
{
  const Location loc = assignment.getExpr() ? assignment.getExpr()->location() : Location::NONE;
  begin = offsetOf(lineStarts, source.size(), loc.firstLine(), loc.firstColumn());
  end = offsetOf(lineStarts, source.size(), loc.lastLine(), loc.lastColumn());
  if (begin != std::string::npos && dynamic_cast<const Vector *>(assignment.getExpr().get()) != nullptr) {
    while (begin > 0 && source[begin] != '[' && std::isspace(static_cast<unsigned char>(source[begin - 1]))) {
      --begin;
    }
    if (source[begin] != '[' && begin > 0 && source[begin - 1] == '[') --begin;
    end = source[begin] == '[' ? matchingBracketEnd(source, begin) : std::string::npos;
  }
  return begin != std::string::npos && end != std::string::npos && end > begin;
}

}  // namespace

Result rewriteDefaults(const std::string& source, const std::string& filename,
                       const ParameterSet& newDefaults)
{
  Result result;
  result.text = source;

  SourceFile *parsed = nullptr;
  if (!parse(parsed, source, filename, filename, false) || !parsed) {
    return result;
  }
  const std::unique_ptr<SourceFile> file(parsed);
  CommentParser::collectParameters(source, file.get());
  result.ok = true;
  if (newDefaults.empty()) {
    return result;
  }

  const std::vector<size_t> lineStarts = computeLineStarts(source);

  const std::string docPath = filename.empty()
                                ? std::string()
                                : std::filesystem::path(filename).parent_path().generic_string();

  std::vector<Edit> edits;
  for (const auto& assignment : file->scope->assignments) {
    const auto valueIt = newDefaults.find(assignment->getName());
    if (valueIt == newDefaults.end()) continue;

    const std::unique_ptr<ParameterObject> parameter =
      ParameterObject::fromAssignment(assignment.get(), docPath);
    if (!parameter) continue;  // not a customizable parameter

    // Skip values that already match, so e.g. `2.0` is not reformatted to `2`.
    if (ParameterCsvCodec::formatPropertyTreeValue(parameter.get(), valueIt->second) ==
        ParameterCsvCodec::formatDefaultValue(parameter.get())) {
      continue;
    }
    if (!parameter->importValue(valueIt->second, true)) {
      result.warnings.push_back("Invalid default for '" + assignment->getName() + "': " +
                                valueIt->second.data());
      continue;
    }

    size_t begin = 0, end = 0;
    if (!locateValue(source, lineStarts, *assignment, begin, end)) {
      result.warnings.push_back("Could not locate the default value of '" + assignment->getName() +
                                "' in the source");
      continue;
    }

    parameter->apply(assignment.get());
    std::ostringstream literal;
    literal << *assignment->getExpr();
    edits.push_back({begin, end, literal.str()});
    if (std::find(result.changed.begin(), result.changed.end(), assignment->getName()) ==
        result.changed.end()) {
      result.changed.push_back(assignment->getName());
    }
  }

  // Apply back to front so earlier offsets stay valid.
  std::sort(edits.begin(), edits.end(),
            [](const Edit& a, const Edit& b) { return a.begin > b.begin; });
  for (const Edit& edit : edits) {
    result.text.replace(edit.begin, edit.end - edit.begin, edit.text);
  }
  return result;
}

namespace {

bool isIdentStart(char c)
{
  return std::isalpha(static_cast<unsigned char>(c)) || c == '_' || c == '$';
}

bool isIdentChar(char c)
{
  return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '$';
}

bool isValidIdentifier(const std::string& name)
{
  if (name.empty() || name[0] == '$' || !isIdentStart(name[0])) return false;
  return std::all_of(name.begin() + 1, name.end(), [](char c) { return isIdentChar(c) && c != '$'; });
}

bool isKeyword(const std::string& name)
{
  static const char *const keywords[] = {"module", "function", "if",     "else",   "for",
                                         "let",    "each",     "true",   "false",  "undef",
                                         "include", "use",     "assert", "echo",   "intersection_for"};
  return std::any_of(std::begin(keywords), std::end(keywords),
                     [&](const char *k) { return name == k; });
}

struct Token {
  size_t offset;
  size_t length;
  int line;
  char kind;  // 'i' identifier, 'p' punctuation (one char), 'n' number
};

// Splits source into identifiers, numbers and single-character punctuation,
// skipping whitespace, string literals, comments and include/use paths.
std::vector<Token> tokenize(const std::string& src)
{
  std::vector<Token> tokens;
  int line = 1;
  size_t i = 0;
  const size_t n = src.size();
  while (i < n) {
    const char c = src[i];
    if (c == '\n') {
      ++line;
      ++i;
    } else if (std::isspace(static_cast<unsigned char>(c))) {
      ++i;
    } else if (c == '"') {
      for (++i; i < n && src[i] != '"'; ++i) {
        if (src[i] == '\\') ++i;
        else if (src[i] == '\n') ++line;
      }
      ++i;
    } else if (c == '/' && i + 1 < n && src[i + 1] == '/') {
      while (i < n && src[i] != '\n') ++i;
    } else if (c == '/' && i + 1 < n && src[i + 1] == '*') {
      for (i += 2; i < n && !(src[i] == '*' && i + 1 < n && src[i + 1] == '/'); ++i) {
        if (src[i] == '\n') ++line;
      }
      i += 2;
    } else if (isIdentStart(c)) {
      const size_t start = i;
      while (i < n && isIdentChar(src[i])) ++i;
      tokens.push_back({start, i - start, line, 'i'});
      const std::string word = src.substr(start, i - start);
      if (word == "include" || word == "use") {
        size_t j = i;
        while (j < n && (src[j] == ' ' || src[j] == '\t')) ++j;
        if (j < n && src[j] == '<') {
          const size_t close = src.find_first_of(">\n", j);
          i = (close == std::string::npos) ? n : close + (src[close] == '>' ? 1 : 0);
        }
      }
    } else if (std::isdigit(static_cast<unsigned char>(c)) ||
               (c == '.' && i + 1 < n && std::isdigit(static_cast<unsigned char>(src[i + 1])))) {
      const size_t start = i;
      while (i < n && (std::isalnum(static_cast<unsigned char>(src[i])) || src[i] == '.')) ++i;
      tokens.push_back({start, i - start, line, 'n'});
    } else {
      tokens.push_back({i, 1, line, 'p'});
      ++i;
    }
  }
  return tokens;
}

}  // namespace

RenameResult renameParameter(const std::string& source, const std::string& oldName,
                             const std::string& newName)
{
  RenameResult result;
  result.text = source;

  if (!isValidIdentifier(newName)) {
    result.errors.push_back("'" + newName + "' is not a valid parameter name");
    return result;
  }
  if (isKeyword(newName)) {
    result.errors.push_back("'" + newName + "' is a reserved word");
    return result;
  }
  if (oldName == newName) {
    result.ok = true;
    return result;
  }

  const std::vector<Token> tokens = tokenize(source);
  auto text = [&](const Token& t) { return std::string_view(source).substr(t.offset, t.length); };
  auto isPunct = [&](size_t k, char ch) {
    return k < tokens.size() && tokens[k].kind == 'p' && source[tokens[k].offset] == ch;
  };

  std::vector<size_t> occurrences;  // token indices to rename
  bool haveDefinition = false;
  int depth = 0;  // nesting of (), [] and {}
  // Parenthesis depths at which a module/function parameter list is open.
  std::vector<int> paramListDepths;
  bool expectParamList = false;

  for (size_t k = 0; k < tokens.size(); ++k) {
    const Token& t = tokens[k];
    if (t.kind == 'p') {
      const char ch = source[t.offset];
      if (ch == '(' || ch == '[' || ch == '{') {
        ++depth;
        if (ch == '(' && expectParamList) paramListDepths.push_back(depth);
        expectParamList = false;
      } else if (ch == ')' || ch == ']' || ch == '}') {
        if (!paramListDepths.empty() && paramListDepths.back() == depth) paramListDepths.pop_back();
        --depth;
      }
      continue;
    }
    if (t.kind != 'i') continue;
    const std::string_view word = text(t);

    if (word == "module" || word == "function") {
      // `module name(` / `function name(` / anonymous `function(`.
      expectParamList = true;
      continue;
    }
    // Module and function names (definitions and calls) live in their own
    // namespaces, separate from variables.
    if (isPunct(k + 1, '(')) continue;

    if (word == newName && !(k > 0 && isPunct(k - 1, '.'))) {
      result.errors.push_back("line " + std::to_string(t.line) + ": '" + newName +
                              "' is already used in this file");
      continue;
    }
    if (word != oldName) continue;
    if (k > 0 && isPunct(k - 1, '.')) continue;  // member access, e.g. v.x

    const bool assigned = isPunct(k + 1, '=') && !isPunct(k + 2, '=');
    const bool inParamList = !paramListDepths.empty() && paramListDepths.back() == depth &&
                             (isPunct(k - 1, '(') || isPunct(k - 1, ','));
    if (assigned && depth == 0 && !haveDefinition) {
      haveDefinition = true;
    } else if (assigned || inParamList) {
      std::string what = inParamList ? "is a module/function parameter"
                         : depth == 0 ? "is assigned again"
                                      : "is bound locally (assignment, named argument, let or for)";
      result.errors.push_back("line " + std::to_string(t.line) + ": '" + oldName + "' " + what);
    }
    occurrences.push_back(k);
  }

  if (!haveDefinition) {
    result.errors.insert(result.errors.begin(),
                         "'" + oldName + "' has no top-level definition in this file");
  }
  if (!result.errors.empty()) return result;

  for (auto it = occurrences.rbegin(); it != occurrences.rend(); ++it) {
    result.text.replace(tokens[*it].offset, tokens[*it].length, newName);
  }
  result.replacements = static_cast<int>(occurrences.size());
  result.ok = true;
  return result;
}

RenameResult renameRemainingUses(const std::string& source, const std::string& oldName,
                                 const std::string& newName)
{
  RenameResult result;
  result.text = source;
  if (!isValidIdentifier(oldName) || !isValidIdentifier(newName) || oldName == newName) {
    result.errors.push_back("invalid names");
    return result;
  }

  const std::vector<Token> tokens = tokenize(source);
  auto text = [&](const Token& t) { return std::string_view(source).substr(t.offset, t.length); };
  auto isPunct = [&](size_t k, char ch) {
    return k < tokens.size() && tokens[k].kind == 'p' && source[tokens[k].offset] == ch;
  };

  std::vector<size_t> occurrences;
  int newDefinitions = 0;
  int depth = 0;
  std::vector<int> paramListDepths;
  bool expectParamList = false;

  for (size_t k = 0; k < tokens.size(); ++k) {
    const Token& t = tokens[k];
    if (t.kind == 'p') {
      const char ch = source[t.offset];
      if (ch == '(' || ch == '[' || ch == '{') {
        ++depth;
        if (ch == '(' && expectParamList) paramListDepths.push_back(depth);
        expectParamList = false;
      } else if (ch == ')' || ch == ']' || ch == '}') {
        if (!paramListDepths.empty() && paramListDepths.back() == depth) paramListDepths.pop_back();
        --depth;
      }
      continue;
    }
    if (t.kind != 'i') continue;
    const std::string_view word = text(t);
    if (word == "module" || word == "function") {
      expectParamList = true;
      continue;
    }
    if (isPunct(k + 1, '(')) continue;           // module/function namespace
    if (k > 0 && isPunct(k - 1, '.')) continue;  // member access
    if (word != oldName && word != newName) continue;

    const bool assigned = isPunct(k + 1, '=') && !isPunct(k + 2, '=');
    const bool inParamList = !paramListDepths.empty() && paramListDepths.back() == depth &&
                             (isPunct(k - 1, '(') || isPunct(k - 1, ','));
    const std::string where = "line " + std::to_string(t.line) + ": ";
    if (word == newName) {
      if (assigned && depth == 0) ++newDefinitions;
      else if (assigned || inParamList) result.errors.push_back(where + "'" + newName + "' is bound locally");
      continue;
    }
    if (assigned || inParamList) {
      result.errors.push_back(where + "'" + oldName + "' is still bound");
      continue;
    }
    occurrences.push_back(k);
  }
  if (newDefinitions != 1) {
    result.errors.push_back("'" + newName + "' needs exactly one top-level definition");
  }
  if (!result.errors.empty()) return result;

  for (auto it = occurrences.rbegin(); it != occurrences.rend(); ++it) {
    result.text.replace(tokens[*it].offset, tokens[*it].length, newName);
  }
  result.replacements = static_cast<int>(occurrences.size());
  result.ok = true;
  return result;
}

// ---------------------------------------------------------------------------
// Parameter definitions: add (D1), delete (D2), edit (D4).

namespace {

using ParamType = ParameterObject::ParameterType;

std::string trim(const std::string& s)
{
  const auto first = s.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return {};
  const auto last = s.find_last_not_of(" \t\r\n");
  return s.substr(first, last - first + 1);
}

bool parseNumber(const std::string& text, double& out)
{
  const std::string t = trim(text);
  if (t.empty()) return false;
  char *endp = nullptr;
  out = std::strtod(t.c_str(), &endp);
  return endp == t.c_str() + t.size() && std::isfinite(out);
}

std::string formatNumber(double v)
{
  if (v == 0.0) v = 0.0;  // no "-0"
  char buf[64];
  std::snprintf(buf, sizeof(buf), "%.15g", v);
  return buf;
}

// The key EnumParameter derives for an unlabeled numeric choice (STR(double)).
std::string defaultNumericKey(double v)
{
  std::ostringstream out;
  out << v;
  return out.str();
}

// An OpenSCAD string literal.
std::string quoteScadString(const std::string& s)
{
  std::string out = "\"";
  for (const char c : s) {
    switch (c) {
    case '"':  out += "\\\""; break;
    case '\\': out += "\\\\"; break;
    case '\n': out += "\\n"; break;
    case '\t': out += "\\t"; break;
    case '\r': out += "\\r"; break;
    default:   out += c;
    }
  }
  return out + "\"";
}

bool isPlainWord(const std::string& s)
{
  if (s.empty() || !(std::isalpha(static_cast<unsigned char>(s[0])) || s[0] == '_')) return false;
  return std::all_of(s.begin(), s.end(), [](char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
  });
}

// A word in customizer comment syntax: bare if unambiguous, quoted otherwise.
std::string formatCommentWord(const std::string& s)
{
  if (isPlainWord(s)) return s;
  std::string out = "\"";
  for (const char c : s) {
    if (c == '"' || c == '\\') out += '\\';
    out += c;
  }
  return out + "\"";
}

struct ChoiceValue {
  bool numeric = false;
  double number = 0.0;
  std::string text;
};

ChoiceValue normalizeChoice(const std::string& raw)
{
  const std::string t = trim(raw);
  if (t.size() >= 2 && t.front() == '"' && t.back() == '"') {
    return {false, 0.0, t.substr(1, t.size() - 2)};
  }
  double d = 0.0;
  if (parseNumber(t, d)) return {true, d, {}};
  return {false, 0.0, t};
}

bool sameChoice(const ChoiceValue& a, const ChoiceValue& b)
{
  return a.numeric == b.numeric && (a.numeric ? a.number == b.number : a.text == b.text);
}

std::string cleanDescription(const std::string& description)
{
  std::string out = description;
  std::replace(out.begin(), out.end(), '\n', ' ');
  std::replace(out.begin(), out.end(), '\r', ' ');
  return trim(out);
}

std::string normalizeGroup(const std::string& group)
{
  const std::string g = trim(group);
  return g.empty() ? std::string("Parameters") : g;
}

bool validateGroup(const std::string& group, std::string& error)
{
  if (group.find_first_of("[]\n\r") != std::string::npos || group.find("*/") != std::string::npos) {
    error = "The group name can't contain '[', ']', '*/' or line breaks";
    return false;
  }
  if (group == "Hidden") {
    error = "The 'Hidden' group hides parameters from the Customizer";
    return false;
  }
  return true;
}

bool numericAnnotation(const ParameterDefinition& def, const std::vector<double>& values,
                       std::string& annotation, std::string& error)
{
  if (def.step && *def.step <= 0) {
    error = "The step must be greater than 0";
    return false;
  }
  if (def.minimum && !def.maximum) {
    error = "A minimum needs a maximum as well";
    return false;
  }
  if (def.minimum && def.maximum && *def.minimum > *def.maximum) {
    error = "The minimum is greater than the maximum";
    return false;
  }
  for (const double v : values) {
    if ((def.minimum && v < *def.minimum) || (def.maximum && v > *def.maximum)) {
      error = "The default value is outside the range";
      return false;
    }
  }
  if (def.minimum && def.maximum) {
    annotation = "[" + formatNumber(*def.minimum) + ":" +
                 (def.step ? formatNumber(*def.step) + ":" : std::string()) +
                 formatNumber(*def.maximum) + "]";
  } else if (def.maximum) {
    if (def.step) {
      error = "A step with only a maximum can't be written; add a minimum";
      return false;
    }
    annotation = "[" + formatNumber(*def.maximum) + "]";
  } else if (def.step) {
    annotation = formatNumber(*def.step);
  }
  return true;
}

// --- Source layout helpers --------------------------------------------------

std::string newlineOf(const std::string& source)
{
  return source.find("\r\n") != std::string::npos ? "\r\n" : "\n";
}

size_t lineStartAt(const std::string& text, size_t offset)
{
  if (offset == 0) return 0;
  const size_t nl = text.rfind('\n', offset - 1);
  return nl == std::string::npos ? 0 : nl + 1;
}

// Offset just past the '\n' ending the line that contains `offset` (or text size).
size_t lineEndAfter(const std::string& text, size_t offset)
{
  const size_t nl = text.find('\n', offset);
  return nl == std::string::npos ? text.size() : nl + 1;
}

// End of the line's content (before "\r\n" or "\n").
size_t lineContentEnd(const std::string& text, size_t offset)
{
  size_t end = text.find('\n', offset);
  if (end == std::string::npos) end = text.size();
  if (end > offset && text[end - 1] == '\r') --end;
  return end;
}

bool isBlank(const std::string& text, size_t from, size_t to)
{
  for (size_t i = from; i < to && i < text.size(); ++i) {
    if (!std::isspace(static_cast<unsigned char>(text[i]))) return false;
  }
  return true;
}

bool lineIsComment(const std::string& text, size_t lineStart)
{
  return text.compare(lineStart, 2, "//") == 0;
}

int lineNumberAt(const std::string& text, size_t offset)
{
  return 1 + static_cast<int>(std::count(text.begin(), text.begin() + std::min(offset, text.size()), '\n'));
}

struct GroupHeader {
  std::string name;
  int line = 0;
  size_t lineStart = 0;
  size_t lineEnd = 0;  // past the newline
};

// Single-line `/* ... [Name] ... */` comments, as CommentParser's collectGroups reads them.
std::vector<GroupHeader> scanGroupHeaders(const std::string& src)
{
  std::vector<GroupHeader> headers;
  int line = 1;
  bool inString = false;
  for (size_t i = 0; i < src.size(); ++i) {
    const char c = src[i];
    if (c == '\n') {
      ++line;
      continue;
    }
    if (inString && src.compare(i, 2, "\\\"") == 0) {
      ++i;
      continue;
    }
    if (c == '"') {
      inString = !inString;
      continue;
    }
    if (inString) continue;
    if (src.compare(i, 2, "//") == 0) {
      while (i < src.size() && src[i] != '\n') ++i;
      ++line;
      continue;
    }
    if (src.compare(i, 2, "/*") == 0) {
      const size_t start = i;
      const size_t close = src.find("*/", i + 2);
      const size_t contentEnd = close == std::string::npos ? src.size() : close;
      const std::string comment = src.substr(i + 2, contentEnd - (i + 2));
      const int startLine = line;
      line += static_cast<int>(std::count(comment.begin(), comment.end(), '\n'));
      i = close == std::string::npos ? src.size() : close + 1;
      if (comment.find('\n') != std::string::npos) continue;
      std::string name;
      bool found = false;
      size_t pos = 0;
      while (true) {
        const size_t open = comment.find('[', pos);
        if (open == std::string::npos) break;
        const size_t shut = comment.find(']', open + 1);
        if (shut == std::string::npos) break;
        if (found) name += '-';
        name += comment.substr(open + 1, shut - open - 1);
        found = true;
        pos = shut + 1;
      }
      if (found) {
        headers.push_back({trim(name), startLine, lineStartAt(src, start), lineEndAfter(src, start)});
      }
    }
  }
  return headers;
}

struct ParsedParam {
  std::string name;
  std::unique_ptr<ParameterObject> object;
  size_t begin = 0;  // start of `name = value;`
  size_t end = 0;    // past the ';'
  size_t valueBegin = std::string::npos;
  size_t valueEnd = std::string::npos;
  int firstLine = 0;
  int lastLine = 0;
  bool overwritten = false;
};

struct ParsedAssignment {
  std::string name;
  int firstLine = 0;
};

struct ParsedSource {
  bool ok = false;
  std::vector<ParsedParam> params;  // customizer parameters, in source order
  std::vector<ParsedAssignment> assignments;  // all top-level assignments of this file
};

ParsedSource collectSource(const std::string& source, const std::string& filename)
{
  ParsedSource out;
  SourceFile *parsed = nullptr;
  if (!parse(parsed, source, filename, filename, false) || !parsed) return out;
  const std::unique_ptr<SourceFile> file(parsed);
  CommentParser::collectParameters(source, file.get());
  out.ok = true;

  const std::vector<size_t> lineStarts = computeLineStarts(source);
  const std::string docPath = filename.empty()
                                ? std::string()
                                : std::filesystem::path(filename).parent_path().generic_string();
  for (const auto& assignment : file->scope->assignments) {
    const Location& loc = assignment->location();
    if (loc.fileName() != "" && loc.fileName() != file->getFilename() &&
        loc.fileName() != file->getFullpath()) {
      continue;  // from an included file
    }
    out.assignments.push_back({assignment->getName(), loc.firstLine()});

    auto object = ParameterObject::fromAssignment(assignment.get(), docPath);
    if (!object) continue;
    ParsedParam param;
    param.name = assignment->getName();
    param.object = std::move(object);
    param.begin = offsetOf(lineStarts, source.size(), loc.firstLine(), loc.firstColumn());
    param.end = offsetOf(lineStarts, source.size(), loc.lastLine(), loc.lastColumn());
    param.firstLine = loc.firstLine();
    param.lastLine = loc.lastLine();
    param.overwritten = !assignment->locationOfOverwrite().isNone();
    if (!locateValue(source, lineStarts, *assignment, param.valueBegin, param.valueEnd)) {
      param.valueBegin = param.valueEnd = std::string::npos;
    }
    if (param.begin == std::string::npos || param.end == std::string::npos) continue;
    out.params.push_back(std::move(param));
  }
  return out;
}

const ParsedParam *findParsed(const ParsedSource& parsed, const std::string& name)
{
  for (const auto& p : parsed.params) {
    if (p.name == name) return &p;
  }
  return nullptr;
}

// Lines where `name` is used as a variable, other than at `exceptOffset`.
std::vector<int> variableUses(const std::string& source, const std::string& name,
                              size_t exceptOffset)
{
  const std::vector<Token> tokens = tokenize(source);
  auto isPunct = [&](size_t k, char ch) {
    return k < tokens.size() && tokens[k].kind == 'p' && source[tokens[k].offset] == ch;
  };
  std::vector<int> lines;
  for (size_t k = 0; k < tokens.size(); ++k) {
    const Token& t = tokens[k];
    if (t.kind != 'i' || t.offset == exceptOffset) continue;
    if (source.compare(t.offset, t.length, name) != 0 || t.length != name.size()) continue;
    if (k > 0 && isPunct(k - 1, '.')) continue;  // member access
    if (isPunct(k + 1, '(')) continue;           // module / function namespace
    if (lines.empty() || lines.back() != t.line) lines.push_back(t.line);
  }
  return lines;
}

std::string joinLines(const std::vector<int>& lines)
{
  std::string out;
  for (const int line : lines) out += (out.empty() ? "" : ", ") + std::to_string(line);
  return out;
}

std::string makeBlock(const ParameterDefinition& def, const std::string& literal,
                      const std::string& annotation, const std::string& nl)
{
  std::string block;
  const std::string description = cleanDescription(def.description);
  if (!description.empty()) block += "// " + description + nl;
  block += trim(def.name) + " = " + literal + ";";
  if (!annotation.empty()) block += " // " + annotation;
  return block + nl;
}

// Checks the statement of `p` has its own line(s): only whitespace before it,
// and only whitespace or a `//` comment after it.
bool ownsItsLines(const std::string& text, const ParsedParam& p, std::string& error)
{
  const size_t start = lineStartAt(text, p.begin);
  const size_t end = lineContentEnd(text, p.end);
  const size_t afterCode = text.find_first_not_of(" \t", p.end);
  if (!isBlank(text, start, p.begin) ||
      (afterCode < end && text.compare(afterCode, 2, "//") != 0)) {
    error = "line " + std::to_string(p.firstLine) + ": '" + p.name +
            "' shares its line with other code; edit it by hand";
    return false;
  }
  return true;
}

struct BlockRange {
  size_t from = 0;  // description line, or the statement line
  size_t to = 0;    // past the newline of the statement's last line
  bool hasDescription = false;
};

BlockRange blockRangeOf(const std::string& text, const ParsedParam& p)
{
  BlockRange range;
  const size_t stmtStart = lineStartAt(text, p.begin);
  range.from = stmtStart;
  range.to = lineEndAfter(text, p.end);
  if (stmtStart > 0) {
    const size_t prev = lineStartAt(text, stmtStart - 1);
    if (lineIsComment(text, prev)) {
      range.from = prev;
      range.hasDescription = true;
    }
  }
  return range;
}

// Removes the parameter's lines (description + statement), and its group
// header if no other assignment is left in that group.
bool removeBlock(const std::string& text, const ParsedSource& parsed, const ParsedParam& p,
                 std::string& out, std::string& error)
{
  if (!ownsItsLines(text, p, error)) return false;
  const BlockRange range = blockRangeOf(text, p);
  struct Cut {
    size_t from, to;
    std::string with;
  };
  std::vector<Cut> cuts;

  // Keep a blank line if removing the block would turn a comment above it
  // into the description of whatever follows.
  std::string replacement;
  if (range.from > 0 && range.to < text.size() &&
      lineIsComment(text, lineStartAt(text, range.from - 1)) &&
      !isBlank(text, range.to, lineContentEnd(text, range.to))) {
    replacement = newlineOf(text);
  }
  cuts.push_back({range.from, range.to, replacement});

  const std::vector<GroupHeader> headers = scanGroupHeaders(text);
  const GroupHeader *header = nullptr;
  const GroupHeader *next = nullptr;
  for (const auto& h : headers) {
    if (h.line < p.firstLine) header = &h;
    else if (!next && h.line > p.firstLine) next = &h;
  }
  if (header && header->name == p.object->group()) {
    const int nextLine = next ? next->line : INT_MAX;
    const bool othersInGroup =
      std::any_of(parsed.assignments.begin(), parsed.assignments.end(), [&](const ParsedAssignment& a) {
        return a.firstLine > header->line && a.firstLine < nextLine && a.firstLine != p.firstLine;
      });
    if (!othersInGroup) {
      size_t from = header->lineStart;
      // Also take one blank line above the header (D1 writes one there).
      if (from > 0) {
        const size_t prev = lineStartAt(text, from - 1);
        if (isBlank(text, prev, from)) from = prev;
      }
      cuts.push_back({from, header->lineEnd, ""});
    }
  }

  out = text;
  std::sort(cuts.begin(), cuts.end(), [](const Cut& a, const Cut& b) { return a.from > b.from; });
  for (const Cut& cut : cuts) out.replace(cut.from, cut.to - cut.from, cut.with);
  return true;
}

// Inserts `block` (complete lines) into `group`; see insertParameter().
std::string insertBlock(const std::string& text, const ParsedSource& parsed,
                        const std::string& group, const std::string& block)
{
  const std::string nl = newlineOf(text);
  const std::vector<GroupHeader> headers = scanGroupHeaders(text);
  auto withTrailingNewline = [&](size_t pos) {
    return (pos == text.size() && !text.empty() && text.back() != '\n') ? nl : std::string();
  };

  size_t pos = std::string::npos;
  std::string insert;
  const ParsedParam *lastInGroup = nullptr;
  for (const auto& p : parsed.params) {
    if (p.object->group() == group) lastInGroup = &p;
  }
  const GroupHeader *existingHeader = nullptr;
  const GroupHeader *hiddenHeader = nullptr;
  for (const auto& h : headers) {
    if (!existingHeader && h.name == group) existingHeader = &h;
    if (!hiddenHeader && h.name == "Hidden") hiddenHeader = &h;
  }

  if (lastInGroup || existingHeader) {
    pos = lastInGroup ? lineEndAfter(text, lastInGroup->end) : existingHeader->lineEnd;
    insert = withTrailingNewline(pos);
    // A `//` line directly above would be read as this parameter's description.
    const bool hasDescription = block.compare(0, 2, "//") == 0;
    if (!hasDescription && pos > 0 && lineIsComment(text, lineStartAt(text, pos - 1))) insert += nl;
    insert += block;
  } else {
    const std::string header = "/* [" + group + "] */" + nl;
    if (!parsed.params.empty()) {
      pos = lineEndAfter(text, parsed.params.back().end);
      insert = withTrailingNewline(pos) + nl + header + block;
    } else if (hiddenHeader) {
      pos = hiddenHeader->lineStart;
      insert = header + block + nl;
    } else {
      pos = 0;
      insert = header + block + nl;
    }
  }
  std::string out = text;
  out.insert(pos, insert);
  return out;
}

struct ParamSignature {
  ParamType type;
  std::string group;
  std::string description;
};

std::vector<std::pair<std::string, ParamSignature>> signaturesOf(const ParsedSource& parsed,
                                                                 const std::string& except)
{
  std::vector<std::pair<std::string, ParamSignature>> out;
  for (const auto& p : parsed.params) {
    if (p.name == except) continue;
    out.push_back({p.name, {p.object->type(), p.object->group(), p.object->description()}});
  }
  return out;
}

// Re-parses `text` and checks the result: `expected` (if given) is present
// with the right properties, and every other parameter is unchanged.
bool verify(const std::string& text, const std::string& filename,
            const std::vector<std::pair<std::string, ParamSignature>>& others,
            const std::string& expectedName, const ParameterDefinition *expected,
            DefinitionResult& result)
{
  ParsedSource after = collectSource(text, filename);
  if (!after.ok) {
    result.errors.push_back("The changed source could not be parsed");
    return false;
  }
  if (expected) {
    ParsedParam *found = nullptr;
    for (auto& p : after.params) {
      if (p.name == expectedName) found = &p;
    }
    if (!found) {
      result.errors.push_back("'" + expectedName + "' would not be recognised as a customizer parameter");
      return false;
    }
    if (found->object->type() != expected->type) {
      result.errors.push_back("'" + expectedName + "' would be read as a different type");
      return false;
    }
    if (found->object->group() != normalizeGroup(expected->group) ||
        found->object->description() != cleanDescription(expected->description)) {
      result.errors.push_back("'" + expectedName + "' would get a different group or description");
      return false;
    }
    result.parameter = std::shared_ptr<ParameterObject>(std::move(found->object));
  } else if (findParsed(after, expectedName)) {
    result.errors.push_back("'" + expectedName + "' is still a parameter after the change");
    return false;
  }
  for (const auto& [name, sig] : others) {
    const ParsedParam *p = findParsed(after, name);
    if (!p || p->object->type() != sig.type || p->object->group() != sig.group ||
        p->object->description() != sig.description) {
      result.errors.push_back("The change would also alter parameter '" + name + "'");
      result.parameter.reset();
      return false;
    }
  }
  result.text = text;
  result.ok = true;
  return true;
}

}  // namespace

bool validateName(const std::string& name, std::string& error)
{
  if (!isValidIdentifier(name)) {
    error = "'" + name + "' is not a valid parameter name (letters, digits and '_', not starting with a digit)";
    return false;
  }
  if (isKeyword(name)) {
    error = "'" + name + "' is a reserved word";
    return false;
  }
  return true;
}

bool formatDefinition(const ParameterDefinition& def, std::string& literal,
                      std::string& annotation, std::string& error)
{
  literal.clear();
  annotation.clear();
  switch (def.type) {
  case ParamType::Bool: {
    const std::string t = trim(def.defaultValue);
    if (t != "true" && t != "false") {
      error = "The default of a checkbox must be true or false";
      return false;
    }
    literal = t;
    return true;
  }
  case ParamType::String:
    if (def.maxLength && *def.maxLength > 0) {
      if (def.defaultValue.size() > *def.maxLength) {
        error = "The default text is longer than the maximum length";
        return false;
      }
      annotation = std::to_string(*def.maxLength);
    }
    literal = quoteScadString(def.defaultValue);
    return true;
  case ParamType::Number: {
    double v = 0.0;
    if (!parseNumber(def.defaultValue, v)) {
      error = "The default value must be a number";
      return false;
    }
    literal = formatNumber(v);
    return numericAnnotation(def, {v}, annotation, error);
  }
  case ParamType::Vector: {
    std::string t = trim(def.defaultValue);
    if (t.size() >= 2 && t.front() == '[' && t.back() == ']') t = t.substr(1, t.size() - 2);
    std::vector<double> values;
    std::stringstream parts(t);
    std::string part;
    while (std::getline(parts, part, ',')) {
      double v = 0.0;
      if (!parseNumber(part, v)) {
        error = "The default value must be a list of numbers, e.g. [10, 20, 30]";
        return false;
      }
      values.push_back(v);
    }
    if (values.empty() || values.size() > 4) {
      error = "A vector parameter needs 1 to 4 numbers";
      return false;
    }
    literal = "[";
    for (size_t i = 0; i < values.size(); ++i) literal += (i ? ", " : "") + formatNumber(values[i]);
    literal += "]";
    return numericAnnotation(def, values, annotation, error);
  }
  case ParamType::Enum: {
    if (def.choices.size() < 2) {
      error = "A dropdown needs at least two choices";
      return false;
    }
    std::vector<ChoiceValue> values;
    annotation = "[";
    for (const auto& choice : def.choices) {
      const ChoiceValue value = normalizeChoice(choice.value);
      if (!value.numeric && value.text.empty()) {
        error = "A dropdown choice can't be empty";
        return false;
      }
      for (const auto& other : values) {
        if (sameChoice(other, value)) {
          error = "The dropdown choice '" + trim(choice.value) + "' is listed twice";
          return false;
        }
      }
      values.push_back(value);
      annotation += (values.size() > 1 ? ", " : "");
      annotation += value.numeric ? formatNumber(value.number) : formatCommentWord(value.text);
      const std::string label = trim(choice.label);
      if (!label.empty()) annotation += ":" + formatCommentWord(label);
    }
    annotation += "]";
    const ChoiceValue wanted = normalizeChoice(def.defaultValue);
    for (const auto& value : values) {
      if (sameChoice(value, wanted)) {
        literal = value.numeric ? formatNumber(value.number) : quoteScadString(value.text);
        return true;
      }
    }
    annotation.clear();
    error = "The default value must be one of the choices";
    return false;
  }
  }
  error = "Unknown parameter type";
  return false;
}

ParameterDefinition definitionFromParameter(const ParameterObject& parameter)
{
  ParameterDefinition def;
  def.name = parameter.name();
  def.type = parameter.type();
  def.description = parameter.description();
  def.group = parameter.group();
  switch (parameter.type()) {
  case ParamType::Bool:
    def.defaultValue = static_cast<const BoolParameter&>(parameter).defaultValue ? "true" : "false";
    break;
  case ParamType::String: {
    const auto& p = static_cast<const StringParameter&>(parameter);
    def.defaultValue = p.defaultValue;
    if (p.maximumSize) def.maxLength = *p.maximumSize;
    break;
  }
  case ParamType::Number: {
    const auto& p = static_cast<const NumberParameter&>(parameter);
    def.defaultValue = formatNumber(p.defaultValue);
    if (p.minimum) def.minimum = *p.minimum;
    if (p.maximum) def.maximum = *p.maximum;
    if (p.step) def.step = *p.step;
    break;
  }
  case ParamType::Vector: {
    const auto& p = static_cast<const VectorParameter&>(parameter);
    def.defaultValue = "[";
    for (size_t i = 0; i < p.defaultValue.size(); ++i) {
      def.defaultValue += (i ? ", " : "") + formatNumber(p.defaultValue[i]);
    }
    def.defaultValue += "]";
    if (p.minimum) def.minimum = *p.minimum;
    if (p.maximum) def.maximum = *p.maximum;
    if (p.step) def.step = *p.step;
    break;
  }
  case ParamType::Enum: {
    const auto& p = static_cast<const EnumParameter&>(parameter);
    for (const auto& item : p.items) {
      EnumChoice choice;
      if (const double *d = std::get_if<double>(&item.value)) {
        choice.value = formatNumber(*d);
        if (item.key != defaultNumericKey(*d) && item.key != choice.value) choice.label = item.key;
      } else {
        const std::string& text = std::get<std::string>(item.value);
        double ignored = 0.0;
        const bool needsQuotes = parseNumber(text, ignored) || text.find(':') != std::string::npos ||
                                 trim(text) != text || text.empty();
        choice.value = needsQuotes ? "\"" + text + "\"" : text;
        if (item.key != text) choice.label = item.key;
      }
      def.choices.push_back(choice);
    }
    if (p.defaultValueIndex >= 0 && static_cast<size_t>(p.defaultValueIndex) < def.choices.size()) {
      def.defaultValue = def.choices[static_cast<size_t>(p.defaultValueIndex)].value;
    }
    break;
  }
  }
  return def;
}

std::vector<EnumChoice> parseChoices(const std::string& text)
{
  std::vector<EnumChoice> choices;
  std::stringstream lines(text);
  std::string line;
  while (std::getline(lines, line)) {
    line = trim(line);
    if (line.empty()) continue;
    bool inQuotes = false;
    size_t colon = std::string::npos;
    for (size_t i = 0; i < line.size(); ++i) {
      if (line[i] == '"') inQuotes = !inQuotes;
      else if (line[i] == ':' && !inQuotes) {
        colon = i;
        break;
      }
    }
    EnumChoice choice;
    choice.value = trim(line.substr(0, colon));
    if (colon != std::string::npos) {
      std::string label = trim(line.substr(colon + 1));
      if (label.size() >= 2 && label.front() == '"' && label.back() == '"') {
        label = label.substr(1, label.size() - 2);
      }
      choice.label = label;
    }
    choices.push_back(choice);
  }
  return choices;
}

std::string formatChoices(const std::vector<EnumChoice>& choices)
{
  std::string out;
  for (const auto& choice : choices) {
    if (!out.empty()) out += "\n";
    out += choice.value;
    if (!choice.label.empty()) out += ": " + choice.label;
  }
  return out;
}

std::vector<std::string> groupNames(const std::string& source)
{
  std::vector<std::string> names;
  for (const auto& header : scanGroupHeaders(source)) {
    if (header.name.empty() || header.name == "Hidden") continue;
    if (std::find(names.begin(), names.end(), header.name) == names.end()) {
      names.push_back(header.name);
    }
  }
  return names;
}

std::unique_ptr<ParameterObject> findParameter(const std::string& source,
                                               const std::string& filename,
                                               const std::string& name)
{
  ParsedSource parsed = collectSource(source, filename);
  for (auto& p : parsed.params) {
    if (p.name == name) return std::move(p.object);
  }
  return nullptr;
}

DefinitionResult insertParameter(const std::string& source, const std::string& filename,
                                 const ParameterDefinition& def)
{
  DefinitionResult result;
  result.text = source;
  std::string error;
  const std::string name = trim(def.name);
  std::string literal, annotation;
  const std::string group = normalizeGroup(def.group);
  if (!validateName(name, error) || !validateGroup(group, error) ||
      !formatDefinition(def, literal, annotation, error)) {
    result.errors.push_back(error);
    return result;
  }
  const ParsedSource parsed = collectSource(source, filename);
  if (!parsed.ok) {
    result.errors.push_back("The design can't be parsed; fix the errors first");
    return result;
  }
  const std::vector<int> uses = variableUses(source, name, std::string::npos);
  if (!uses.empty()) {
    result.errors.push_back("'" + name + "' is already used in this file (line " + joinLines(uses) + ")");
    return result;
  }

  ParameterDefinition normalized = def;
  normalized.name = name;
  normalized.group = group;
  const std::string text =
    insertBlock(source, parsed, group, makeBlock(normalized, literal, annotation, newlineOf(source)));
  verify(text, filename, signaturesOf(parsed, ""), name, &normalized, result);
  return result;
}

DefinitionResult deleteParameter(const std::string& source, const std::string& filename,
                                 const std::string& name)
{
  DefinitionResult result;
  result.text = source;
  const ParsedSource parsed = collectSource(source, filename);
  if (!parsed.ok) {
    result.errors.push_back("The design can't be parsed; fix the errors first");
    return result;
  }
  const ParsedParam *p = findParsed(parsed, name);
  if (!p) {
    result.errors.push_back("'" + name + "' is not a customizer parameter of this file");
    return result;
  }
  if (p->overwritten) {
    result.errors.push_back("'" + name + "' is assigned more than once; delete it by hand");
    return result;
  }
  const std::vector<int> uses = variableUses(source, name, p->begin);
  if (!uses.empty()) {
    result.errors.push_back("'" + name + "' is still used on line " + joinLines(uses));
    return result;
  }
  std::string text, error;
  if (!removeBlock(source, parsed, *p, text, error)) {
    result.errors.push_back(error);
    return result;
  }
  verify(text, filename, signaturesOf(parsed, name), name, nullptr, result);
  return result;
}

DefinitionResult editParameter(const std::string& source, const std::string& filename,
                               const std::string& oldName, const ParameterDefinition& def)
{
  DefinitionResult result;
  result.text = source;
  std::string error;
  const std::string newName = trim(def.name);
  const std::string group = normalizeGroup(def.group);
  const std::string description = cleanDescription(def.description);
  std::string literal, annotation;
  if (!validateName(newName, error) || !validateGroup(group, error) ||
      !formatDefinition(def, literal, annotation, error)) {
    result.errors.push_back(error);
    return result;
  }
  const ParsedSource parsed = collectSource(source, filename);
  if (!parsed.ok) {
    result.errors.push_back("The design can't be parsed; fix the errors first");
    return result;
  }
  const ParsedParam *p = findParsed(parsed, oldName);
  if (!p) {
    result.errors.push_back("'" + oldName + "' is not a customizer parameter of this file");
    return result;
  }
  if (p->overwritten) {
    result.errors.push_back("'" + oldName + "' is assigned more than once; edit it by hand");
    return result;
  }

  std::string oldLiteral, oldAnnotation;
  const ParameterDefinition oldDef = definitionFromParameter(*p->object);
  if (!formatDefinition(oldDef, oldLiteral, oldAnnotation, error)) {
    oldLiteral.clear();
    oldAnnotation = "\x01";  // unknown: always rewrite
  }

  struct Edit {
    size_t begin, end;
    std::string text;
  };
  std::vector<Edit> edits;
  const std::string nl = newlineOf(source);
  const bool typeChanged = def.type != p->object->type();

  if (typeChanged || literal != oldLiteral) {
    if (p->valueBegin == std::string::npos) {
      result.errors.push_back("Could not locate the value of '" + oldName + "' in the source");
      return result;
    }
    edits.push_back({p->valueBegin, p->valueEnd, literal});
  }

  if (typeChanged || annotation != oldAnnotation) {
    if (!ownsItsLines(source, *p, error)) {
      result.errors.push_back(error);
      return result;
    }
    if (p->firstLine != p->lastLine) {
      result.errors.push_back("line " + std::to_string(p->firstLine) + ": '" + oldName +
                              "' spans several lines; edit its annotation by hand");
      return result;
    }
    const size_t lineEnd = lineContentEnd(source, p->end);
    const size_t comment = source.find("//", p->end);
    if (comment != std::string::npos && comment < lineEnd) {
      if (annotation.empty()) {
        size_t from = comment;
        while (from > p->end && (source[from - 1] == ' ' || source[from - 1] == '\t')) --from;
        edits.push_back({from, lineEnd, ""});
      } else {
        edits.push_back({comment, lineEnd, "// " + annotation});
      }
    } else if (!annotation.empty()) {
      edits.push_back({p->end, p->end, " // " + annotation});
    }
  }

  if (description != p->object->description()) {
    if (!ownsItsLines(source, *p, error)) {
      result.errors.push_back(error);
      return result;
    }
    const size_t stmtStart = lineStartAt(source, p->begin);
    const BlockRange range = blockRangeOf(source, *p);
    if (range.hasDescription) {
      const size_t contentEnd = lineContentEnd(source, range.from);
      if (!description.empty()) {
        edits.push_back({range.from, contentEnd, "// " + description});
      } else if (range.from > 0 && lineIsComment(source, lineStartAt(source, range.from - 1))) {
        edits.push_back({range.from, contentEnd, ""});  // keep a blank line, see removeBlock()
      } else {
        edits.push_back({range.from, stmtStart, ""});
      }
    } else if (!description.empty()) {
      edits.push_back({stmtStart, stmtStart, "// " + description + nl});
    }
  }

  std::string text = source;
  std::sort(edits.begin(), edits.end(), [](const Edit& a, const Edit& b) { return a.begin > b.begin; });
  for (const Edit& edit : edits) text.replace(edit.begin, edit.end - edit.begin, edit.text);

  if (group != p->object->group()) {
    const ParsedSource moved = collectSource(text, filename);
    const ParsedParam *q = moved.ok ? findParsed(moved, oldName) : nullptr;
    if (!q) {
      result.errors.push_back("Could not locate '" + oldName + "' after editing it");
      return result;
    }
    const BlockRange range = blockRangeOf(text, *q);
    std::string block = text.substr(range.from, range.to - range.from);
    if (block.empty() || block.back() != '\n') block += nl;
    std::string without;
    if (!removeBlock(text, moved, *q, without, error)) {
      result.errors.push_back(error);
      return result;
    }
    const ParsedSource rest = collectSource(without, filename);
    if (!rest.ok) {
      result.errors.push_back("Could not move '" + oldName + "' to group '" + group + "'");
      return result;
    }
    text = insertBlock(without, rest, group, block);
  }

  if (newName != oldName) {
    const RenameResult renamed = renameParameter(text, oldName, newName);
    if (!renamed.ok) {
      result.errors = renamed.errors;
      return result;
    }
    text = renamed.text;
  }

  ParameterDefinition expected = def;
  expected.name = newName;
  expected.group = group;
  verify(text, filename, signaturesOf(parsed, oldName), newName, &expected, result);
  return result;
}

}  // namespace ParameterSourceRewriter
