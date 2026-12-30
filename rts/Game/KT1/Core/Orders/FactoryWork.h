/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
// PARITY:FAC-PROD-1/2 factory work rules, engine-free.
// FAC-PROD-1: in the original an upgrade is a command in the factory queue, so the factory does one thing at a time;
// a unit half built when the upgrade runs gets no build power until the upgrade is over.
// FAC-PROD-2: a factory captured by an enemy keeps only the unit it was building: the new owner gets one build of it
// with its progress, and the factory is left paused. The rest of the queue is lost. A factory mid-upgrade carries
// nothing. A gift to an ally keeps everything (the engine already keeps it).

#include <algorithm>
#include <cstdint>

namespace KT1::Core::Orders {

inline bool FeedsBuildee(bool upgrading) { return !upgrading; }

struct CaptureCarry {
	bool rebuild = false;   // queue one build of the half-built unit, with its progress
	bool pause = false;     // leave the factory paused
};

inline CaptureCarry OnFactoryCapture(bool hostile, bool building, bool upgrading) {
	CaptureCarry c;
	if (!hostile || upgrading) return c;
	c.rebuild = building;
	c.pause = building;
	return c;
}

// the kept progress belongs to the kept order: another build that starts first, or after that order was cancelled, gets none of it
inline bool TakesCarry(float progress, uint32_t keptOrder, uint32_t startedOrder) {
	return progress > 0.0f && keptOrder == startedOrder;
}

// a nanoframe restarted with carried progress keeps at least that share of its health
inline float CarriedHealth(float health, float maxHealth, float progress) {
	return std::max(health, maxHealth * std::clamp(progress, 0.0f, 1.0f));
}

}
