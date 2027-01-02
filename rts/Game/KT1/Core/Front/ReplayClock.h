/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The clock of a replay before its first step. A recording's messages carry the time since its match began to load, a resumed match's the
// time since the save's own start; the replay's clock starts at 0. Until the first step is sent it takes the time of the next message, so
// that nobody watches a still picture for the recorded loading, or for all that was played before the save. No engine include.

#ifndef KT1_CORE_FRONT_REPLAY_CLOCK_H
#define KT1_CORE_FRONT_REPLAY_CLOCK_H

#include <algorithm>

namespace KT1::Core::Front {

// step: the last step sent; start: the step the recording goes on from (-1: a match from its beginning); due: the next message's time
inline float ReplayClock(float clock, float due, int step, int start) { return step == start ? std::max(clock, due) : clock; }

}

#endif
