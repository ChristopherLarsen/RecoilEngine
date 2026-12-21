/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 audio: the unsynced half of the sound cues (LUA-FREE D10): takes each cue as the sim sends it (inside the step, as
// snd_events' SendToUnsynced did), holds back the ones the sound manager would drop at this camera height, and hands the
// rest to the native sound manager (ZL-3: no LuaUI fallback). The manager still decides what the viewer hears.

#ifndef KT1_AUDIO_CUE_AUDIO_H
#define KT1_AUDIO_CUE_AUDIO_H

#include <functional>
#include <string>
#include <string_view>

#include "Game/KT1/Core/Cues/CueEvents.h"
#include "Game/KT1/Core/Cues/CueState.h"

namespace KT1::CueAudio {

// the native sound manager: the only receiver of the cues
struct Manager {
	virtual ~Manager() = default;
	virtual void Cue(const Core::Cues::CueEvent& e) = 0;
	virtual void Loop(const Core::Cues::CueLoopEvent& e) = 0;
	virtual void Alert(const Core::Cues::CueAlertEvent& e) = 0;
	// DS-000184: a loop already on when the manager came: it sounds on, without its start one-shot
	virtual void Resume(const Core::Cues::LoopOn& loop) = 0;
};
// the new manager is given every loop that is on (SetLoops), so it must hold none yet. The interface starts after a load
// has restored the units and their definitions.
void SetManager(Manager* manager);
// the rule's answer to "which loops are on"; empty: none. It runs only from SetManager.
void SetLoops(std::function<void(Manager&)> loops);
void ClearManager(const Manager* manager);               // if it is the one set

void Install();                                          // game setup: forgets the gate
void Deliver(const Core::Cues::CueEvent& e);             // one cue, loop change or alert, to the manager at once
void Deliver(const Core::Cues::CueLoopEvent& e);
void Deliver(const Core::Cues::CueAlertEvent& e);
// elmos above the ground from which the manager drops every item of `cue`; 0 or less: never held back
void SetZoomCut(std::string_view cue, float height);
// every cue held back since the last call, with its number
void TakeKept(const std::function<void(const std::string&, unsigned)>& fn);

} // namespace KT1::CueAudio

#endif
