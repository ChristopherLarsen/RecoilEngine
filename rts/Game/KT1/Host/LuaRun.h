/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Zero Lua in a running game, leaf ZL-2 (game-build docs/engine/ZERO-LUA-ENGINE-PLAN.md): one answer per match to "may this
// match have Lua": off (a player's match), dev (the lua gate, Host/LuaGate.h) or test (config KT1LuaTest=1, set by a test
// setup or --lua-test runs). Decided once at Game::LoadLua and logged "[LUARUN] off|dev|test (<why>)". Nothing is skipped
// on it yet (ZL-9); the guard (Host/LuaGuard.h) counts only in an "off" match.

#ifndef KT1_HOST_LUARUN_H
#define KT1_HOST_LUARUN_H

#include "Game/KT1/Core/LuaRun/LuaRunRule.h"

namespace KT1::LuaRun {

void Begin();                  // decide and log once per match (Game::LoadLua); later calls keep the answer
bool Wanted();                 // true unless the answer is off; before Begin: true (Lua as before)
Core::LuaRun::Mode Mode();
void Reset();                  // the game is gone (~CGame)

} // namespace KT1::LuaRun

#endif
