/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Builders: the engine facts the repair hold reads (port 10-069; Core/Builders/RepairHold.h judges them).

#ifndef KT1_RULES_BUILDERS_REPAIRFACTS_H
#define KT1_RULES_BUILDERS_REPAIRFACTS_H

#include "Game/KT1/Core/Builders/RepairHold.h"
#include "Game/KT1/Rules/Fuel/FuelApi.h"
#include "Game/KT1/Rules/Shields/ShieldsApi.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"

namespace KT1::Builders {

// moved: the target changed position since the previous repair tick; callers without a cached position pass false.
inline Core::Builders::RepairFacts RepairFactsOf(const CUnit& u, bool moved = false) {
	Core::Builders::RepairFacts f;
	float room = 0, max = 0;
	f.damaged = u.health < u.maxHealth;
	f.fuelShort = FuelApi::Short(u.id);
	f.shieldDamaged = ShieldsApi::Room(u.id, room, max) && room > 0;
	f.flyer = u.unitDef->canfly;
	f.airborne = u.IsInAir();
	f.beingBuilt = u.beingBuilt;
	f.moved = moved;
	return f;
}

} // namespace KT1::Builders

#endif
