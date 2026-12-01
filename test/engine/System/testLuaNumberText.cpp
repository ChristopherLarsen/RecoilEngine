/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "LuaInclude.h"
#include "LuaUser.h"

#include <catch_amalgamated.hpp>
#include <limits>
#include <string>

TEST_CASE("canonical Lua match-option numbers", "[LuaNumberText]")
{
	const float inf = std::numeric_limits<float>::infinity();
	const float nan = std::numeric_limits<float>::quiet_NaN();
	struct Example { float number; const char* expected; };
	const Example examples[] = {
		{1.23456789f, "1.23456788"}, {-0.0f, "0"}, {inf, "+inf"}, {-inf, "-inf"},
		{nan, "nan"}, {-nan, "nan"},
	};
	for (const auto& example : examples) {
		char buffer[64];
		spring_lua_number_text(example.number, buffer);
		CHECK(std::string(buffer) == example.expected);
	}
}
