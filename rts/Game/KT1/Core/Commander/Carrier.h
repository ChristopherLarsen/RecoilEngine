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
	Fx::Vec3 ground;                            // where it lands
	float height = 0.0f;                        // above that
	float span = 0.0f;                          // its radius, elmos
	float thrust = 0.0f;                        // 0: off, 1: full
	float heat = 0.0f;                          // of the ground under its engines, 1 at touchdown, cooling
	Fx::Faction faction = Fx::Faction::Human;
};

// Idle while it falls evenly, full while it brakes, dying after touchdown; off while it stands; winding up, and full as it flies away.
// A pure function of the age, so a load or a replay burns as it would have.
inline float ThrustAt(const LongPlan& p, int32_t age, int32_t fps) {
	constexpr float IDLE = 0.3f, SPOOLED = 0.8f, LIGHT_S = 0.7f, DIE_S = 0.6f, RISE_S = 0.5f;   // DESIGN
	const auto steps = [fps](float s) { return std::max<int32_t>(1, static_cast<int32_t>(std::lround(s * static_cast<float>(fps)))); };
	if (age < p.start) return 0.0f;
	if (age < p.land) return IDLE + (1.0f - IDLE) * LongPlan::Part(age, p.brake, std::min(p.land, p.brake + steps(LIGHT_S)));
	if (age < p.shut) return 1.0f - LongPlan::Part(age, p.land, p.land + steps(DIE_S));
	const float wind = LongPlan::Part(age, p.shut, p.takeoff);
	return SPOOLED * wind * wind + (1.0f - SPOOLED) * LongPlan::Part(age, p.takeoff, p.takeoff + steps(RISE_S));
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
