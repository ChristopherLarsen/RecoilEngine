/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Abilities: AbilitiesApi.h. The layer approach another family reads (11-130).
#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Rules/Abilities/AbilitiesApi.h"

#include "Game/KT1/Rules/Abilities/AbilitiesRule.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Map/Ground.h"
#include "Sim/Units/Unit.h"

namespace KT1 {

namespace AB = Core::Abilities;

namespace AbilitiesApi {

float ApproachRangeOf(const SimContext&, int32_t unit) {
	Abilities* r = Abilities::Find();
	if (r == nullptr) return 0.0f;
	const auto it = r->state.units.find(unit);
	if (it == r->state.units.end() || it->second.other) return 0.0f;   // a commander's fitted upgrades only (11-130)
	const CUnit* u = Doors::Unit(unit);
	if (u == nullptr) return it->second.approachRange;
	return AB::ApproachRange(AB::EffectsOf(r->state, it->second), CGround::GetHeightReal(u->pos) < 0.0f);
}

} // namespace AbilitiesApi

float Abilities::ApproachRangeOf(const SimContext& context, int32_t unit) {
	return AbilitiesApi::ApproachRangeOf(context, unit);
}

} // namespace KT1
