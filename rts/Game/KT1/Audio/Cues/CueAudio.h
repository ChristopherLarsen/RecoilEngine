/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 audio: the unsynced half of the sound cues (LUA-FREE D10): takes each cue as the sim sends it (inside the step, as
// snd_events' SendToUnsynced did), holds back the ones the sound manager would drop at this camera height, and hands the
// rest to its LuaUI globals (SoundCue, SoundBuildLoop, SoundAlert). The manager still decides what the viewer hears.

#ifndef KT1_AUDIO_CUE_AUDIO_H
#define KT1_AUDIO_CUE_AUDIO_H

#include <functional>
#include <string>
#include <string_view>

#include "Game/KT1/Core/Cues/CueEvents.h"

namespace KT1::CueAudio {

// the native sound manager: takes the cues instead of the LuaUI globals
struct Manager {
	virtual ~Manager() = default;
	virtual void Cue(const Core::Cues::CueEvent& e) = 0;
	virtual void Loop(const Core::Cues::CueLoopEvent& e) = 0;
	virtual void Alert(const Core::Cues::CueAlertEvent& e) = 0;
};
void SetManager(Manager* manager);
void ClearManager(const Manager* manager);               // if it is the one set

void Install();                                          // game setup: forgets the gate
void Deliver(const Core::Cues::CueEvent& e);             // one cue, loop change or alert, to LuaUI at once
void Deliver(const Core::Cues::CueLoopEvent& e);
void Deliver(const Core::Cues::CueAlertEvent& e);
// elmos above the ground from which the manager drops every item of `cue`; 0 or less: never held back
void SetZoomCut(std::string_view cue, float height);
// every cue held back since the last call, with its number
void TakeKept(const std::function<void(const std::string&, unsigned)>& fn);

} // namespace KT1::CueAudio

#endif
