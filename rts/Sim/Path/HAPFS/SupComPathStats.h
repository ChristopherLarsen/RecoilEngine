/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef SUPCOM_PATH_STATS_H
#define SUPCOM_PATH_STATS_H

struct lua_State;

// supcom (PTH-005-H): what the last CPathManager::Update did with the queued (synced) path requests: its frame, how many
// it planned, the wall time of that planning and how many it left queued. Measurement only: read by unsynced Lua, never by
// synced code, so the wall time cannot reach the simulation.
namespace SupComPathStats {
	void Record(int frame, int requests, float ms, int left);
	void PushUnsyncedRead(lua_State* L);
}

#endif
