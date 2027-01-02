/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders (N45): the weapon of a unit that sets where its attack stops, and its reach. For the command AI (an attack order, fight and
// patrol alike) and the gunships' circles (Rules/AirAttack). The choice itself is Core/Orders/ReachFor.h.

#ifndef KT1_RULES_ORDERS_ATTACK_REACH_H
#define KT1_RULES_ORDERS_ATTACK_REACH_H

#include "Game/KT1/Core/Orders/ReachFor.h"
#include "Game/KT1/Rules/Abilities/AbilitiesApi.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Rules/Common/Doors.h"
#include "Game/KT1/Rules/Toggles/TogglesApi.h"
#include "Map/Ground.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"

namespace KT1::Orders {

// nullptr: the special shot's own order, or none can take the target
inline const CWeapon* AttackWeaponOf(const CUnit* owner, const CUnit* target, bool manualOrder) {
	if (manualOrder || target == nullptr)
		return nullptr;
	const bool diving = AbilitiesApi::ApproachRangeOf(Doors::Now(), owner->id) > 0.0f && CGround::GetHeightReal(owner->pos) < 0.0f;
	const auto counts = [&](const CWeapon* w) {
		return !w->weaponDef->manualfire && !w->weaponDef->interceptor && !Core::Orders::LeftOut(w->kt1Off, w->Kt1ModeOn(), diving) && w->CanTargetLayer(target);
	};
	const int first = Core::Orders::AttackWeapon(owner->weapons, counts, [](const CWeapon* w) { return w->Kt1ShooterLayerHasTargets(); });
	if (first < 0)
		return nullptr;
	const CWeapon* pick = owner->weapons[first];
	if (diving)
		for (const CWeapon* w: owner->weapons)
			if (counts(w) && w->range > pick->range) pick = w;
	return pick;
}

// elmos, 0 for most. customParams attack_guidance, map units: the original's weapon that fires nothing and takes what is on the ground, the water
// or the bed (GuidanceSystem, UAA0104_unit.bp:428-429): an attack on such a target goes on though none of the guns can take it
inline float GuidanceReach(const UnitDef& def) { return DefParams::Num(def, "attack_guidance").value_or(0.0f) * SQUARE_SIZE; }
inline bool GuidesOnto(const CUnit* owner, const CUnit* target) { return target != nullptr && !target->IsInAir() && GuidanceReach(*owner->unitDef) > 0.0f; }

// elmos. customParams attack_reach, map units: the reach of the dummy weapon that comes first in the original's order
inline float AttackReachOf(const CUnit* owner, const CUnit* target, bool manualOrder) {
	const CWeapon* w = AttackWeaponOf(owner, target, manualOrder);
	if (w == nullptr)
		return !manualOrder && GuidesOnto(owner, target) ? GuidanceReach(*owner->unitDef) : owner->maxRange;
	const float dummy = DefParams::Num(*owner->unitDef, "attack_reach").value_or(0.0f) * SQUARE_SIZE;
	return Core::Orders::StopReach(w->range, dummy, dummy > 0.0f && Toggles::ModeWasSet(owner->id));
}

} // namespace KT1::Orders

#endif
