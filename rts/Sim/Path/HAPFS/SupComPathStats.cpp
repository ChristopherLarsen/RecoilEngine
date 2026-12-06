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
	// 16, 5), so a frame plans at most 20 requests of one army: one tick's starts at the 10 Hz sim (owner 2026-11-24), three
	// ticks' worth a second at 30 Hz. 500 requests then take 25 frames (PTH-005-H: all served within 100) and a frame plans
	// well under 1 ms (500 in one frame took 7.8 to 9.3 ms, L15199; R8: 25 % of a tick). Not 200 a second (7 a frame at
	// 30 Hz): that split a 10-unit order over two frames and PTH-002-E's corridor stop grew from 50 to 163 frames (L15226).
	constexpr int DEFAULT_CAP = 20;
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
