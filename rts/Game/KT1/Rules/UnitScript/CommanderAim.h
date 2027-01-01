/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: the firing tolerance of a command unit's guns. Their data states none; the original's is 2 degrees.

#ifndef KT1_RULES_UNITSCRIPT_COMMANDER_AIM_H
#define KT1_RULES_UNITSCRIPT_COMMANDER_AIM_H

#include <cstdlib>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Projectiles/FiringSpread.h"
#include "Game/KT1/Core/UnitScript/AimRest.h"
#include "Game/KT1/Core/UnitScript/Shots.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitTypes/Builder.h"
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

// PARITY (torso-rest, Core/UnitScript/AimRest.h TorsoRestDue): the steps a command unit's torso waits after the last aim
// before it turns home. The main gun's TargetCheckInterval (customParams scan_interval), never shorter than the engine's gap
// between two asks of a gun that holds its target (CWeapon::reaimTime). Asked at the frame: the sim rate is set by then
inline int TorsoRestSteps(const CUnit& unit) {
	if (unit.weapons.empty()) return 0;
	const CWeapon* gun = unit.weapons[0];
	constexpr float BLUEPRINT_S = 3.0f;   // PARITY: faf-re RUnitBlueprint.cpp:950, TargetCheckInterval when a weapon states none
	const auto it = gun->weaponDef->customParams.find("scan_interval");
	const float s = it == gun->weaponDef->customParams.end() ? BLUEPRINT_S : static_cast<float>(std::atof(it->second.c_str()));
	return KT1::Core::UnitScript::RestDelayFor(KT1::Core::Rate::Steps(s), KT1::Core::Rate::Steps(BLUEPRINT_S), gun->reaimTime);
}

// Playtest 1291, item 5: whether the unit really has a job in hand. Most jobs that give way to the next one end without
// StopBuilding, and when that next one cannot start, the script alone would hold the torso to the old work for good
inline bool AtWork(const CUnit& unit, bool building) {
	if (!building) return false;
	const auto* b = dynamic_cast<const CBuilder*>(&unit);
	return b == nullptr || b->curBuild != nullptr || b->curReclaim != nullptr || b->curResurrect != nullptr || b->curCapture != nullptr
		|| b->helpTerraform != nullptr || b->terraforming;
}

} // namespace KT1::UnitScripts

#endif
