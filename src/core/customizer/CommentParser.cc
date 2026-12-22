#include "core/customizer/CommentParser.h"

#include <boost/range/adaptor/reversed.hpp>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/Expression.h"
#include "core/customizer/Annotation.h"
// gcc 4.8 and earlier have issues with std::regex see
// #2291 and
// https://stackoverflow.com/questions/12530406/is-gcc-4-8-or-earlier-buggy-about-regular-expressions
// therefore, we use boost::regex
#include <boost/regex.hpp>

struct GroupInfo {
  std::string commentString;
  int lineNo;
};

using GroupList = std::vector<GroupInfo>;

/*
   Returns true if text[pos] starts an escaped quote or backslash in a string. These are the only
   escapes that matter for finding the end of the string; any other character after a backslash is
   scanned as usual, which also leaves line endings to the line handling.
 */
static bool isEscape(const std::string& text, std::size_t pos)
{
  return text[pos] == '\\' && pos + 1 < text.length() && (text[pos + 1] == '"' || text[pos + 1] == '\\');
}

/*
   Finds line to break stop parsing parsing parameters

 */

static int getLineToStop(const std::string& fulltext, char comment_char)
{
  int lineNo = 1;
  bool inString = false;
  char line_comment[3] = {comment_char, comment_char, '\0'};
  char line_comment_o[3] = {comment_char, '*', '\0'};
  char line_comment_c[3] = {'*', comment_char, '\0'};
  for (unsigned int i = 0; i < fulltext.length(); ++i) {
    // increase line number
    if (fulltext[i] == '\n') {
      lineNo++;
      continue;
    }

    // skip escaped characters inside strings
    if (inString && isEscape(fulltext, i)) {
      i++;
      continue;
    }

    // start or end of string negate the checkpoint
    if (fulltext[i] == '"') {
      inString = !inString;
      continue;
    }

    if (!inString && fulltext.compare(i, 2, line_comment) == 0) {
      i++;
      while (i < fulltext.length() && fulltext[i] != '\n') i++;
      lineNo++;
      continue;
    }

    // start of multi line comment if check is true
    if (!inString && fulltext.compare(i, 2, line_comment_o) == 0) {
      i++;
      if (i < fulltext.length()) {
        i++;
      } else {
        continue;
      }
      // till */ every character is comment
      while (fulltext.compare(i, 2, line_comment_c) != 0 && i < fulltext.length()) {
        if (fulltext[i] == '\n') {
          lineNo++;
        }
        i++;
      }
    }

    if (comment_char == '/' && i < fulltext.length() && fulltext[i] == '{') {
      return lineNo;
    }
    if (comment_char == '#' && i < fulltext.length() && fulltext.compare(i, 1, "(") == 0) {
      return lineNo;
    }
  }
  return lineNo;
}

/*
   Returns the end of the line containing position pos: the position of
   the '\n', or the end of the text. The '\r' of a "\r\n" line ending is
   not part of the line.
 */
static std::size_t findLineEnd(const std::string& fulltext, std::size_t pos)
{
  std::size_t end = fulltext.find('\n', pos);
  if (end == std::string::npos) end = fulltext.size();
  if (end > pos && fulltext[end - 1] == '\r') end--;
  return end;
}

/*
   Finds the given line in the given source code text, and
   extracts the comment (excluding the "//" prefix)
 */
static std::string getComment(const std::string& fulltext, int line, char comment_char)
{
  char line_comment[3] = {comment_char, comment_char, '\0'};
  if (line < 1) return "";

  // Locate line
  std::size_t start = 0;
  for (; start < fulltext.length(); ++start) {
    if (line <= 1) break;
    if (fulltext[start] == '\n') line--;
  }

  std::size_t end = findLineEnd(fulltext, start + 1);

  std::string comment = fulltext.substr(start, end - start);

  // Locate comment
  unsigned int startText = 0;
  int noOfSemicolon = 0;
  bool inString = false;
  for (; startText < comment.length() - 1; ++startText) {
    if (inString && isEscape(comment, startText)) {
      startText++;
      continue;
    }
    if (comment[startText] == '"') inString = !inString;
    if (!inString) {
      if (comment.compare(startText, 2, line_comment) == 0) break;
      if (comment[startText] == ';' && noOfSemicolon > 0) return "";
      if (comment[startText] == ';') noOfSemicolon++;
    }
  }

  if (startText + 2 > comment.length()) return "";

  std::string result = comment.substr(startText + 2);
  return result;
}

/*
   Extracts a parameter description from comment on the given line.
   Returns description, without any "//"
 */
static std::string getDescription(const std::string& fulltext, int line, char comment_char)
{
  char line_comment[3] = {comment_char, comment_char, '\0'};
  if (line < 1) return "";

  unsigned int start = 0;
  for (; start < fulltext.length(); ++start) {
    if (line <= 1) break;
    if (fulltext[start] == '\n') line--;
  }

  // not a valid description
  if (fulltext.compare(start, 2, line_comment) != 0) return "";

  // Jump over the two forward slashes
  start = start + 2;

  // Jump over all the spaces
  while (fulltext[start] == ' ' || fulltext[start] == '\t') start++;
  std::string retString = "";

  // go till the end of the line
  const std::size_t end = findLineEnd(fulltext, start);
  while (start < end) {
    // replace // with space
    if (fulltext.compare(start, 2, line_comment) == 0) {
      retString += " ";
      start++;
    } else {
      retString += fulltext[start];
    }
    start++;
  }
  return retString;
}

/*
   Create groups by parsing the multi line comment provided.
   Returns nullopt if the comment has no [Name], so it is not a group header.
 */
