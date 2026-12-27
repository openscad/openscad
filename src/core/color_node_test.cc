#include "core/ColorNode.h"

#include <catch2/catch_all.hpp>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/Assignment.h"
#include "core/Builtins.h"
#include "core/Context.h"
#include "core/EvaluationSession.h"
#include "core/Expression.h"
#include "core/ModuleInstantiation.h"
#include "core/module.h"
#include "utils/printutils.h"

void register_builtin_color();

namespace {

struct WarningCapture {
  std::vector<std::string> warnings;
  OutputHandlerFunc *prev_handler;
  void *prev_data;

  static void handler(const Message& msg, void *userdata)
  {
    if (msg.group == message_group::Warning) {
      static_cast<WarningCapture *>(userdata)->warnings.push_back(msg.msg);
    }
  }

  WarningCapture() : prev_handler(outputhandler), prev_data(outputhandler_data)
  {
    set_output_handler(&WarningCapture::handler, nullptr, this);
  }

  ~WarningCapture() { set_output_handler(prev_handler, nullptr, prev_data); }
};

struct RangeCheckGuard {
  bool prev;
  explicit RangeCheckGuard(bool enabled) : prev(OpenSCAD::rangeCheck) { OpenSCAD::rangeCheck = enabled; }
  ~RangeCheckGuard() { OpenSCAD::rangeCheck = prev; }
};

std::shared_ptr<Expression> make_number_vec(const std::vector<double>& vals)
{
  auto vec = std::make_shared<Vector>(Location::NONE);
  for (double v : vals) {
    vec->emplace_back(new Literal(v, Location::NONE));
  }
  return vec;
}

std::vector<std::string> eval_color(AssignmentList args, bool range_check)
{
  auto& modules = Builtins::instance().getModules();
  if (modules.find("color") == modules.end()) {
    register_builtin_color();
  }
  const auto *mod = Builtins::instance().getModules().at("color");

  EvaluationSession session{""};
  auto ctx = Context::create<Context>(&session);
  ModuleInstantiation inst("color", std::move(args), Location::NONE);

  RangeCheckGuard range_guard(range_check);
  WarningCapture capture;
  auto node = mod->instantiate(*ctx, &inst, *ctx);
  REQUIRE(node != nullptr);
  return capture.warnings;
}

}  // namespace

TEST_CASE("color() out-of-range warnings respect OpenSCAD::rangeCheck", "[core][ColorNode]")
{
  SECTION("RGB vector + alpha out of range")
  {
    auto make_args = []() {
      AssignmentList args;
      args.emplace_back(std::make_shared<Assignment>("", make_number_vec({1.2, 1.3, 1.4})));
      args.emplace_back(
        std::make_shared<Assignment>("", std::make_shared<Literal>(1.5, Location::NONE)));
      return args;
    };

    CHECK(eval_color(make_args(), false).empty());

    const auto warnings = eval_color(make_args(), true);
    REQUIRE(warnings.size() == 4);
    CHECK_THAT(warnings[0], Catch::Matchers::ContainsSubstring("Value of 1.2 is out of range"));
    CHECK_THAT(warnings[1], Catch::Matchers::ContainsSubstring("Value of 1.3 is out of range"));
    CHECK_THAT(warnings[2], Catch::Matchers::ContainsSubstring("Value of 1.4 is out of range"));
    CHECK_THAT(warnings[3], Catch::Matchers::ContainsSubstring("alpha between 0.0 and 1.0"));
  }

  SECTION("RGBA vector out of range")
  {
    auto make_args = []() {
      AssignmentList args;
      args.emplace_back(std::make_shared<Assignment>("", make_number_vec({-0.5, 0.5, 1.0, 1.9})));
      return args;
    };

    CHECK(eval_color(make_args(), false).empty());

    const auto warnings = eval_color(make_args(), true);
    REQUIRE(warnings.size() == 2);
    CHECK_THAT(warnings[0], Catch::Matchers::ContainsSubstring("Value of -0.5 is out of range"));
    CHECK_THAT(warnings[1], Catch::Matchers::ContainsSubstring("Value of 1.9 is out of range"));
  }
}
