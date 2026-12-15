/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy core: see Upkeep.h.

#include "Upkeep.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::Economy {

namespace {

constexpr float SCALE_STEPS = 100.0f;    // DESIGN: the field factor moves in whole per cents (game_eco.lua)
constexpr float NO_POWER = 1e-6f;        // DESIGN: a running sum this small is nothing
constexpr float HALF = 0.5f;             // DESIGN: round half up

} // namespace

// KT1 hot
bool BeginUpkeep(Upkeep& k, bool active, Step now, bool freeArmy, float adjacency, float settlesPerSecond, Amounts& perSettle) {
	if (!active || (k.restartAt != NO_STEP && now < k.restartAt)) {
		k.on = false;
		k.pay = false;
		return false;
	}
	k.restartAt = NO_STEP;
	k.pay = true;
	if (freeArmy) {
		k.on = true;
		k.hasShare = true;
		k.share = 1;
		return false;
	}
	perSettle = {k.perSecond.m / settlesPerSecond, k.perSecond.e * adjacency / settlesPerSecond};
	return true;
}

// KT1 hot
void EndUpkeep(Upkeep& k, float share, Step now, bool isField, Step restartSteps) {
	k.hasShare = true;
	k.share = share;
	if (!(share > 0)) {
		k.on = false;
		k.stalled = true;
		return;
	}
	if (k.stalled) {
		k.stalled = false;
		if (!isField && restartSteps > 0) k.restartAt = now + restartSteps;
	}
	k.on = k.restartAt == NO_STEP;
}

Amounts Booked(Amounts def, Amounts engineMake, Amounts adjacency, Amounts extra, bool off) {
	if (off) return {};
	return {(def.m + engineMake.m) * adjacency.m + extra.m, (def.e + engineMake.e) * adjacency.e + extra.e};
}

void PowerWindow::Settle(float share, Step now, int32_t window, Step wait) {
	window = std::max<int32_t>(1, window);
	if (fed.size() != static_cast<size_t>(window)) {   // the first settle, or the window changed: start full
		fed.assign(static_cast<size_t>(window), 1.0f);
		plain.assign(static_cast<size_t>(window), 1.0f);
		sum = static_cast<float>(window);
		plainSum = static_cast<float>(window);
		last = 1;
		at = 0;
		waitUntil = NO_STEP;
	}
	if (share > 0 && last <= 0) waitUntil = now + wait;   // power returns from zero: the field wait
	last = share;
	const float in = (waitUntil != NO_STEP && now < waitUntil) ? 0.0f : share;
	at = at % window + 1;
	const size_t slot = static_cast<size_t>(at - 1);
	sum = sum - fed[slot] + in;
	fed[slot] = in;
	plainSum = plainSum - plain[slot] + share;
	plain[slot] = share;
	if (at == window) {   // no drift
		float a = 0, b = 0;
		for (size_t j = 0; j < fed.size(); ++j) {
			a = a + fed[j];
			b = b + plain[j];
		}
		sum = a;
		plainSum = b;
	}
	fraction = std::max(0.0f, std::min(1.0f, sum / static_cast<float>(window)));
	scale = std::floor(std::sqrt(fraction) * SCALE_STEPS + HALF) / SCALE_STEPS;
	raw = std::max(0.0f, std::min(1.0f, plainSum / static_cast<float>(window)));
	if (plainSum <= NO_POWER) raw = 0;
}

bool FieldRange(float full, float fraction, bool hasHad, float had, float step, float& range) {
	const float want = full * std::sqrt(fraction);
	if (hasHad && !(want != had && (std::fabs(want - had) >= step || want == 0 || want == full))) return false;
	range = want;
	return true;
}

} // namespace KT1::Core::Economy
