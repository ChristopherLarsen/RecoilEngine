/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Zero Lua in a running game (game-build game/docs/decisions/zero-lua-ingame.md, docs/engine/ZERO-LUA-ENGINE-PLAN.md): the engine's
// own answer to "player's game or dev run" (Core/LuaGate/LuaGateRule.h, lists from the game's kt1_dev_run.json and catalog
// kt1_mod_options.json), and the game's switch "kt1_hud_native" in kt1_dev_run.json (default off; ZERO-LUA-ENGINE-PLAN.md ZL-2, the switch of its section 0).
// Switch off (default): nothing changes; the answer is only logged. Switch on in a player's game: LuaUI starts the engine's HUD
// with no Lua chunk and loads no LuaUI/dev_main.lua or hud_native_data.lua (Lua/LuaUI.cpp, UI/HudHost/Handler.cpp). The Lua
// states themselves are still created: that waits for the plan's checks.

#ifndef KT1_HOST_LUAGATE_H
#define KT1_HOST_LUAGATE_H

#include <string>

namespace KT1::LuaGate {

struct Answer {
	bool dev = true;          // a dev run (menu shell, dev option, no catalog): Lua as before
	bool hudNative = false;     // the game's switch is on and this is a player's game
	std::string why;
};

Answer Decide();              // reads the files and the mod options on each call
void Log();                   // "[KT1] lua gate: player|dev (<why>), kt1_hud_native on|off" once per game load (Game::LoadLua)

} // namespace KT1::LuaGate

#endif
