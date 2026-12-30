#include "utils/printutils.h"

#include <catch2/catch_all.hpp>

TEST_CASE("message groups are colored by severity", "[printutils][message_group]")
{
  const auto warningColor = getGroupColor(message_group::Warning);
  const auto errorColor = getGroupColor(message_group::Error);
  REQUIRE(warningColor != errorColor);

  for (const auto group : {message_group::Deprecated, message_group::UI_Warning,
                           message_group::Font_Warning, message_group::Export_Warning}) {
    INFO("group = " << getGroupName(group));
    CHECK(getGroupColor(group) == warningColor);
  }

  for (const auto group :
       {message_group::UI_Error, message_group::Export_Error, message_group::Parser_Error}) {
    INFO("group = " << getGroupName(group));
    CHECK(getGroupColor(group) == errorColor);
  }
}
