#include "utils/printutils.h"

#include <catch2/catch_all.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "core/AST.h"
#include "utils/exceptions.h"

namespace {

// printutils keeps its state in globals (output handlers, quiet/hardwarnings flags, the suppression
// buffer, the message stack). This fixture records everything delivered to the output handlers and
// restores the globals around each test, so tests stay independent of each other and of their order.
class PrintUtilsFixture
{
public:
  PrintUtilsFixture()
  {
    resetState();
    set_output_handler(&PrintUtilsFixture::onPrint, &PrintUtilsFixture::onLog, this);
  }

  ~PrintUtilsFixture()
  {
    set_output_handler(nullptr, nullptr, nullptr);
    resetState();
  }

  PrintUtilsFixture(const PrintUtilsFixture&) = delete;
  PrintUtilsFixture& operator=(const PrintUtilsFixture&) = delete;

  // What the main output handler (console / console window) received.
  std::vector<Message> printed;
  // What the secondary handler (the GUI error log) received.
  std::vector<Message> logged;

  [[nodiscard]] std::vector<std::string> printedText() const
  {
    std::vector<std::string> result;
    for (const auto& message : printed) result.push_back(message.str());
    return result;
  }

private:
  static void onPrint(const Message& msg, void *self)
  {
    static_cast<PrintUtilsFixture *>(self)->printed.push_back(msg);
  }
  static void onLog(const Message& msg, void *self)
  {
    static_cast<PrintUtilsFixture *>(self)->logged.push_back(msg);
  }

  static void resetState()
  {
    resetSuppressedMessages();
    would_have_thrown();  // also clears the "no exceptions for warnings" mode
    print_messages_stack.clear();
    OpenSCAD::quiet = false;
    OpenSCAD::hardwarnings = false;
    OpenSCAD::debug = "";
  }
};

using Texts = std::vector<std::string>;

Location lineLocation(int line)
{
  return Location(line, 1, line, 10, std::make_shared<std::filesystem::path>());
}

}  // namespace

TEST_CASE("message groups have a name and a text style", "[printutils][message_group]")
{
  struct Case {
    message_group group;
    std::string name;
    bool plainText;
  };
  const std::vector<Case> cases = {
    {message_group::NONE, "WARNING", true},
    {message_group::Echo, "ECHO", true},
    {message_group::HtmlLink, "WARNING", false},
    {message_group::Warning, "WARNING", false},
    {message_group::UI_Warning, "WARNING", false},
    {message_group::Font_Warning, "FONT-WARNING", false},
    {message_group::Export_Warning, "EXPORT-WARNING", false},
    {message_group::Deprecated, "DEPRECATED", false},
    {message_group::Error, "ERROR", false},
    {message_group::UI_Error, "ERROR", false},
    {message_group::Export_Error, "EXPORT-ERROR", false},
    {message_group::Parser_Error, "PARSER-ERROR", false},
    {message_group::Trace, "TRACE", false},
  };

  for (const auto& test : cases) {
    INFO("group = " << static_cast<int>(test.group));
    CHECK(getGroupName(test.group) == test.name);
    CHECK(getGroupTextPlain(test.group) == test.plainText);
  }
}

TEST_CASE("quoteVar wraps a name in double quotes", "[printutils]")
{
  CHECK(quoteVar("x") == "\"x\"");
  CHECK(quoteVar("") == "\"\"");
}

TEST_CASE("quoted_string escapes newlines", "[printutils]")
{
  CHECK(quoted_string("plain") == "plain");
  CHECK(quoted_string("one\ntwo") == "one\\ntwo");
  CHECK(quoted_string("\n\n") == "\\n\\n");
}

TEST_CASE("STR concatenates anything streamable", "[printutils]")
{
  CHECK(STR() == "");
  CHECK(STR("a", 1, 2.5, 'c', std::string("d")) == "a12.5cd");
}

TEST_CASE("Message::str prefixes the group and appends the location", "[printutils][Message]")
{
  SECTION("plain groups have no prefix")
  {
    CHECK(Message("hello").str() == "hello");
    CHECK(Message("hello", message_group::HtmlLink).str() == "hello");
  }

  SECTION("other groups get a prefix")
  {
    CHECK(Message("hello", message_group::Warning).str() == "WARNING: hello");
  }

  SECTION("a known location is appended")
  {
    CHECK(Message("hello", message_group::Warning, lineLocation(7)).str() == "WARNING: hello on line 7");
  }

  SECTION("an unknown location is omitted")
  {
    CHECK(Message("hello", message_group::Warning, Location::NONE).str() == "WARNING: hello");
  }
}

