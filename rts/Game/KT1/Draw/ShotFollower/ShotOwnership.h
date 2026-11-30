/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ShotFollower's draw-frame ownership. Frame zero precedes the first world draw.

#ifndef KT1_SHOT_OWNERSHIP_H
#define KT1_SHOT_OWNERSHIP_H

#include <cstdint>

namespace KT1::ShotFollower {

struct DrawOwnership {
	uint32_t settledFrame = 0;
	uint32_t worldFrame = 0;
	uint32_t drawnFrame = 0;
	int32_t plannedStep = -1;

	bool BeginPlan(int32_t step) {
		if (plannedStep == step) return false;
		plannedStep = step;
		return true;
	}
	bool Settled(uint32_t frame) const { return frame != 0 && settledFrame == frame; }
	bool Ready(uint32_t frame, bool live, bool fxEvents, bool prepared, int mappedWeapons) const {
		return Settled(frame) && live && fxEvents && prepared && mappedWeapons > 0;
	}
	bool InWorld(uint32_t frame) const { return frame != 0 && worldFrame == frame; }
	bool DidDraw(uint32_t frame) const { return frame != 0 && drawnFrame == frame; }
	bool HasUndrawnPlan() const { return settledFrame != 0 && !DidDraw(settledFrame); }
};

} // namespace KT1::ShotFollower

#endif
