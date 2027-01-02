/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Whether this match's recording is certain to be lost: its file could not be made, or the disk has no room for it. It is written when
// the player leaves the match, so the score page can only say what is certain before that. No engine include.

#ifndef KT1_CORE_FRONT_REPLAY_LOST_H
#define KT1_CORE_FRONT_REPLAY_LOST_H

#include <cstdint>

namespace KT1::Core::Front {

// bytes: the recording in memory; room: free bytes on its disk
inline bool ReplayLost(bool opened, uint64_t bytes, uint64_t room) {
	constexpr uint64_t SHRINKS = 8;        // DESIGN: recordings of 58 KB to 3 MB take a 3.1th to a 3.6th on the disk, so what is below an eighth never fits
	return !opened || room < bytes / SHRINKS;
}

}

#endif
