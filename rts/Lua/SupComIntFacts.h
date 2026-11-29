/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// supcom: int_coverage's per-unit facts and vision-source stamping in the engine (game-build docs/engine/INTEL-FACTS-ENGINE-SPEC.md).
// SupComIntIndex.cpp includes this (it registers the calls next to the circle index); CregLoadSaveHandler.cpp for SaveState/LoadState.

#ifndef SUPCOM_INT_FACTS_H
#define SUPCOM_INT_FACTS_H

#include <iosfwd>

struct lua_State;

namespace SupComIntFacts {
	void PushSyncedCtrl(lua_State* L);
	/// save games (SaveGameFullState, CregLoadSaveHandler): the pass's config, per-def flags and per-unit sources. The saved Lua
	/// remembers that it called SupComIntFactsInit (int_coverage F.efKey), so a load must restore this state or every frame after it
	/// throws "SupComIntFactsInit first" and stops the synced GameFrame of every gadget after int_coverage.
	void SaveState(std::ostream& os);
	void LoadState(std::istream& is);
}

#endif
