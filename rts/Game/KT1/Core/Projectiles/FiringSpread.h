/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core: firing randomness (port 06-021). A weapon's data "spread" is the original's
// firing randomness: degrees of arc, drawn per shot with a normal spread. The engine scatters a shot by a
// vector drawn evenly from a ball of radius sprayAngle, so the conversion matches the spread per axis:
// a ball of radius r has a per-axis spread of r / sqrt(5). Script reads and sets the result through the
// weapon state "sprayAngle". Engine-free; the loader passes sin(degrees) in.

#ifndef KT1_CORE_PROJECTILES_FIRINGSPREAD_H
#define KT1_CORE_PROJECTILES_FIRINGSPREAD_H

#include <cstdint>
#include <algorithm>

namespace KT1::Core::Projectiles {

// DESIGN: ball radius per unit of normal per-axis spread (sqrt 5), so the shot cone's spread matches
constexpr float kSpreadBallPerSigma = 2.2360680f;

// CO3, PARITY:faf-re unit/core/UnitWeapon.cpp:3960-3975: a gun and a ship's torpedo tube turn their shot by one normal draw each of pitch and heading,
// as the high shells do (ProjectileMath.h JitterLaunch), so one shot in three goes further off than the stated angle. The ball above is the
// carrier of the value alone: this gives the standard deviation back, radians
inline float SigmaFromSpray(float spray) { return spray / kSpreadBallPerSigma; }

// whether a weapon's "spread" turns into an angular spray: high-arc shells use it as a ground scatter
// (ProjectileState), a fixed_spread_radius weapon has its own rule (06-110), and a stock sprayAngle wins
inline bool SpreadIsAngular(float spreadDeg, bool highArc, float fixedSpreadRadius, float stockSpray) {
	return spreadDeg > 0.0f && !highArc && fixedSpreadRadius <= 0.0f && stockSpray <= 0.0f;
}

// spray (the engine's ball radius) from sin(spread degrees)
inline float SprayFromSpread(float sinSpread) {
	return std::max(0.0f, sinSpread) * kSpreadBallPerSigma;
}

// port 06-111 (PARITY:units XEL0306 script, OnLostTarget): a launcher marked salvo_stops_on_target_loss cuts
// the rest of its salvo once it has no target; the next shot is the first one skipped
inline bool SalvoStops(bool stopsOnLoss, bool haveTarget) { return stopsOnLoss && !haveTarget; }

// WVFX-BEAM-001 v8 R5, PARITY:lua DefaultBeamWeapon.lua:162-163, 254-261, DefaultProjectileWeapon.lua:672-687: a gun that loses its target goes
// idle, and that puts out its lit beam, hits and all; the fire clock runs on. lossUnseen: the gun has not looked since (Targeting/TargetPick.h
// LossUnseen); a target that look finds takes the beam over (faf-re UnitWeapon.cpp:3707-3712, CAcquireTargetTask.cpp:579-602)
inline bool BeamGoesOut(bool endsOnLoss, bool haveTarget, bool targetDead, bool lossUnseen) {
	return endsOnLoss && (!haveTarget || targetDead) && !lossUnseen;
}
// PARITY:faf-re unit/tasks/CUnitAttackTargetTask.cpp:1005-1011, 469-472: an attack order clears every gun as it takes its target (SetDesiredTarget)
// and as it ends or is replaced (Stop), also onto the same target. So the beam goes out even when the next target follows at once. The attacks of an
// attack-move, a patrol or a guard are such orders too.
// ordered, orderNext: the target the unit had, and the one it gets, are an order's
inline bool OrderPutsBeamOut(bool ordered, bool orderNext) { return ordered || orderNext; }
// The attack an idle unit of ours gives itself (GenerateAttackCmd, alone in its queue) is no order of the original's: there the gun fires by itself.
// An order's own attack stands in front of the patrol, move or guard it belongs to
inline bool AttackIsOrder(bool byPlayer, bool attackInFront, size_t queued) { return byPlayer || (attackInFront && queued > 1); }

// PARITY:lua DefaultProjectileWeapon IdleState OnGotTarget: a new target starts the weapon at once, so the aim
// script is asked on a target change instead of waiting out the 15-frame re-aim interval. A key names the
// target: a unit's id, kAimGround for a ground point, kAimNone for none
constexpr int kAimNone = -1, kAimGround = -2;
inline int AimKey(bool isUnit, int unitId, bool isGround) { return isUnit ? unitId : (isGround ? kAimGround : kAimNone); }
inline bool AimOnTargetChange(int aimedKey, int currentKey) { return currentKey != kAimNone && aimedKey != currentKey; }

// PARITY:faf-re unit/tasks/CAcquireTargetTask.cpp:396 and CFireWeaponTask.cpp:226: a disabled weapon neither takes a target nor aims.
// Two guns on one arm that aim in the same step undo each other: the Hadean deputy with its overcharge not fitted never fired
// from about 22 map units on, where the two pitches lie further apart than one step of the arm and the tolerance.
inline bool MayAim(bool off, bool modeOn) { return !off && modeOn; }

// PARITY:lua URL0104, URS0202, DRLK001 scripts: the anti-air gun switches the ground gun off while it has a target.
// `other`: that gun's slot, from 1 (0: none); hasTarget(index): the gun at that place has a unit for its target
template<class HasTarget> bool OffForOther(int self, int other, int count, HasTarget hasTarget) {
	return other > 0 && other <= count && other - 1 != self && hasTarget(other - 1);
}

// PARITY:lua XSL0305_script.lua: the sniper bot is one gun that changes its mode, so it has one fire clock; ours are two
// guns. until: the frame the gun that just fired (or paid for a lost charge) may fire again
template<class Guns> void ShareClock(const Guns& guns, int until) {
	for (auto* w: guns)
		if (w->kt1SharedClock && w->reloadStatus < until)
			w->reloadStatus = until;
}

// PARITY:RE CAimManipulator::ManipulatorUpdate / Track (DS-000108): the turret is held against the weapon's firing tolerance
// every tick, so a shot never leaves with the target further off the bore than that. Here the script holds the pieces, as they
// stand after the frame's turn, against the tolerance when it is asked to aim, so it must be asked again before the target's bearing, seen from the hull, has moved
// that far: a target that moves and a hull that turns both count.
// DESIGN: half the tolerance, so a turret that keeps up is still inside it when asked and does not lose a shot; never less than
// a tenth of a degree, which float directions can still tell apart
constexpr float kReaimShare = 0.5f, kReaimLeastDegrees = 0.1f, kReaimMostDegrees = 20.0f;
// the bearing change that asks for a new aim, as the squared distance between two unit directions; -1: no tolerance in the data
inline float ReaimStepSq(float toleranceDegrees, bool stated) {
	if (!stated) return -1.0f;
	const float degrees = std::max(kReaimLeastDegrees, std::min(kReaimMostDegrees, toleranceDegrees * kReaimShare));
	const float step = degrees * 0.017453293f;   // chord = angle to within half a percent up to 20 degrees
	return step * step;
}
inline bool ReaimOnDrift(float stepSq, float distanceSq) { return stepSq > 0.0f && distanceSq >= stepSq; }

// PARITY:lua DefaultProjectileWeapon IdleState (RackReloadTimeout): a rack cut short keeps its unfired shots; the
// next salvo fires only those if it starts before the timeout, else the rack has reloaded and the salvo is full
struct RackKeep {
	int32_t left = 0;     // shots kept
	int32_t until = -1;   // frame the kept shots are dropped
};
inline void KeepRack(RackKeep& k, int left, int frame, int timeoutFrames) {
	k.left = left;
	k.until = frame + timeoutFrames;
}
inline int ResumeRack(RackKeep& k, int frame, int full) {
	const int n = (k.left > 0 && frame < k.until) ? k.left : full;
	k = RackKeep{};
	return n;
}

// port 06-108 (PARITY:lua DefaultProjectileWeapon, the while-moving randomness): a weapon with a moving spread
// switches only when its unit starts or stops moving, so a value script set in between stays until the next
// switch. movingSpray < 0: no moving spread. Returns the spray to set, or a negative value for no change.
inline float MoveSpreadStep(bool& wasMoving, bool moving, float stillSpray, float movingSpray) {
	if (movingSpray < 0.0f || moving == wasMoving) return -1.0f;
	wasMoving = moving;
	return moving ? movingSpray : stillSpray;
}
// PARITY (2026-12-19, audit-weapon-ballistics G1/G2): the data's firing_randomness (the original's FiringRandomness, degrees) is a
// flat weapon's spread too: an explicit "spread" wins, else firing_randomness; likewise the while-moving value
// (FiringRandomnessWhileMoving) from "spread_moving", else "firing_randomness_moving". Returns degrees, 0 for none.
inline float SpreadDegrees(float spread, float firingRandomness) {
	return spread > 0.0f ? spread : (firingRandomness > 0.0f ? firingRandomness : 0.0f);
}

// CO13, PARITY:NX2 (FixedSpreadRadius; lua DefaultProjectileWeapon, RackSalvoFiringState): a gun with a fixed spread radius sets its
// randomness anew for the distance to its target, on the flat, so its shells land as far apart at any range. Radius and distance
// in one unit. Returns degrees, the standard deviation of each angle; 0 with no radius or no distance
inline float FixedSpreadDegrees(float radius, float distance) {
	constexpr float DEGREES = 12.0f;   // PARITY: the formula's constant
	return radius > 0.0f && distance > 0.0f ? DEGREES * radius / distance : 0.0f;
}

} // namespace KT1::Core::Projectiles


#endif
