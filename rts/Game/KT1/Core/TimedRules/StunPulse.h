/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 TimedRules core, port 13-094: a stun pulse that spreads outward in rings, one ring per step. Nearer rings stun
// longer; a unit stunned by a pulse is protected from further pulses until the weapon has reloaded. Engine-free.

#ifndef KT1_CORE_TIMEDRULES_STUNPULSE_H
#define KT1_CORE_TIMEDRULES_STUNPULSE_H

#include <cstdint>
#include <vector>

namespace KT1::Core::TimedRules {

struct StunPulseConfig {
	float radius = 22.0f;        // PLACEHOLDER: elmos the last ring reaches (no released value; 13-094 open)
	int steps = 5;               // PLACEHOLDER: rings, one per sim step
	float nearSeconds = 3.5f;    // PLACEHOLDER: stun of the first ring
	float farSeconds = 1.5f;     // PLACEHOLDER: stun of the last ring
	int32_t reloadFrames = 80;   // PLACEHOLDER: the weapon's reload; protection lasts this long after a stun
};

struct PulseTarget {
	float distance = 0;                // from the pulse's centre, elmos
	int32_t protectedUntil = -1;       // frame; a pulse stuns it only after this
};

struct PulseHit { int index; float seconds; };

// The ring a pulse reaches on its step (1..steps): (step-1, step] * radius/steps, the first ring from 0 inclusive.
inline bool InRing(const StunPulseConfig& c, int step, float distance)
{
	if (c.steps <= 0 || step < 1 || step > c.steps) return false;
	const float w = c.radius / static_cast<float>(c.steps);
	const float lo = w * static_cast<float>(step - 1), hi = w * static_cast<float>(step);
	return (step == 1 ? distance >= 0.0f : distance > lo) && distance <= hi;
}

// The stun of a ring: nearSeconds on the first, farSeconds on the last, linear between.
inline float RingSeconds(const StunPulseConfig& c, int step)
{
	if (c.steps <= 1) return c.nearSeconds;
	const float t = static_cast<float>(step - 1) / static_cast<float>(c.steps - 1);
	return c.nearSeconds + (c.farSeconds - c.nearSeconds) * t;
}

// One step of the pulse at frame `now`: the targets it stuns, each then protected until now + reloadFrames.
inline std::vector<PulseHit> StunPulseStep(const StunPulseConfig& c, int step, int32_t now, std::vector<PulseTarget>& targets)
{
	std::vector<PulseHit> hits;
	const float s = RingSeconds(c, step);
	for (int i = 0; i < static_cast<int>(targets.size()); ++i) {
		PulseTarget& t = targets[i];
		if (!InRing(c, step, t.distance) || now < t.protectedUntil) continue;
		t.protectedUntil = now + c.reloadFrames;
		hits.push_back({i, s});
	}
	return hits;
}

} // namespace KT1::Core::TimedRules

#endif
