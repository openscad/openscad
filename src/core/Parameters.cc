/*
 *  OpenSCAD (www.openscad.org)
 *  Copyright (C) 2009-2011 Clifford Wolf <clifford@clifford.at> and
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

#include "core/Parameters.h"

#include <cassert>
#include <cstddef>
#include <initializer_list>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "core/AST.h"
#include "core/Assignment.h"
#include "core/Context.h"
#include "core/EvaluationSession.h"
#include "core/Expression.h"
#include "utils/printutils.h"

Parameters::Parameters(ContextFrame&& frame, Location loc)
  : loc(std::move(loc)), frame(std::move(frame)), handle(&this->frame)
{
}

Parameters::Parameters(Parameters&& other) noexcept
  : loc(std::move(other.loc)), frame(std::move(other).to_context_frame()), handle(&this->frame)
{
}

boost::optional<const Value&> Parameters::lookup(const std::string& name) const
{
  if (ContextFrame::is_config_variable(name)) {
    return frame.session()->try_lookup_special_variable(name);
  } else {
    return frame.lookup_local_variable(name);
  }
}

const Value& Parameters::get(const std::string& name) const
{
  boost::optional<const Value&> value = lookup(name);
  if (!value) {
    return Value::undefined;
  }
  return *value;
}

const Value& Parameters::get(const std::initializer_list<std::string> names) const
{
  std::string matchName;
  boost::optional<const Value&> matchValue;

  for (const std::string& name : names) {
    boost::optional<const Value&> value = lookup(name);
    if (value && value->isDefined()) {
      if (!matchValue) {
        matchName = name;
        matchValue = value;
      } else {
        LOG(message_group::Warning, loc, documentRoot(), "Specified both %1$s and %2$s",
            quoteVar(matchName), quoteVar(name));
      }
    }
  }

  return matchValue ? *matchValue : Value::undefined;
}

double Parameters::get(const std::string& name, double default_value) const
{
  boost::optional<const Value&> value = lookup(name);
  return (value && value->type() == Value::Type::NUMBER) ? value->toDouble() : default_value;
}

const std::string& Parameters::get(const std::string& name, const std::string& default_value) const
{
  boost::optional<const Value&> value = lookup(name);
  return (value && value->type() == Value::Type::STRING) ? value->toStrUtf8Wrapper().toString()
                                                         : default_value;
}

bool Parameters::valid(const std::string& name, const Value& value, Value::Type type)
{
  if (value.type() == type) {
    return true;
  }
  print_argConvert_warning(caller, name, value, {type}, loc, documentRoot());
  return false;
}

// Note:  unused, doesn't really work right because in some cases where the parameter
// is not supplied, lookup() returns an existing Value with a value of undef.
bool Parameters::valid_required(const std::string& name, Value::Type type)
{
  boost::optional<const Value&> value = lookup(name);
  if (!value) {
    LOG(message_group::Warning, loc, documentRoot(), "%1$s: missing argument %2$s", caller,
        quoteVar(name));
    return false;
  }
  return valid(name, *value, type);
}

bool Parameters::valid(const std::string& name, Value::Type type)
{
  boost::optional<const Value&> value = lookup(name);
  if (!value || value->isUndefined()) {
    return true;
  }
  return valid(name, *value, type);
}

// Handle all general warnings and return true if a valid number is found.
bool Parameters::validate_number(const std::string& name, double& out)
{
  boost::optional<const Value&> value = lookup(name);
  if (!value || value->isUndefined()) {
    return false;
  } else if (valid(name, *value, Value::Type::NUMBER)) {
    if (value->getFiniteDouble(out)) {
      return true;
    } else {
      LOG(message_group::Warning, loc, documentRoot(),
          "%1$s(..., %2$s=%3$s) argument cannot be infinite or nan", caller, name, value->toString());
      return false;
    }
  }
  return false;
}

void Parameters::print_range_warning(const std::string& name, const std::string& used)
{
  LOG(message_group::Warning, loc, documentRoot(),
      "%1$s(..., %2$s=%3$s) argument is out of range, using %4$s", caller, name,
      get(name).toEchoStringNoThrow(), used);
}

ContextFrame Parameters::to_context_frame() &&
{
  handle.release();
  return std::move(frame);
}

template <class T, class F>
static ContextFrame parse_without_defaults(Arguments arguments, const Location& loc,
                                           const std::vector<T>& required_parameters,
                                           const std::vector<T>& optional_parameters,
                                           bool warn_for_unexpected_arguments, F parameter_name)
{
  ContextFrame output{arguments.session()};

  std::set<std::string> named_arguments;

  size_t parameter_position = 0;
  bool warned_for_extra_arguments = false;

  for (auto& argument : arguments) {
    std::string name;
    if (argument.name) {
      name = *argument.name;
      if (named_arguments.count(name)) {
        LOG(message_group::Warning, loc, arguments.documentRoot(),
            "argument %1$s supplied more than once", quoteVar(name));
      } else if (output.lookup_local_variable(name)) {
        LOG(message_group::Warning, loc, arguments.documentRoot(),
            "argument %1$s overrides positional argument", quoteVar(name));
      } else if (warn_for_unexpected_arguments && !ContextFrame::is_config_variable(name)) {
        bool found = false;
        for (const auto& parameter : required_parameters) {
          if (parameter_name(parameter) == name) {
            found = true;
            break;
          }
        }
        for (const auto& parameter : optional_parameters) {
          if (parameter_name(parameter) == name) {
            found = true;
            break;
          }
        }
        if (!found) {
          LOG(message_group::Warning, loc, arguments.documentRoot(), "unexpected argument %1$s",
              quoteVar(name));
        }
      }
      named_arguments.insert(name);
    } else {
      while (parameter_position < required_parameters.size() + optional_parameters.size()) {
        std::string candidate_name =
          (parameter_position < required_parameters.size())
            ? parameter_name(required_parameters[parameter_position])
            : parameter_name(optional_parameters[parameter_position - required_parameters.size()]);
        parameter_position++;
        if (!named_arguments.count(candidate_name)) {
          name = candidate_name;
          break;
        }
      }
      if (name.empty()) {
        if (warn_for_unexpected_arguments && !warned_for_extra_arguments) {
          LOG(message_group::Warning, loc, arguments.documentRoot(),
              "Too many unnamed arguments supplied");
          warned_for_extra_arguments = true;
        }
        continue;
      }
    }

    output.set_variable(name, std::move(argument.value));
  }
  return output;
}

Parameters Parameters::parse(Arguments arguments, const Location& loc,
                             const std::vector<std::string>& required_parameters,
                             const std::vector<std::string>& optional_parameters)
{
  ContextFrame frame{parse_without_defaults(std::move(arguments), loc, required_parameters,
                                            optional_parameters, true,
                                            [](const std::string& s) -> std::string { return s; })};

  for (const auto& parameter : required_parameters) {
    if (!frame.lookup_local_variable(parameter)) {
      frame.set_variable(parameter, Value::undefined.clone());
    }
  }

  return Parameters{std::move(frame), loc};
}

Parameters Parameters::parse(Arguments arguments, const Location& loc,
                             const AssignmentList& required_parameters,
                             const std::shared_ptr<const Context>& defining_context)
{
  ContextFrame frame{parse_without_defaults(
    std::move(arguments), loc, required_parameters, {}, OpenSCAD::parameterCheck,
    [](const std::shared_ptr<Assignment>& assignment) { return assignment->getName(); })};

  for (const auto& parameter : required_parameters) {
    // see builtin_functions.cc::builtin_object() for an explanation
    if (parameter->getName() == THIS_PARAMETER) {
      auto const it = defining_context->lookup_local_variable(THIS_CONTEXT);
      if (it) {
        frame.set_variable(THIS_PARAMETER, it->clone());
        continue;
      }
    }

    if (!frame.lookup_local_variable(parameter->getName())) {
      if (parameter->getExpr()) {
        frame.set_variable(parameter->getName(), parameter->getExpr()->evaluate(defining_context));
      } else {
        frame.set_variable(parameter->getName(), Value::undefined.clone());
      }
    }
  }

  return Parameters{std::move(frame), loc};
}

void Parameters::set_caller(const std::string& caller)
{
  this->caller = caller;
}

/**
 * Return a radius value by looking up both a diameter and radius variable.
 * The diameter has higher priority, so if found an additionally set radius
 * value is ignored.  Warns on invalid values.
 *
 * @param found_var name of the variable that was found, if any; else, empty string.
 * @param radius_var name of the variable to lookup for the radius value.
 * @param diameter_var name of the variable to lookup for the diameter value.
 * @param noZero True (default) if zero is not allowed.
 * @return radius value of type Value::Type::NUMBER, or nothing if both variables are invalid or not set.
 */
