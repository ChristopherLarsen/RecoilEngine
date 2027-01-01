/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The long arrival's ship as the renderer needs it: how hard its engines burn now. Published each step by the rule Commander, never saved.
// Engine-free.

#ifndef KT1_CORE_COMMANDER_CARRIER_H
#define KT1_CORE_COMMANDER_CARRIER_H

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "Game/KT1/Core/Commander/CommanderState.h"
#include "Game/KT1/Core/FxEvents/FxTypes.h"

namespace KT1::Core::Commander {

struct Carrier {
	int32_t unit = -1;
	Fx::Vec3 ground;                            // under it
	float height = 0.0f;                        // above that
	float span = 0.0f;                          // its radius, elmos
	float thrust = 0.0f;                        // 0: off, 1: full
	float dust = 0.0f;                          // raised from the ground: 1 at touchdown, more at lift-off (BLOOM), 0 up in the air
	float heat = 0.0f;                          // of the ground under its engines, 1 at touchdown, cooling
	Fx::Faction faction = Fx::Faction::Human;
};

// Burning while it flies in, full while it brakes, down to idle after touchdown and never out; winding up, and full as it flies away.
// A pure function of the age, so a load or a replay burns as it would have.
constexpr float ENGINE_IDLE = 0.35f;   // DESIGN: of full thrust, on the ground
inline float Soft(float u) { return u * u * (3.0f - 2.0f * u); }
inline float ThrustAt(const LongPlan& p, int32_t age, int32_t) {
	constexpr float FLYING = 0.45f;   // DESIGN
	if (age < p.start) return 0.0f;
	if (age < p.land) return FLYING + (1.0f - FLYING) * Soft(LongPlan::Part(age, p.brake, (p.brake + p.land) / 2));
	if (age < p.spool) return 1.0f - (1.0f - ENGINE_IDLE) * Soft(LongPlan::Part(age, p.land, p.idle));
	return ENGINE_IDLE + (1.0f - ENGINE_IDLE) * Soft(LongPlan::Part(age, p.spool, p.takeoff));
}

// The dust it raises (owner): more and more as it comes near the ground, half of that while it idles, a great bloom at lift-off that
// tapers off as it climbs, then none.
constexpr float BLOOM = 2.4f;   // DESIGN: of the dust at touchdown
inline float DustAt(const LongPlan& p, int32_t age, float height) {
	constexpr float REACH = 300.0f, HALF = 0.5f;   // DESIGN: elmos up; owner: cut by half
	const float near = std::clamp(1.0f - height / REACH, 0.0f, 1.0f);
	if (age < p.start) return 0.0f;
	if (age < p.land) return near * near;
	if (age < p.spool) return 1.0f - (1.0f - HALF) * Soft(LongPlan::Part(age, p.land, p.idle));
	if (age < p.takeoff) return HALF + (BLOOM - HALF) * Soft(LongPlan::Part(age, p.spool, p.takeoff));
	return BLOOM * near * near;
}

inline float HeatAt(const LongPlan& p, int32_t age, int32_t fps) {
	constexpr float COOL_S = 2.2f;   // DESIGN
	return age < p.land ? 0.0f : std::exp(-static_cast<float>(age - p.land) / (COOL_S * static_cast<float>(fps)));
}

// how hard the exhaust blows on the ground: nothing from REACH up
inline float WashOf(const Carrier& c) {
	constexpr float REACH = 190.0f;   // DESIGN: elmos
	return c.thrust * std::clamp(1.0f - c.height / REACH, 0.0f, 1.0f);
}

} // namespace KT1::Core::Commander

#endif
