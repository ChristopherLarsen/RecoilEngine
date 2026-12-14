/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "LuaRun.h"
#include "LuaGate.h"

#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"

#include <string>

CONFIG(bool, KT1LuaTest).defaultValue(false).description("KT1: this match is a Lua test run ([LUARUN] test); set by test setups.");

namespace KT1::LuaRun {
namespace {
bool decided = false;
Core::LuaRun::Mode mode = Core::LuaRun::Mode::Dev;
}

void Begin() {
	if (decided) return;
	const LuaGate::Answer gate = LuaGate::Decide();
	const bool test = configHandler->GetBool("KT1LuaTest");
	mode = Core::LuaRun::Decide(gate.dev, test);
	decided = true;
	const std::string why = test ? std::string("KT1LuaTest") : gate.why;
	LOG("[LUARUN] %s (%s)", Core::LuaRun::Name(mode), why.c_str());
}

bool Wanted() { return !decided || Core::LuaRun::Wanted(mode); }
Core::LuaRun::Mode Mode() { return mode; }
void Reset() { decided = false; mode = Core::LuaRun::Mode::Dev; }

} // namespace KT1::LuaRun
