/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 freeze recorder: every picture over 100 ms and every spell below 30 pictures a second, with what the time went into, in
// freezes/freezes-<date>-<time>.jsonl of the data folder, one file a match. Read it with game-build tools/launch/freezes.py.
// Fed by the frame rate log (Prof/FrameLog.cpp), so it needs KT1FrameLog too. The hooks are in FreezeHooks.h. Main thread only,
// but for Begin.

#ifndef KT1_PROF_FREEZE_RECORDER_H
#define KT1_PROF_FREEZE_RECORDER_H

#include "Game/KT1/Core/FrameLog/SlowSpell.h"
#include "System/Misc/SpringTime.h"

#include <array>

namespace KT1::Freeze {

void Begin();                                // a match is loaded; the loading thread
void End();                                  // it is over: the file is closed
void First(spring_time now);                 // a picture begins, the one before does not count
void Picture(spring_time from, spring_time now, const std::array<float, Core::FrameLog::PARTS>& part, float card);   // one ended, the next begins
void Quiet();                                // loading, or a hidden window

} // namespace KT1::Freeze

#endif
