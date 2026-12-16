/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/LuaGate/LuaGateRule.h, engine-free. The game's tools/release/tests/test_dev_run.py gives the same cases to dev_run.lua.

#include "../KT1Test.h"

#include "Game/KT1/Core/LuaGate/LuaGateRule.h"

using namespace KT1::Core::LuaGate;

namespace {
Lists Sample() {
	Lists l;
	l.player = {"fog", "unit_cap", "rng_seed", "kt1_run_end", "luaui_lite", "m0_autotest"};  // m0_autotest is a run key (game/kt1_dev_run.json)
	l.knobs = {"^m0_scenario", "_test$", "probe"};
	return l;
}
const std::map<std::string, std::string> DEFAULTS = {{"m0_scenario", ""}, {"kt1_hudchat_test", "0"}, {"kt1_fog_probe", "0"}, {"kt1_wrecks", "1"}};
}

KT1_CASE("LUAGATE-PLAYER", "front-end rows, run keys and catalog defaults are a player's game") {
	const auto v = Classify({{"fog", "explored"}, {"rng_seed", "7"}, {"dev_mode", "0"}, {"m0_autotest", "0"}, {"kt1_hudchat_test", "false"},
		{"kt1_wrecks", "0"}}, DEFAULTS, Sample(), false);
	KT1_CHECK(!v.dev);
	KT1_CHECK_EQ(v.why, std::string("player"));
}

KT1_CASE("LUAGATE-DEV", "a dev option, a knob off its default or a key outside the catalog is a dev run") {
	KT1_CHECK(!Classify({{"opt_dev_mode", "0"}}, DEFAULTS, Sample(), false).dev);
	KT1_CHECK(Classify({{"opt_dev_mode", "1"}}, DEFAULTS, Sample(), false).dev);
	KT1_CHECK(Classify({{"opt_dev_mode", "unexpected"}}, DEFAULTS, Sample(), false).dev);
	KT1_CHECK_EQ(Classify({{"dev_mode", "1"}}, DEFAULTS, Sample(), false).why, std::string("dev_mode"));
	KT1_CHECK_EQ(Classify({{"m0_autotest", "1"}}, DEFAULTS, Sample(), false).why, std::string("m0_autotest"));
	KT1_CHECK_EQ(Classify({{"fx_sandbox", "true"}}, DEFAULTS, Sample(), false).why, std::string("fx_sandbox"));
	KT1_CHECK(Classify({{"kt1_hudchat_test", "1"}}, DEFAULTS, Sample(), false).dev);
	KT1_CHECK(Classify({{"m0_scenario", "combat"}}, DEFAULTS, Sample(), false).dev);
	KT1_CHECK(Classify({{"kt1_fog_probe", "1"}}, DEFAULTS, Sample(), false).dev);
	KT1_CHECK(Classify({{"gadgets_off", "x"}}, DEFAULTS, Sample(), false).dev);
	KT1_CHECK(!Classify({{"gadgets_off", ""}}, DEFAULTS, Sample(), false).dev);
	KT1_CHECK_EQ(Classify({}, DEFAULTS, Sample(), true).why, std::string("shell"));
}

KT1_CASE("LUAGATE-NORM", "numbers and booleans compare as dev_run.lua's Norm writes them") {
	KT1_CHECK_EQ(Norm("1.0"), std::string("1"));
	KT1_CHECK_EQ(Norm("true"), std::string("1"));
	KT1_CHECK_EQ(Norm("0.50"), std::string("0.5"));
	KT1_CHECK_EQ(Norm("abc"), std::string("abc"));
}
