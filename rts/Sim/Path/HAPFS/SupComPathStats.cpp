/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "SupComPathStats.h"

#include "Game/GameSetup.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Lua/LuaUtils.h"

#include <cstdlib>
#include <string>

namespace {
	// DESIGN from PARITY G0-PTHBURST [burst] (PTH-005 v5 R9, reference only): the original starts one army's order burst at
	// about 20 units a 0.1 s tick (500 units: half started at tick 16, 95 % at tick 30, the first at tick 5; 200 units: 10,
	// 16, 5), so a frame plans at most 200 requests a second of one army: 7 a frame at 30 Hz, 20 at 10 Hz. 500 requests then
	// take 72 frames (PTH-005-H: all served within 100 ticks) and a frame plans a few ms at most (R8: 25 % of a tick).
	constexpr int REF_STARTS_PER_SECOND = 200;
	constexpr int DEFAULT_CAP = (REF_STARTS_PER_SECOND + GAME_SPEED / 2) / GAME_SPEED;
	struct Stats { int frame = -1; int requests = 0; float ms = 0.0f; int left = 0; };
	Stats last;

	/***
	 * @function Spring.SupComPathRequestStats
	 * @return integer frame the frame of the last path-manager update
	 * @return integer requests the queued path requests it planned
	 * @return number ms the wall time of that planning (milliseconds)
	 * @return integer left the requests still queued after it
	 */
	int PathRequestStats(lua_State* L)
	{
		lua_pushinteger(L, last.frame);
		lua_pushinteger(L, last.requests);
		lua_pushnumber(L, last.ms);
		lua_pushinteger(L, last.left);
		return 4;
	}
}

void SupComPathStats::Record(int frame, int requests, float ms, int left)
{
	last.frame = frame;
	last.requests = requests;
	last.ms = ms;
	last.left = left;
}

void SupComPathStats::PushUnsyncedRead(lua_State* L)
{
	LuaPushRawNamedCFunc(L, "SupComPathRequestStats", PathRequestStats);
}

int SupComPathStats::PathRequestCap()
{
	static int cap = -1;
	if (cap < 0) {
		cap = DEFAULT_CAP;
		const auto& mo = CGameSetup::GetModOptions();
		const auto it = mo.find("path_request_cap");
		if (it != mo.end()) {
			char* end = nullptr;
			const long v = std::strtol(it->second.c_str(), &end, 10);
			if (end != it->second.c_str() && v >= 0)
				cap = int(v);
		}
	}
	return cap;
}
