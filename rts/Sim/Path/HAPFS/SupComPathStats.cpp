/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "SupComPathStats.h"

#include "Game/GameSetup.h"
#include "Game/KT1/Core/Move/PathQueue.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Lua/LuaUtils.h"

#include <string>

namespace {
	// DESIGN from PARITY G0-PTHBURST release 2 (the numbers of release 1, which stood here, were withdrawn): in the original the first
	// unit starts at tick 5, half of 200 at 6 and the last at 10; of 500 half at 8, the last at 13. A step of 30 a second plans at most
	// 20 requests of one army, 600 a second at any rate (CapPerStep); so does the mod option. 500 requests then take 25 frames (PTH-005-H: all served within 100) and a frame plans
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
	const auto& options = CGameSetup::GetModOptions();
	const auto it = options.find("path_request_cap");
	const int cap = it == options.end() ? DEFAULT_CAP : KT1::Core::PathQueue::ParseCap(it->second, DEFAULT_CAP);
	return KT1::Core::PathQueue::CapPerStep(cap, GAME_SPEED);
}
