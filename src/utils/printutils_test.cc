#include "utils/printutils.h"

#include <catch2/catch_all.hpp>
#include <string>
#include <vector>

namespace {

struct CapturedLogs {
  std::vector<std::string> output;
  std::vector<std::string> diagnostic;
};

void captureOutput(const Message& msg, void *userdata)
{
  static_cast<CapturedLogs *>(userdata)->output.push_back(msg.msg);
}

void captureDiagnostic(const Message& msg, void *userdata)
{
  static_cast<CapturedLogs *>(userdata)->diagnostic.push_back(msg.msg);
}

}  // namespace

TEST_CASE("ScopedOutputHandler saves, nests, and restores handlers", "[printutils][output_handler]")
{
  CapturedLogs outer;
  CapturedLogs inner;

  const ScopedOutputHandler outerGuard(
    {.output = &captureOutput, .diagnostic = &captureDiagnostic, .userdata = &outer});
  LOG("outer info");
  LOG(message_group::UI_Warning, "outer warning");

  {
    const ScopedOutputHandler innerGuard(
      {.output = &captureOutput, .diagnostic = &captureDiagnostic, .userdata = &inner});
    LOG("inner info");
    LOG(message_group::UI_Error, "inner error");
  }

  // Outer handler (both output and diagnostic sinks + userdata) must be restored.
  LOG("after inner");
  LOG(message_group::Warning, "after inner warning");

  CHECK(outer.output ==
        std::vector<std::string>{"outer info", "outer warning", "after inner", "after inner warning"});
  CHECK(outer.diagnostic == std::vector<std::string>{"outer warning", "after inner warning"});

  CHECK(inner.output == std::vector<std::string>{"inner info", "inner error"});
  CHECK(inner.diagnostic == std::vector<std::string>{"inner error"});
}

TEST_CASE("ScopedOutputHandler can temporarily clear and restore handler",
          "[printutils][output_handler]")
{
  CapturedLogs outer;

  const ScopedOutputHandler outerGuard(
    {.output = &captureOutput, .diagnostic = &captureDiagnostic, .userdata = &outer});
  LOG("before clear");
  {
    const ScopedOutputHandler cleared;
    LOG(message_group::HtmlLink, "suppressed while cleared");
  }
  LOG("after clear");

  CHECK(outer.output == std::vector<std::string>{"before clear", "after clear"});
  CHECK(outer.diagnostic.empty());
}

TEST_CASE("OutputHandler routes only diagnostic groups to diagnostic sink",
          "[printutils][output_handler]")
{
  CapturedLogs logs;
  const ScopedOutputHandler guard(
    {.output = &captureOutput, .diagnostic = &captureDiagnostic, .userdata = &logs});

  LOG(message_group::NONE, "plain");
  LOG(message_group::Echo, "echo");
  LOG(message_group::Trace, "trace");
  LOG(message_group::HtmlLink, "link");
  LOG(message_group::Warning, "warn");
  LOG(message_group::Error, "err");
  LOG(message_group::UI_Warning, "ui-warn");
  LOG(message_group::UI_Error, "ui-err");

  CHECK(logs.output ==
        std::vector<std::string>{"plain", "echo", "trace", "link", "warn", "err", "ui-warn", "ui-err"});
  CHECK(logs.diagnostic == std::vector<std::string>{"warn", "err", "ui-warn", "ui-err"});
}
