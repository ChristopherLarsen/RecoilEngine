/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The guard's counter (Core/LuaGuard/LuaGuardCore.h, ZERO-LUA-ENGINE-PLAN.md ZL-1).

#include "../KT1Test.h"
#include "../../Core/LuaGuard/LuaGuardCore.h"

using KT1::Core::LuaGuard::Counter;

KT1_CASE("LUAGUARD-WINDOW", "counts only between match start and game over, in a match that wants no Lua") {
	Counter c;
	KT1_CHECK(!c.Hit("LuaRules", "GameFrame"));      // before frame 0: loading, not counted
	KT1_CHECK_EQ(c.Calls(), (uint64_t) 0);
	c.Start(false);
	KT1_CHECK(c.Hit("LuaUI", "DrawScreen"));        // first hit of a site
	KT1_CHECK(!c.Hit("LuaUI", "DrawScreen"));
	KT1_CHECK(c.Hit("LuaParser", "gamedata/x.lua"));
	KT1_CHECK_EQ(c.Calls(), (uint64_t) 3);
	KT1_CHECK_EQ(c.Sites().at("LuaUI:DrawScreen"), (uint64_t) 2);
	c.Over();
	KT1_CHECK(!c.Hit("LuaUI", "Shutdown"));         // after game over: not counted
	KT1_CHECK_EQ(c.Calls(), (uint64_t) 3);
	c.Start(false);
	KT1_CHECK(!c.Open());                           // over is for good
}

KT1_CASE("LUAGUARD-WANTED", "a dev or test match never opens the window") {
	Counter c;
	c.Start(true);
	KT1_CHECK(!c.Open());
	KT1_CHECK(!c.Hit("LuaUI", "DrawScreen"));
	KT1_CHECK_EQ(c.Calls(), (uint64_t) 0);
	KT1_CHECK(c.Started());
	c.Reset();
	KT1_CHECK(!c.Started());
}

KT1_CASE("LUAGUARD-CLEAN", "the end verdict: zero calls and zero live states") {
	KT1_CHECK(Counter::Clean(0, 0));
	KT1_CHECK(!Counter::Clean(1, 0));
	KT1_CHECK(!Counter::Clean(0, 3));
}