TEST_CASE("make_message_obj formats its arguments", "[printutils][make_message_obj]")
{
  SECTION("with printf-style positional arguments, in any order")
  {
    const auto msg = make_message_obj("%2$s has %1$d", 3, std::string("four"));
    REQUIRE(msg.has_value());
    CHECK(msg->msg == "four has 3");
  }

  SECTION("a stray percent sign is not treated as a format directive")
  {
    const auto msg = make_message_obj("100% sure");
    REQUIRE(msg.has_value());
    CHECK(msg->msg == "100% sure");
  }

  SECTION("the group, location and docPath are kept")
  {
    const auto msg = make_message_obj(message_group::Warning, lineLocation(3), "doc.scad", "hi");
    REQUIRE(msg.has_value());
    CHECK(msg->group == message_group::Warning);
    CHECK(msg->loc.firstLine() == 3);
    CHECK(msg->docPath == "doc.scad");
  }

  SECTION("the group defaults to none")
  {
    CHECK(make_message_obj("hi")->group == message_group::NONE);
  }
}

TEST_CASE_METHOD(PrintUtilsFixture, "deprecation messages are only created once",
                 "[printutils][make_message_obj]")
{
  SECTION("the same deprecation is suppressed the second time")
  {
    CHECK(make_message_obj(message_group::Deprecated, "old thing").has_value());
    CHECK_FALSE(make_message_obj(message_group::Deprecated, "old thing").has_value());
  }

  SECTION("a different deprecation is not suppressed")
  {
    CHECK(make_message_obj(message_group::Deprecated, "old thing").has_value());
    CHECK(make_message_obj(message_group::Deprecated, "other old thing").has_value());
  }

  SECTION("the same text at a different location is not suppressed")
  {
    CHECK(make_message_obj(message_group::Deprecated, lineLocation(1), "", "old thing").has_value());
    CHECK(make_message_obj(message_group::Deprecated, lineLocation(2), "", "old thing").has_value());
  }

  SECTION("other groups are never suppressed")
  {
    CHECK(make_message_obj(message_group::Warning, "same").has_value());
    CHECK(make_message_obj(message_group::Warning, "same").has_value());
  }

  SECTION("resetSuppressedMessages makes the deprecation appear again")
  {
    CHECK(make_message_obj(message_group::Deprecated, "old thing").has_value());
    resetSuppressedMessages();
    CHECK(make_message_obj(message_group::Deprecated, "old thing").has_value());
  }
}

TEST_CASE_METHOD(PrintUtilsFixture, "PRINT delivers messages to the output handler",
                 "[printutils][PRINT]")
{
  PRINT(Message("first"));
  PRINT(Message("second", message_group::Warning));

  CHECK(printedText() == Texts{"first", "WARNING: second"});
}

TEST_CASE_METHOD(PrintUtilsFixture, "PRINT ignores empty messages except for echo",
                 "[printutils][PRINT]")
{
  PRINT(Message(""));
  PRINT(Message("", message_group::Warning));
  CHECK(printed.empty());

  PRINT(Message("", message_group::Echo));
  CHECK(printedText() == Texts{"ECHO: "});
}

TEST_CASE_METHOD(PrintUtilsFixture, "PRINT forwards only some groups to the error log",
                 "[printutils][PRINT]")
{
  struct Case {
    std::string name;
    message_group group;
    bool forwarded;
  };
  const std::vector<Case> cases = {
    {"none", message_group::NONE, false},
    {"echo", message_group::Echo, false},
    {"trace", message_group::Trace, false},
    {"html link", message_group::HtmlLink, false},
    {"warning", message_group::Warning, true},
    {"error", message_group::Error, true},
    {"deprecated", message_group::Deprecated, true},
  };

  for (const auto& test : cases) {
    SECTION(test.name)
    {
      PRINT(Message("message", test.group));

      CHECK(printed.size() == 1);
      CHECK(logged.size() == (test.forwarded ? 1 : 0));
    }
  }

  SECTION("PRINT_NOCACHE never does")
  {
    PRINT_NOCACHE(Message("message", message_group::Warning));

    CHECK(printed.size() == 1);
    CHECK(logged.empty());
  }
}