boost::optional<const Value> Parameters::lookupRadius(std::string& found_var,
                                                      const std::string& diameter_var,
                                                      const std::string& radius_var, bool noZero) const
{
  const auto& d = get(diameter_var);
  const auto& r = get(radius_var);
  for (const auto& [var, value] : {std::pair{&diameter_var, &d}, std::pair{&radius_var, &r}}) {
    if (value->isDefined() && value->type() != Value::Type::NUMBER) {
      LOG(message_group::Warning, loc, documentRoot(),
          "Unable to convert %1$s(..., %2$s=%3$s) parameter to a number", caller, *var,
          value->toEchoStringNoThrow());
    }
  }
  const auto r_defined = (r.type() == Value::Type::NUMBER);
  const auto d_defined = (d.type() == Value::Type::NUMBER);
  double rval;

  if (d_defined) {
    if (r_defined) {
      LOG(message_group::Warning, loc, documentRoot(),
          "Ignoring radius argument %1$s as diameter %2$s is defined too.", quoteVar(radius_var),
          quoteVar(diameter_var));
    }
    rval = d.toDouble() / 2.0;
    found_var = diameter_var;
  } else if (r_defined) {
    rval = r.toDouble();
    found_var = radius_var;
  } else {
    found_var = "";
    return boost::none;
  }

  if (OpenSCAD::rangeCheck) {
    // This should probably be merged with Parameters::validate_number.
    if (!std::isfinite(rval)) {
      LOG(message_group::Warning, loc, documentRoot(),
          "%1$s(..., %2$s=%3$s) argument cannot be infinite or nan", caller, found_var,
          get(found_var).toString());
    } else if (noZero && rval <= 0) {
      LOG(message_group::Warning, loc, documentRoot(),
          "%1$s(..., %2$s=%3$s) argument must be greater than zero", caller, found_var,
          get(found_var).toString());
    } else if (rval < 0) {
      LOG(message_group::Warning, loc, documentRoot(),
          "%1$s(..., %2$s=%3$s) argument cannot be negative", caller, found_var,
          get(found_var).toString());
    }
  }

  return boost::optional<const Value>(rval);
}

