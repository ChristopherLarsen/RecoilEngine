/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "SupComPathStats.h"

#include "Game/GameSetup.h"
#include "Lua/LuaUtils.h"

#include <cstdlib>
#include <string>

namespace {
	// DESIGN (PTH-005 v4 R8, path.tick_budget_max 25 % of a tick on the test machine): requests planned per frame
	constexpr int DEFAULT_CAP = 0;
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
