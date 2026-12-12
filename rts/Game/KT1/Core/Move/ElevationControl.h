/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the height an aircraft wants while engaging a target (MOV-013 v4). No engine include: tested engine-free
// (Test/Move). The cruise lane is the def's elevation, or a script elevation (Unit:SetElevation), plus the per-unit
// jitter; the combat height reads the blueprint lanes only. Against an aircraft the height is the target's cruise,
// never below about half the own cruise; against a ground target the def's attack height only in the aligned combat
// state, so the dip lasts that run alone and the turn, break-off and return fly at the cruise lane.

#ifndef KT1_CORE_MOVE_ELEVATIONCONTROL_H
#define KT1_CORE_MOVE_ELEVATIONCONTROL_H

namespace KT1::Core::Move {

// the original's ACS_Combat: the aligned attack run, the only state a ground target is attacked from below the cruise lane
inline constexpr int COMBAT_STATE_ATTACK = 1;
// the engagement height against an aircraft is never below this share of the own cruise height (near the original's 0.5)
inline constexpr float AIR_HEIGHT_FLOOR = 0.49f;

// the wanted height above the reference: an air target (>= 0) beats everything; without one only the aligned combat
// state takes the attack height, every other case flies the cruise lane
inline float DesiredHeight(float cruiseDef, float cruiseScript, float attackHeight, float airTargetDefOrNeg, int combatState) {
	if (airTargetDefOrNeg >= 0.0f)
		return ((airTargetDefOrNeg > cruiseDef * AIR_HEIGHT_FLOOR)? airTargetDefOrNeg: cruiseDef * AIR_HEIGHT_FLOOR);
	if (combatState == COMBAT_STATE_ATTACK)
		return attackHeight;
	return cruiseScript;
}

} // namespace KT1::Core::Move

#endif
