/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 frame rate log (setting KT1FrameLog, on for players): one line when the rate stays below 50 for over a second, with what
// took the time. In the infolog as "[FRAMELOG]", and in framerate-log.txt in the data folder, which outlives the next start.
// It reads and never changes the match. A picture costs a few clock reads. Main thread only.

#ifndef KT1_PROF_FRAME_LOG_H
#define KT1_PROF_FRAME_LOG_H

#include "Game/KT1/Core/FrameLog/SlowSpell.h"

namespace KT1::FrameLog {

void Begin();                                // CGame::Load
void End();                                  // ~CGame
void Picture();                              // CGame::Draw, first
void Lap(Core::FrameLog::Part part);         // the time since the last lap went to this part
void Drawn();                                // CGame::Draw, last: a picture was made
void Step(float ms);                         // a step's time (PictureClock)
void Idle(float ms);                         // a frame cap's wait (PictureClock)

} // namespace KT1::FrameLog

#endif
