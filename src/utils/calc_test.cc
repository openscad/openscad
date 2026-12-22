#include "utils/calc.h"

#include <catch2/catch_all.hpp>

TEST_CASE("decimalsRequired returns the number of decimals of a number", "[Calc]")
{
  CHECK(Calc::decimalsRequired(0) == 0);
  CHECK(Calc::decimalsRequired(12) == 0);
  CHECK(Calc::decimalsRequired(1200) == 0);
  CHECK(Calc::decimalsRequired(1e30) == 0);
  CHECK(Calc::decimalsRequired(0.5) == 1);
  CHECK(Calc::decimalsRequired(-2.25) == 2);
  CHECK(Calc::decimalsRequired(0.567) == 3);
  CHECK(Calc::decimalsRequired(0.5678) == 4);
}

TEST_CASE("decimalsRequired copes with numbers that have no exact binary representation", "[Calc]")
{
  const auto value = GENERATE(0.53, 0.54, 0.55, 0.56, 0.57, 0.58, 0.59, 0.07, 100.01);
  CAPTURE(value);
  CHECK(Calc::decimalsRequired(value) == 2);
  CHECK(Calc::decimalsRequired(-value) == 2);
}

TEST_CASE("decimalsRequired returns at most 7", "[Calc]")
{
  CHECK(Calc::decimalsRequired(0.1234567) == 7);
  CHECK(Calc::decimalsRequired(0.123456789) == 7);
  CHECK(Calc::decimalsRequired(1e-9) == 7);
}