TEST_CASE_METHOD(PrintUtilsFixture, "quiet mode only lets errors through", "[printutils][PRINT]")
{
  OpenSCAD::quiet = true;

  PRINT(Message("plain"));
  PRINT(Message("warning", message_group::Warning));
  PRINT(Message("echo", message_group::Echo));
  PRINT(Message("error", message_group::Error));

  CHECK(printedText() == Texts{"ERROR: error"});
}

TEST_CASE_METHOD(PrintUtilsFixture, "LOG creates and prints a message", "[printutils][LOG]")
{
  SECTION("formatting its arguments")
  {
    LOG("value is %1$d", 42);
    LOG(message_group::Warning, "careful with %1$s", "that");

    CHECK(printedText() == Texts{"value is 42", "WARNING: careful with that"});
  }

  SECTION("showing a deprecation only once")
  {
    LOG(message_group::Deprecated, "old thing");
    LOG(message_group::Deprecated, "old thing");

    CHECK(printedText() == Texts{"DEPRECATED: old thing"});
  }
}

TEST_CASE_METHOD(PrintUtilsFixture, "the sixth identical message in a row is suppressed on the console",
                 "[printutils][suppression]")
{
  // Only warnings, errors and traces are suppressed, and only on the console, not in the error log.
  struct Case {
    std::string name;
    message_group group;
    size_t printedCount;
    size_t loggedCount;
  };
  const std::vector<Case> cases = {
    {"warning", message_group::Warning, 5, 10}, {"error", message_group::Error, 5, 10},
    {"trace", message_group::Trace, 5, 0},      {"none", message_group::NONE, 10, 0},
    {"echo", message_group::Echo, 10, 0},
  };

  for (const auto& test : cases) {
    SECTION(test.name)
    {
      for (int i = 0; i < 10; ++i) PRINT(Message("again", test.group));

      CHECK(printed.size() == test.printedCount);
      CHECK(logged.size() == test.loggedCount);
    }
  }
}

TEST_CASE_METHOD(PrintUtilsFixture, "message suppression can be interrupted and reset",
                 "[printutils][suppression]")
{
  SECTION("a different message breaks the run of repeats")
  {
    for (int i = 0; i < 4; ++i) PRINT(Message("again", message_group::Warning));
    PRINT(Message("other", message_group::Warning));
    for (int i = 0; i < 4; ++i) PRINT(Message("again", message_group::Warning));

    CHECK(printed.size() == 9);
  }

  SECTION("resetSuppressedMessages lets a suppressed message through again")
  {
    for (int i = 0; i < 6; ++i) PRINT(Message("again", message_group::Warning));
    REQUIRE(printed.size() == 5);

    resetSuppressedMessages();
    PRINT(Message("again", message_group::Warning));

    CHECK(printed.size() == 6);
  }
}

TEST_CASE_METHOD(PrintUtilsFixture, "hard warnings turn warnings into exceptions",
                 "[printutils][hardwarnings]")
{
  SECTION("a warning throws, carrying the message text")
  {
    OpenSCAD::hardwarnings = true;

    // EvaluationException does not derive from std::exception, so Catch2 can't read its message for us.
    try {
      PRINT(Message("boom", message_group::Warning));
      FAIL("expected a HardWarningException");
    } catch (const HardWarningException& e) {
      CHECK(std::string(e.what()) == "boom");
    }
    CHECK(printedText() == Texts{"WARNING: boom"});
  }

  SECTION("other groups do not throw")
  {
    OpenSCAD::hardwarnings = true;

    CHECK_NOTHROW(PRINT(Message("plain")));
    CHECK_NOTHROW(PRINT(Message("error", message_group::Error)));
    CHECK_NOTHROW(PRINT(Message("deprecated", message_group::Deprecated)));
  }

  SECTION("nothing throws when hard warnings are off")
  {
    CHECK_NOTHROW(PRINT(Message("warning", message_group::Warning)));
    CHECK_FALSE(would_have_thrown());
  }
}

