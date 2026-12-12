/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: when a repair order may start and when it is finished (10-069), engine-free, tested in
// Test/Orders/RepairLimitsTest.cpp. A repair is refused on an aircraft that is in the air. A repair is not finished at full
// health while the target is still refuelling or its shield is below full: it keeps running until those are topped up.
// Our own rule text; no number here, the caller passes the facts.

#ifndef KT1_CORE_ORDERS_REPAIRLIMITS_H
#define KT1_CORE_ORDERS_REPAIRLIMITS_H

namespace KT1::Core::Orders {

struct RepairTarget {
	float health = 0, maxHealth = 0;
	bool beingBuilt = false;
	bool aircraft = false, airborne = false;   // airborne: flying, not landed or docked
	bool refuelling = false;                   // on a pad and its fuel is below full
	bool hasShield = false;
	float shield = 0, shieldMax = 0;
};

enum class RepairRefusal { None, BeingBuilt, Airborne, NothingToDo };

inline bool ShieldDamaged(const RepairTarget& t) { return t.hasShield && t.shield < t.shieldMax; }

// may a repair order be given on this target
inline RepairRefusal RepairMayStart(const RepairTarget& t) {
	if (t.beingBuilt) return RepairRefusal::BeingBuilt;
	if (t.aircraft && t.airborne) return RepairRefusal::Airborne;
	if (t.health >= t.maxHealth && !t.refuelling && !ShieldDamaged(t)) return RepairRefusal::NothingToDo;
	return RepairRefusal::None;
}

// does a running repair carry on: health short, or still refuelling, or the shield damaged; an aircraft that took off ends it
inline bool RepairKeepsRunning(const RepairTarget& t) {
	if (t.aircraft && t.airborne) return false;
	return t.health < t.maxHealth || t.refuelling || ShieldDamaged(t);
}

}   // namespace KT1::Core::Orders

#endif
