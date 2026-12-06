/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef SUPCOM_PATH_STATS_H
#define SUPCOM_PATH_STATS_H

struct lua_State;

// supcom (PTH-005-H): what the last CPathManager::Update did with the queued (synced) path requests: its frame, how many
// it planned, the wall time of that planning and how many it left queued. Measurement only: read by unsynced Lua, never by
// synced code, so the wall time cannot reach the simulation. And the per-frame request cap (PTH-005 v4 R8).
namespace SupComPathStats {
	void Record(int frame, int requests, float ms, int left);
	// PTH-005 v5 R8, R9: the most queued requests of one army (team) planned in one frame (0: no cap); the rest wait in
	// order. Default from the original's start spread (SupComPathStats.cpp); mod option path_request_cap (synced: part of
	// the game setup) overrides it, read once; a count, so every client plans the same requests.
	int PathRequestCap();
	void PushUnsyncedRead(lua_State* L);
}

#endif
