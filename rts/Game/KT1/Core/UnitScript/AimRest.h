/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: when an aimed weapon mount goes to its rest pose (pm/aim.lua Tick, ANM-002 R9). Engine-free.
// The original's aim manipulator holds the last heading and pitch while the unit is stunned and returns before any
// reset (CAimManipulator::ManipulatorUpdate, the mStunTicks branch), so a stun never rests a mount; after the stun the
// rest delay counts again from the stun's end (DS-000044).
// PARITY (anim-rest-delay): the original resets a mobile mount once its weapon's TargetCheckInterval passes with no
// target, not after a fixed delay; RestDelayFor picks that per weapon and keeps the unit-wide delay for a weapon
// that gives none.

#ifndef KT1_CORE_UNITSCRIPT_AIMREST_H
#define KT1_CORE_UNITSCRIPT_AIMREST_H

#include <algorithm>
#include <cstddef>

namespace KT1::Core::UnitScript {

constexpr int AIM_NEVER = -9000;   // DESIGN: never-aimed sentinel of pm/aim.lua

enum class AimRestStep { Hold, Rest, Clear };

// Advances one weapon's rest state for frame f. aimFrame is updated in place: while stunned it follows f, so the
// mount holds and the rest delay restarts when the stun ends. Rest = issue the rest turns now; Clear = the mount aimed
// again within the delay; Hold = nothing to do.
inline AimRestStep AimRestTick(int f, int& aimFrame, bool rested, int restDelay, bool stunned) {
	if (aimFrame <= AIM_NEVER) return AimRestStep::Hold;
	if (stunned) {
		aimFrame = f;
		return AimRestStep::Hold;
	}
	if (f - aimFrame > restDelay) return rested ? AimRestStep::Hold : AimRestStep::Rest;
	return AimRestStep::Clear;
}

// The steps a mount waits before resting: its weapon's own target check interval (weaponSteps, from customParams
// scan_interval) when it has one, else the unit-wide fallback. The engine asks a gun that holds its target again only every
// reaimFrames (CWeapon::reaimTime): a shorter interval would turn the gun home between two asks and back at the next one.
inline int RestDelayFor(int weaponSteps, int fallback, int reaimFrames = 0) { return std::max(weaponSteps > 0 ? weaponSteps : fallback, reaimFrames); }

// PARITY (torso-rest): a command unit's torso, turned for its guns or for its work, goes home once nothing asks it.
// The gun's aim manipulator counts its reset time only on ticks with no target and then tracks straight ahead at the
// weapon's TurretYawSpeed (faf-re CAimManipulator.cpp:892-934: ceil(TargetCheckInterval * 10) ticks, at least one; the
// commanders' main guns 0.5 s, lua/system/blueprints-weapons.lua:55-73 from RateOfFire 1 and MaxRadius 22). A build hands
// the arm's heading back to that gun (lua/sim/units/CommandUnit.lua ResetRightArm on OnStopBuild), which then rests the
// same way. While stunned the manipulator holds (the mStunTicks branch). lastAim: the frame of the last aim call of a
// weapon on the torso; restDelay: RestDelayFor of the main gun; working: between StartBuilding and StopBuilding.
inline bool TorsoRestDue(int f, int lastAim, int restDelay, bool working, bool stunned) {
	return !working && !stunned && f - lastAim > restDelay;
}

// N45: whether another weapon on the same mount (one turret or barrel piece) still aims, its last aim within its own rest delay. The
// mount is that one's then: a gun switched off beside it (T3-LAND-ASSAULT-Z's two modes) must not turn it home.
// delayOf(w): the steps of RestDelayFor for that weapon
template<class Weapons, class DelayOf>
bool MountInUse(const Weapons& weapons, size_t self, int f, DelayOf&& delayOf) {
	const auto& me = weapons[self];
	for (size_t i = 0; i < weapons.size(); ++i) {
		const auto& w = weapons[i];
		const bool shared = (me.turret >= 0 && w.turret == me.turret) || (me.barrel >= 0 && w.barrel == me.barrel);
		if (i != self && shared && w.aimFrame > AIM_NEVER && f - w.aimFrame <= delayOf(w)) return true;
	}
	return false;
}

} // namespace KT1::Core::UnitScript

#endif
