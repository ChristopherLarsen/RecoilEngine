/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Zero Lua in a running game, the guard (game-build docs/engine/ZERO-LUA-ENGINE-PLAN.md section 4, leaf ZL-1). Engine-free.
// Counts calls into Lua between the match start (frame 0) and game over, only in a match whose LuaRun answer is "off"
// (Core/LuaRun/LuaRunRule.h). A site is "<handle>:<callin>" (e.g. "LuaUI:DrawScreen", "LuaParser:gamedata/x.lua").
// The adapter (Host/LuaGuard.cpp) feeds it and writes the log lines; a player's run must end with calls=0 states=0.

#ifndef KT1_CORE_LUAGUARD_LUAGUARDCORE_H
#define KT1_CORE_LUAGUARD_LUAGUARDCORE_H

#include <cstdint>
#include <map>
#include <string>
#include <string_view>

namespace KT1::Core::LuaGuard {

class Counter {
public:
	// a new match: nothing counted, the window shut
	void Reset() { *this = Counter(); }
	// frame 0. luaWanted: the LuaRun answer is dev or test; then the window never opens
	void Start(bool luaWanted) { started = true; open = !luaWanted && !over; }
	// game over (or the game is left): the window shuts for good
	void Over() { over = true; open = false; }
	bool Open() const { return open; }
	bool Started() const { return started; }

	// one call into Lua. Returns true when this is the first counted call of the site (the adapter logs it once).
	bool Hit(std::string_view handle, std::string_view callin) {
		if (!open) return false;
		++calls;
		std::string key;
		key.reserve(handle.size() + callin.size() + 1);
		key.append(handle).append(1, ':').append(callin);
		return (++sites[key] == 1);
	}

	uint64_t Calls() const { return calls; }
	const std::map<std::string, uint64_t>& Sites() const { return sites; }

	// the end line's verdict: no counted call and no live Lua state
	static bool Clean(uint64_t calls, uint64_t states) { return calls == 0 && states == 0; }

private:
	bool started = false;
	bool over = false;
	bool open = false;
	uint64_t calls = 0;
	std::map<std::string, uint64_t> sites;   // the baseline per site (ZL-1)
};

} // namespace KT1::Core::LuaGuard

#endif