static std::optional<GroupInfo> createGroup(std::string comment, int lineNo)
{
  // store info related to group
  GroupInfo groupInfo;
  std::string finalGroupName;
  bool found = false;

  boost::regex regex("\\[(.*?)\\]");
  boost::match_results<std::string::const_iterator> match;
  while (boost::regex_search(comment, match, regex)) {
    found = true;
    std::string groupName = match[1].str();
    if (finalGroupName.empty()) {
      finalGroupName = groupName;
    } else {
      finalGroupName.push_back('-');
      finalGroupName.append(groupName);
    }
    groupName.clear();
    comment = match.suffix();
  }
  if (!found) return std::nullopt;

  groupInfo.commentString = finalGroupName;
  groupInfo.lineNo = lineNo;
  return groupInfo;
}

/*
   This function collect all groups of parameters described in the
   scad file.
 */
static GroupList collectGroups(const std::string& fulltext, char comment_char)
{
  GroupList groupList;    // container of all group names
  int lineNo = 1;         // tracks line number
  bool inString = false;  // check if its string or (line-) commen, char comment_startt
  char line_comment[3] = {comment_char, comment_char, '\0'};
  char line_comment_o[3] = {comment_char, '*', '\0'};
  char line_comment_c[3] = {'*', comment_char, '\0'};

  // iterate through whole scad file
  for (unsigned int i = 0; i < fulltext.length(); ++i) {
    // increase line number
    if (fulltext[i] == '\n') {
      lineNo++;
      continue;
    }

    // skip escaped characters inside strings
    if (inString && isEscape(fulltext, i)) {
      i++;
      continue;
    }

    // start or end of string negate the checkpoint
    if (fulltext[i] == '"') {
      inString = !inString;
      continue;
    }

    if (!inString && fulltext.compare(i, 2, line_comment) == 0) {
      i++;
      while (i < fulltext.length() && fulltext[i] != '\n') i++;
      lineNo++;
      continue;
    }

    // start of multi line comment if check is true
    if (!inString && fulltext.compare(i, 2, line_comment_o) == 0) {
      // store comment
      std::string comment;
      i++;
      if (i < fulltext.length()) {
        i++;
      } else {
        continue;
      }
      bool isGroup = true;
      // till / every character is comment
      while (fulltext.compare(i, 2, line_comment_c) != 0 && i < fulltext.length()) {
        if (fulltext[i] == '\n') {
          lineNo++;
          isGroup = false;
        }
        comment += fulltext[i];
        i++;
      }

      // Only a single-line comment containing [Name] starts a group. Other
      // comments like /* note */ must not end the current group.
      if (isGroup) {
        if (auto group = createGroup(comment, lineNo)) groupList.push_back(*group);
      }
    }
  }
  return groupList;
}

/*!
   Insert Parameters in AST of given scad file
   form of annotations
 */
void CommentParser::collectParameters(const std::string& fulltext, SourceFile *root_file,
                                      char comment_char)
{
  static auto EmptyStringLiteral(std::make_shared<Literal>(""));

  // Get all groups of parameters
  GroupList groupList = collectGroups(fulltext, comment_char);
  int parseTill = getLineToStop(fulltext, comment_char);
  // Extract parameters for all literal assignments
  for (auto& assignment : root_file->scope->assignments) {
    if (!assignment->getExpr()->isLiteral()) continue;  // Only consider literals

    int firstLine = 0;
    Location location(Location::NONE);
    if (comment_char != '#') {
      // get location of assignment node
      auto firstLocation = assignment->location();
      auto overwriteLocation = assignment->locationOfOverwrite();
      location = overwriteLocation.isNone() ? firstLocation : overwriteLocation;
      firstLine = location.firstLine();
    } else {
      // search for line number of parameter  in code
      firstLine = 0;
      boost::regex ex_variable(R"(^(\w+)\s*=)");
      std::istringstream iss(fulltext);
      boost::smatch results;
      int lineNo = 0;
      for (std::string line; std::getline(iss, line);) {
        lineNo++;
        if (lineNo >= parseTill) break;
        if (boost::regex_search(line, results, ex_variable) && results.size() >= 1) {
          std::string res = results[1];
          if (res == assignment->getName()) firstLine = lineNo;
        }
      }
    }
    if (firstLine >= parseTill ||
        (location.fileName() != "" && location.fileName() != root_file->getFilename() &&
         location.fileName() != root_file->getFullpath())) {
      continue;
    }
    // making list to add annotations
    auto *annotationList = new AnnotationList();

    // Extracting the parameter comment
    std::shared_ptr<Expression> params;
    std::string comment = getComment(fulltext, firstLine, comment_char);
    if (comment.length() >
        0) {  // don't parse what doesn't exist, so we don't get bogus errors from the parser
      // getting the node for parameter annotation
      params = CommentParser::parser(comment.c_str());
    }
    if (!params) params = EmptyStringLiteral;

    // adding parameter to the list
    annotationList->push_back(Annotation("Parameter", params));

    // extracting the description
    std::string descr = getDescription(fulltext, firstLine - 1, comment_char);
    if (descr != "") {
      // creating node for description
      std::shared_ptr<Expression> expr(new Literal(descr));
      annotationList->push_back(Annotation("Description", expr));
    }

    // Look for the group to which the given assignment belong
    for (const auto& groupInfo : boost::adaptors::reverse(groupList)) {
      if (groupInfo.lineNo < firstLine) {
        // creating node for description
        std::shared_ptr<Expression> expr(new Literal(groupInfo.commentString));
        annotationList->push_back(Annotation("Group", expr));
        break;
      }
    }
    assignment->addAnnotations(annotationList);
  }
}
