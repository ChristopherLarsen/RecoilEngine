/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// Only the walking destroyer and the treaded heavy leave the water this way.

#ifndef KT1_UNIT_FX_SHORE_EXIT_H
#define KT1_UNIT_FX_SHORE_EXIT_H

#include <algorithm>
#include <cstdint>
#include <string_view>

#include "Game/KT1/Core/FxEvents/FxSamples.h"

namespace KT1::UnitFx {

inline std::string_view ShoreFrom(const Core::Fx::UnitDefFx& def) {
	using Core::Fx::Locomotion;
	if (def.loco == Locomotion::Legs && std::string_view(def.name) == "t2_nav_dest_x") return "water";
	if (def.loco == Locomotion::Treads && std::string_view(def.name) == "t4_land_mega_a") return "seabed";
	return {};
}

inline bool ShoreReady(const Core::Fx::UnitFxSample& s) {
	return s.build >= 1.0f && (s.flags & (Core::Fx::UnitFlag::Carried | Core::Fx::UnitFlag::BeingBuilt)) == 0;
}

// The previous committed sample must belong to the same lifetime. A terrain
// edit under a parked unit is not a crossing, nor is a jump across the beach.
inline bool ShoreTravel(const Core::Fx::UnitFxSample* prev, const Core::Fx::UnitFxSample& now) {
	if (prev == nullptr || !ShoreReady(*prev) || !ShoreReady(now)) return false;
	const float x = now.pos.x - prev->pos.x, z = now.pos.z - prev->pos.z;
	const auto speed2 = [](const auto& v) { return v.x * v.x + v.z * v.z; };
	return x * x + z * z > 0.0f && x * x + z * z <= 4.0f * std::max(speed2(prev->vel), speed2(now.vel)); // DESIGN: twice one step
}

struct ShoreSample {
	int32_t wetTeam = -1, landedTeam = -1;
	bool participant = false;
};

inline ShoreSample ShoreOf(std::string_view from, std::string_view layer, int32_t team,
		const Core::Fx::UnitFxSample* previous, const Core::Fx::UnitFxSample& now) {
	if (from.empty()) return {};
	ShoreSample sample;
	sample.participant = true;
	if (layer == from && ShoreReady(now)) sample.wetTeam = team;
	if (layer == "land" && ShoreTravel(previous, now)) sample.landedTeam = team;
	return sample;
}

} // namespace KT1::UnitFx

#endif
