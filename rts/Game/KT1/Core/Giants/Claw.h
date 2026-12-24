/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Giants core: the reach, the pull and the crush of the tractor claw (port 13-028). Engine-free, in elmos.

#ifndef KT1_CORE_GIANTS_CLAW_H
#define KT1_CORE_GIANTS_CLAW_H

#include <algorithm>
#include <iterator>

#include "Game/KT1/Core/Common/Rate.h"

namespace KT1::Core::Giants {

constexpr float MAP_UNIT = 8;                   // REQ OUT-0001: elmos of a map unit
constexpr float CLAW_RANGE = 30 * MAP_UNIT;     // PARITY:units ual0401 weapons 2 and 3, MaxRadius
constexpr float CLAW_MIN = 2 * MAP_UNIT;        // PARITY:units ual0401 weapons 2 and 3, MinRadius

// PARITY:lua ADFTractorClaw SliderVelocity: map units a second (a slider in world units), by the target's tier
inline float ClawSpeed(int tier) {
	if (tier <= 1) return 16 * MAP_UNIT;
	return (tier == 2 ? 13 : 10) * MAP_UNIT;
}

// whether a unit at this squared distance is between the claw's two ranges
inline bool ClawReaches(float sqDistance, float lo, float hi) { return sqDistance >= lo * lo && sqDistance <= hi * hi; }

// how far a held unit moves in one frame: speed in elmos a second, never past the giant
inline float ClawStep(float speed, float distance, int fps) { return std::min(speed / fps, distance); }

// PARITY:units ual0401: the arms are its second and third weapons, and each holds a unit of its own
constexpr int CLAW_SLOTS[] = {1, 2};
// PARITY:units/UAL0401/UAL0401_Script.lua:30-44: a weapon of a clawed giant that is no arm lets go of what any arm holds
inline bool LetsGoOfHeld(bool held, bool clawed, int weapon) {
	return held && clawed && std::find(std::begin(CLAW_SLOTS), std::end(CLAW_SLOTS), weapon) == std::end(CLAW_SLOTS);
}
constexpr float CLAW_TICK_S = 0.1f;             // REQ OUT-0001: one of the original's ticks
inline int ClawSteps(int ticks) { return Rate::Every(ticks * CLAW_TICK_S); }
constexpr int CLAW_REST_TICKS = 5;              // PARITY:lua ADFTractorClaw OnInvalidTargetThread: an arm that fired at a unit it cannot take
// PARITY:units ual0401 TractorDamageInterval, 10 ticks between two hits. The script waits for one more than that, and the
// scheduler counts the tick of the call (faf-re CTaskThread.cpp: a yield of n resumes n - 1 ticks later)
constexpr int CLAW_HURT_TICKS = 10;
// the steps between two hits from a def's spc_tractor_damage_frames, which counts frames of 30 a second; 0: not given
inline int ClawHurtSteps(float dataFrames) { return dataFrames > 0 ? Rate::Of30(static_cast<int>(dataFrames)) : ClawSteps(CLAW_HURT_TICKS); }

enum class ClawGrab : int { Wait = 0, Refuse = 1, Take = 2 };

// What an empty arm does this frame. fired: its weapon just shot at a unit; may: it can take that unit. A refusal lets the
// target go and rests the arm, which then takes what its weapon picks next (by the weapon's own priorities).
inline ClawGrab ClawTry(bool fired, bool may, int frame, int& nextGrab) {
	if (!fired || frame < nextGrab) return ClawGrab::Wait;
	if (may) return ClawGrab::Take;
	nextGrab = frame + ClawSteps(CLAW_REST_TICKS);
	return ClawGrab::Refuse;
}

enum class ClawStage : int { Reach = 0, Pull = 1, Crush = 2 };   // on its way out; bringing the unit in; at the arm
enum class ClawAct : int { None = 0, Hurt = 1, Drop = 2 };

// One arm's hold on one unit. As the original: a unit is hurt only once it is at the arm, and no one picks it as a new
// target while it is pulled in.
struct ClawHold {
	ClawStage stage = ClawStage::Reach;
	float left = 0;   // elmos from the arm's muzzle
	int next = 0;     // frame of the next step of Reach and Crush

	void Start(int frame, float distance) { stage = ClawStage::Reach; left = distance; next = frame + ClawSteps(1); }
	bool Hidden() const { return stage == ClawStage::Pull; }     // not to be picked as a target
	bool Attached() const { return stage != ClawStage::Reach; }  // the arm moves it

	// One frame. floor: at this health and above it is hurt again, below it is dropped. every: frames between two hits.
	ClawAct Step(int frame, float speed, int fps, float health, float floor, int every) {
		if (stage == ClawStage::Reach) {
			if (frame >= next) stage = ClawStage::Pull;
			return ClawAct::None;
		}
		if (stage == ClawStage::Pull) {
			left -= ClawStep(speed, left, fps);
			if (left <= 0) { left = 0; stage = ClawStage::Crush; next = frame + ClawSteps(1); }
			return ClawAct::None;
		}
		if (frame < next) return ClawAct::None;
		if (health < floor) return ClawAct::Drop;
		next = frame + every;
		return ClawAct::Hurt;
	}
};

} // namespace KT1::Core::Giants

#endif
