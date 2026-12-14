/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Zero Lua in a running game, leaf ZL-1 (game-build docs/engine/ZERO-LUA-ENGINE-PLAN.md): counts every Lua callin
// (CLuaHandle::RunCallInTraceback: all handles, LuaMenu, KT1CallGlobal, Cob2Lua) and every LuaParser::Execute between match
// start and game over, only when the match wants no Lua (Host/LuaRun.h). First hit per site logs
// "[LUAGUARD] call <handle>:<callin>"; match end logs one "[LUAGUARD] site <key> <n>" per site, then
// "[LUAGUARD] calls=<n> states=<live lua_State count>" (checked by the game's tools/release/nolua_run.py --guard).
// Counting only: nothing is refused. RmlUi event listeners that bypass callins are not seen (plan, risks).

#ifndef KT1_HOST_LUAGUARD_H
#define KT1_HOST_LUAGUARD_H

namespace KT1::LuaGuard {

void MatchStart(bool luaWanted);               // CGame::StartPlaying
void Call(const char* handle, const char* callin);  // a callin ran (cheap when the window is shut)
void Parse(const char* file);                  // LuaParser::Execute
void MatchEnd();                               // CGame::GameEnd, and Game::KillLua if not logged yet: the summary, once
void Reset();                                  // ~CGame

} // namespace KT1::LuaGuard

#endif
