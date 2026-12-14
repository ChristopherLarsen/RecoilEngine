/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// LuaRun's answer (Core/LuaRun/LuaRunRule.h, ZERO-LUA-ENGINE-PLAN.md ZL-2). The mirror table with the game's dev_run.lua is
// the "luagate" JSON cases (Test/LuaGate/LuaGateCasesTest.cpp); this checks the off|dev|test step on top of it.

#include "../KT1Test.h"
#include "../../Core/LuaRun/LuaRunRule.h"

#include <string>

namespace R = KT1::Core::LuaRun;

KT1_CASE("LUARUN-MODE", "test wins, then the gate's dev, else off; only off wants no Lua") {
	KT1_CHECK(R::Decide(false, false) == R::Mode::Off);
	KT1_CHECK(R::Decide(true, false) == R::Mode::Dev);
	KT1_CHECK(R::Decide(false, true) == R::Mode::Test);
	KT1_CHECK(R::Decide(true, true) == R::Mode::Test);
	KT1_CHECK(!R::Wanted(R::Mode::Off));
	KT1_CHECK(R::Wanted(R::Mode::Dev));
	KT1_CHECK(R::Wanted(R::Mode::Test));
	KT1_CHECK_EQ(std::string(R::Name(R::Mode::Off)), std::string("off"));
	KT1_CHECK_EQ(std::string(R::Name(R::Mode::Dev)), std::string("dev"));
	KT1_CHECK_EQ(std::string(R::Name(R::Mode::Test)), std::string("test"));
}