TEST_CASE_METHOD(PrintUtilsFixture, "no_exceptions_for_warnings defers failures instead of throwing",
                 "[printutils][hardwarnings]")
{
  no_exceptions_for_warnings();

  SECTION("an error is remembered rather than thrown")
  {
    CHECK_NOTHROW(PRINT(Message("failed", message_group::Error)));
    CHECK(would_have_thrown());
  }

  SECTION("a hard warning is remembered rather than thrown")
  {
    OpenSCAD::hardwarnings = true;

    CHECK_NOTHROW(PRINT(Message("careful", message_group::Warning)));
    CHECK(would_have_thrown());
  }

  SECTION("a plain warning is not a failure")
  {
    CHECK_NOTHROW(PRINT(Message("careful", message_group::Warning)));
    CHECK_FALSE(would_have_thrown());
  }

  SECTION("output after the first failure is held back")
  {
    PRINT(Message("failed", message_group::Error));
    PRINT(Message("later", message_group::Error));
    PRINT(Message("much later"));

    CHECK(printedText() == Texts{"ERROR: failed"});
  }

  SECTION("would_have_thrown reports once and switches the mode off")
  {
    PRINT(Message("failed", message_group::Error));
    CHECK(would_have_thrown());
    CHECK_FALSE(would_have_thrown());

    PRINT(Message("after"));
    CHECK(printedText().back() == "after");
    CHECK_NOTHROW(PRINT(Message("failed again", message_group::Error)));
    CHECK_FALSE(would_have_thrown());
  }
}

TEST_CASE_METHOD(PrintUtilsFixture, "print_messages_push collects the messages printed afterwards",
                 "[printutils][message_stack]")
{
  SECTION("messages accumulate, separated by newlines")
  {
    print_messages_push();
    PRINT(Message("one"));
    PRINT(Message("two", message_group::Warning));

    REQUIRE(print_messages_stack.size() == 1);
    CHECK(print_messages_stack.back() == "one\nWARNING: two");
  }

  SECTION("popping the outermost level discards it")
  {
    print_messages_push();
    PRINT(Message("one"));
    print_messages_pop();

    CHECK(print_messages_stack.empty());
  }

  SECTION("popping an inner level appends it to the outer one")
  {
    print_messages_push();
    PRINT(Message("outer"));
    print_messages_push();
    PRINT(Message("inner 1"));
    PRINT(Message("inner 2"));
    print_messages_pop();

    REQUIRE(print_messages_stack.size() == 1);
    CHECK(print_messages_stack.back() == "outer\ninner 1\ninner 2");
  }

  SECTION("popping an empty inner level adds nothing")
  {
    print_messages_push();
    PRINT(Message("outer"));
    print_messages_push();
    print_messages_pop();

    CHECK(print_messages_stack.back() == "outer");
  }

  SECTION("an inner level is appended to an empty outer level without a leading newline")
  {
    print_messages_push();
    print_messages_push();
    PRINT(Message("inner"));
    print_messages_pop();

    CHECK(print_messages_stack.back() == "inner");
  }
}

TEST_CASE_METHOD(PrintUtilsFixture, "PRINTDEBUG prints only when enabled for the source file",
                 "[printutils][PRINTDEBUG]")
{
  SECTION("nothing is printed by default")
  {
    PRINTDEBUG("src/io/export.cc", "hidden");

    CHECK(printed.empty());
  }

  SECTION("'all' enables every file, and the message is tagged with the file stem")
  {
    OpenSCAD::debug = "all";
    PRINTDEBUG("src/io/export.cc", "hello");
    PRINTDEBUG("src/core/Tree.cc", "world");

    CHECK(printedText() == Texts{"export: hello", "Tree: world"});
  }

  SECTION("a file name enables only that file")
  {
    OpenSCAD::debug = "export";
    PRINTDEBUG("src/io/export.cc", "shown");
    PRINTDEBUG("src/core/Tree.cc", "hidden");

    CHECK(printedText() == Texts{"export: shown"});
  }

  SECTION("matching ignores case")
  {
    OpenSCAD::debug = "EXPORT";
    PRINTDEBUG("src/io/Export.cc", "shown");

    CHECK(printedText() == Texts{"Export: shown"});
  }
}
