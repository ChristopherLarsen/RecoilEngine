/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/SimHost: engine-owned synced state that every step feeds to the sync checksum (SyncState::Close), so a
// divergence in it is a desync in that frame even when no unit has moved yet (recheck 01-005).
//   HashRng      the synced generator: its state word and its stream (sequence) word
// Engine-free: the host passes plain numbers.

#ifndef KT1_CORE_SIMHOST_ENGINE_SYNC_H
#define KT1_CORE_SIMHOST_ENGINE_SYNC_H

#include <cstdint>

#include "StateHash.h"

namespace KT1::Core::SimHost {

template<class Word> inline void HashRng(StateHash& h, Word state, Word sequence) {
	h.Add(state);
	h.Add(sequence);
}

} // namespace KT1::Core::SimHost

#endif
