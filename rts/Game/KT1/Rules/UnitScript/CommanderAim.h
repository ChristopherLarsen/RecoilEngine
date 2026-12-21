/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: the firing tolerance of a command unit's guns. Their data states none; the original's is 2 degrees.

#ifndef KT1_RULES_UNITSCRIPT_COMMANDER_AIM_H
#define KT1_RULES_UNITSCRIPT_COMMANDER_AIM_H

#include <cstdlib>

#include "Game/KT1/Core/Projectiles/FiringSpread.h"
#include "Game/KT1/Core/UnitScript/Shots.h"
#include "Sim/Units/Unit.h"
#include "Sim/Weapons/Weapon.h"
#include "Sim/Weapons/WeaponDef.h"

namespace KT1::UnitScripts {

inline float ToleranceDegrees(const WeaponDef* def) {
	const auto it = def->customParams.find("fire_tolerance");
	return it == def->customParams.end() ? KT1::Core::UnitScript::COMMAND_TOLERANCE : static_cast<float>(std::atof(it->second.c_str()));
}

// The weapon loader asks a weapon again as its target drifts only when the data states a tolerance (DS-000108). Without that
// a gun once ready stays ready for half a second, however far the target has gone round
inline void HoldToTolerance(CUnit& unit) {
	for (CWeapon* w : unit.weapons) {
		if (w->kt1ReaimStepSq <= 0.0f) w->kt1ReaimStepSq = KT1::Core::Projectiles::ReaimStepSq(ToleranceDegrees(w->weaponDef), true);
	}
}

} // namespace KT1::UnitScripts

#endif