void print_argCnt_warning(const std::string& name, int found, const std::string& expected,
                          const Location& loc, const std::string& documentRoot)
{
  LOG(message_group::Warning, loc, documentRoot,
      "%1$s() number of parameters does not match: expected %2$s, found %3$i", name, expected, found);
}

void print_argConvert_positioned_warning(const std::string& calledName, const std::string& where,
                                         const Value& found, std::vector<Value::Type> expected,
                                         const Location& loc, const std::string& documentRoot)
{
  std::stringstream message;
  message << calledName << "() parameter could not be converted: " << where << ": expected ";
  if (expected.size() == 1) {
    message << Value::typeName(expected[0]);
  } else {
    assert(expected.size() > 0);
    message << "one of (" << Value::typeName(expected[0]);
    for (size_t i = 1; i < expected.size(); i++) {
      message << ", " << Value::typeName(expected[i]);
    }
    message << ")";
  }
  message << ", found " << found.typeName() << " " << "(" << found.toEchoStringNoThrow() << ")";
  LOG(message_group::Warning, loc, documentRoot, "%1$s", message.str());
}

void print_argConvert_warning(const std::string& calledName, const std::string& argName,
                              const Value& found, std::vector<Value::Type> expected, const Location& loc,
                              const std::string& documentRoot)
{
  std::stringstream message;
  message << calledName << "(..., " << argName << "=" << found.toEchoStringNoThrow()
          << ") Invalid type: expected ";
  if (expected.size() == 1) {
    message << Value::typeName(expected[0]);
  } else {
    assert(expected.size() > 0);
    message << "one of (" << Value::typeName(expected[0]);
    for (size_t i = 1; i < expected.size(); i++) {
      message << ", " << Value::typeName(expected[i]);
    }
    message << ")";
  }
  message << ", found " << found.typeName();
  LOG(message_group::Warning, loc, documentRoot, "%1$s", message.str());
}
