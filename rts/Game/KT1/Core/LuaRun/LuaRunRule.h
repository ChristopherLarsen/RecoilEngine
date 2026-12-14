/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Zero Lua in a running game: may this match have Lua (game-build docs/engine/ZERO-LUA-ENGINE-PLAN.md section 3, leaf ZL-2)?
// Engine-free. One answer per match: "test" when the run asks for Lua as a test (config KT1LuaTest, Host/LuaRun.cpp), else
// "dev" when the lua gate says dev run (Core/LuaGate/LuaGateRule.h, the rule of the game's LuaRules/kt1/dev_run.lua), else
// "off": a player's match, where no Lua is wanted. Nothing is skipped on the answer yet (ZL-9 does that); the guard
// (Core/LuaGuard) counts only in an "off" match.

#ifndef KT1_CORE_LUARUN_LUARUNRULE_H
#define KT1_CORE_LUARUN_LUARUNRULE_H

namespace KT1::Core::LuaRun {

enum class Mode { Off, Dev, Test };

inline Mode Decide(bool gateDev, bool test) {
	if (test) return Mode::Test;
	return gateDev ? Mode::Dev : Mode::Off;
}

inline bool Wanted(Mode m) { return m != Mode::Off; }

inline const char* Name(Mode m) {
	switch (m) {
		case Mode::Off: return "off";
		case Mode::Dev: return "dev";
		case Mode::Test: return "test";
	}
	return "?";
}

} // namespace KT1::Core::LuaRun

#endif
