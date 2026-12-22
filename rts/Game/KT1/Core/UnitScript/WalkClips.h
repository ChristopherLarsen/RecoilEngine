/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: a unit (of any locomotion) that plays its model's own Walk, TurnLeft and TurnRight clips (customParams walk_clips) in place
// of the generic leg cycle.

#ifndef KT1_CORE_UNIT_SCRIPT_WALK_CLIPS_H
#define KT1_CORE_UNIT_SCRIPT_WALK_CLIPS_H

#include <cmath>

#include "Game/KT1/Core/UnitAnim/ClipPlayer.h"

namespace KT1::Core::UnitScript::WalkClips {

using UnitAnim::ClipPlayer::Clip;
using UnitAnim::ClipPlayer::Track;
enum Which { WALK, TURN_LEFT, TURN_RIGHT, COUNT, REST = COUNT };
constexpr const char* NAMES[COUNT] = {"Walk", "TurnLeft", "TurnRight"};

// all three or none: a model or a file short of one keeps the generic cycle
struct Set {
	Clip clips[COUNT];
	float rate = 0;                                     // the original's Display.AnimationWalkRate; 0: none named
	// The original plays the walk at rate x speed / MaxSpeed clip seconds a second, which is one clip loop for this far gone.
	float Stride(float vmax) const { return vmax * clips[WALK].seconds / rate; }
	// Turning on the spot the original plays at a quarter of the rate; with no rate the turn clips run in real time.
	float TurnPace() const { return rate > 0 ? 0.25f * rate : 1.0f; }
	bool Active() const {
		for (const Clip& c : clips)
			if (c.seconds <= 0 || c.tracks.empty()) return false;
		return true;
	}
};

// turnRate: radians a second, the heading rising to the left
inline Which Pick(bool moving, bool turning, float turnRate) {
	if (moving) return WALK;
	if (!turning) return REST;
	return turnRate > 0 ? TURN_LEFT : TURN_RIGHT;
}

// the walk follows the distance walked (phase 0..1, one clip a stride); a turn on the spot the clock, at the set's pace
inline float TimeIn(const Clip& clip, Which which, float phase, float clock, float turnPace = 1.0f) {
	return which == WALK ? phase * clip.seconds : std::fmod(clock * turnPace, clip.seconds);
}

} // namespace KT1::Core::UnitScript::WalkClips

#endif
