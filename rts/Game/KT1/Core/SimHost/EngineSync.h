/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/SimHost: engine-owned synced state that every step feeds to the sync checksum (SyncState::Close), so a
// divergence in it is a desync in that frame even when no unit has moved yet (recheck 01-005).
//   HashRng      the synced generator: its state word and its stream (sequence) word
//   HashEconomy  one team's resource packs, every field of every pack, in the caller's fixed order
//   SyncStateLine  the "[SYNCSTATE] f=<frame> <column>=<hex> ..." log line the game's tools/net/sync_columns.py parses
// Engine-free: the host passes plain numbers and packs (anything iterable over float).

#ifndef KT1_CORE_SIMHOST_ENGINE_SYNC_H
#define KT1_CORE_SIMHOST_ENGINE_SYNC_H

#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <string>

#include "StateHash.h"

namespace KT1::Core::SimHost {

template<class Word> inline void HashRng(StateHash& h, Word state, Word sequence) {
	h.Add(state);
	h.Add(sequence);
}

template<class Pack> inline void HashEconomy(StateHash& h, int32_t team, std::initializer_list<const Pack*> packs) {
	h.Add(team);
	for (const Pack* p : packs) {
		for (const float v : *p) h.Add(v);
	}
}

// Start with SyncStateLineBegin(frame), append each column with SyncStateLineAdd, in ForEachHash order.
inline std::string SyncStateLineBegin(int frame) { return "[SYNCSTATE] f=" + std::to_string(frame); }
inline void SyncStateLineAdd(std::string& line, const std::string& column, uint32_t hash) {
	char hex[9];
	std::snprintf(hex, sizeof(hex), "%08x", unsigned(hash));
	line += ' ';
	line += column;
	line += '=';
	line += hex;
}

} // namespace KT1::Core::SimHost

#endif
