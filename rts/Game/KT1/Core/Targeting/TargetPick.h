/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Targeting core: how a scan orders its candidates, and when a gun scans again. No engine include.
//
// PARITY (faf-re CAiAttackerImpl::FindBestEnemy, read for reference):
// - order: the priority category first, then the flat squared distance; nothing else (no armed-first, no health)
// - a candidate without an available solution (no AutoInitiate) counts the squared distance x4; FindBestEnemy keys this on
//   TargetSolutionStatusGun, never on the reload
// - a better category counts only for a unit the army has seen with its own eyes (RECON_LOSEver); a radar-only blip
//   gets the worst category, so it is taken only when no seen candidate is there
// - a gun scans on its own fixed interval (TargetCheckInterval, default 3 s = 31 ticks: ScanSteps with scan_extra_ticks 1);
//   a kill or a lost target does not wake it early
// - an idle AutoInitiate weapon turns its own pick into an attack order
// - a turreted or body-slaved weapon (use3DDistance) ranks by the dot product of the unit direction and the weapon's
//   forward vector, not by distance; the smaller key wins as read (best > used); a weapon that cannot fire adds 4 there
// - a candidate whose solution status is worse than the best so far is skipped; inside min range or no solution only
//   a mobile unit with an AutoInitiate or body-slaved weapon keeps the candidate at all
// Overkill (a target the shots in flight already kill ranks last) is ours and stays; parity has it off.

#ifndef KT1_CORE_TARGET_PICK_H
#define KT1_CORE_TARGET_PICK_H

#include <climits>
#include <cmath>
#include <cstdint>

namespace KT1::Core::Targeting {

constexpr int UNSEEN_RANK = INT_MAX;   // RECON_LOSEver missing: the original's category 9999

struct Candidate {
	int id = -1;
	int rank = 0;            // 1 = first priority group
	double distSq = 0.0;     // flat squared distance, already weighted by PickDistanceSq
	bool doomed = false;     // shots in flight kill it
	int solution = 0;        // SolutionStatus: 0 available; a worse one than the best so far is skipped
};

// PARITY CAiAttackerImpl::FindBestEnemy: what a gun may pick for itself (an order is not held to this). An attached unit is
// left out while it is in the air layer or under construction, so guns pass over the unfinished unit inside a factory; so
// is any aircraft under construction, and anything but an aircraft outside the playable rectangle (its edges count as inside).
// A unit aboard has its transport's layer: a tank in a flying transport is in the air layer.
inline bool PickLayerAir(bool ownAir, bool aboard, bool carrierAir) { return aboard ? carrierAir : ownAir; }
inline bool RiderOpen(bool airLayer, bool beingBuilt) { return !airLayer && !beingBuilt; }
inline bool OpenToPick(bool airLayer, bool attached, bool beingBuilt, bool insidePlayable) {
	if (attached && !RiderOpen(airLayer, beingBuilt))
		return false;
	return airLayer? !beingBuilt: insidePlayable;
}

enum SolutionStatus { SOL_AVAILABLE = 0, SOL_INSIDE_MIN_RANGE = 1, SOL_NO_SOLUTION = 2, SOL_OUTSIDE_MAX_RANGE = 3 };

// The original keeps an inside-min-range or no-solution candidate only for a mobile unit whose weapon is AutoInitiate or
// slaved to the body (the hull can turn to it); any other drops it
inline bool SolutionKept(int status, bool mobile, bool autoInitiate, bool slavedToBody) {
	if (status == SOL_INSIDE_MIN_RANGE || status == SOL_NO_SOLUTION)
		return mobile && (autoInitiate || slavedToBody);
	return true;
}

// use3DDistance: the dot of the normalised direction unit -> target and the weapon forward vector (a zero-length
// direction stays zero); the original sums it (y, z) then x
inline double FacingKey(double dx, double dy, double dz, double fx, double fy, double fz) {
	const double len = std::sqrt(dx * dx + dy * dy + dz * dz);
	if (!(len > 0.0))
		return 0.0;
	const double nx = dx / len, ny = dy / len, nz = dz / len;
	return (ny * fy + nz * fz) + nx * fx;
}

// the no-solution surcharge: +4 on the facing key, x4 on the squared distance; none for an available solution or AutoInitiate.
// available is the candidate's solution status (SOL_AVAILABLE), not whether the gun has reloaded
inline double NotReadyKey(double key, bool facing, bool available, bool autoInitiate) {
	if (available || autoInitiate)
		return key;
	return facing? key + 4.0: key * 4.0;
}

// rank: the weapon's rank for the unit (0 = not a target); seenEver: the army has had the unit in its own sight
inline int PickRank(int rank, bool seenEver) { return (rank == 0)? 0: (seenEver? rank: UNSEEN_RANK); }

// d2: flat squared distance; ready: the weapon can fire now; autoInitiate: it turns its pick into an attack order
inline double PickDistanceSq(double d2, bool ready, bool autoInitiate) { return (ready || autoInitiate)? d2: d2 * 4.0; }

// PARITY UnitWeapon::TargetSolutionStatusGun: flat distance past max range, or the height gap past max_height_diff, is
// outside max range; within the minimum range (inclusive) inside it; a weapon with a heading arc under 180 degrees has no
// solution when the heading to the target, less the arc centre and normalised to (-pi, pi], is further than the arc range
// (the full range, as the original compares it). headingDelta: heading to the target minus the unit heading, radians.
inline int GunSolution(double dist, double rangeMax, double rangeMin, double heightGap, double maxHeightGap,
                       double headingDelta, double arcCentreDeg, double arcRangeDeg) {
	if (dist > rangeMax) return SOL_OUTSIDE_MAX_RANGE;
	if (dist <= rangeMin) return SOL_INSIDE_MIN_RANGE;
	if (std::fabs(heightGap) > maxHeightGap) return SOL_OUTSIDE_MAX_RANGE;
	if (arcRangeDeg < 180.0) {
		constexpr double PI = 3.14159265358979323846, DEG = PI / 180.0;
		double a = std::fmod(headingDelta - arcCentreDeg * DEG, 2.0 * PI);
		if (a > PI) a -= 2.0 * PI;
		if (a <= -PI) a += 2.0 * PI;
		if (std::fabs(a) > arcRangeDeg * DEG) return SOL_NO_SOLUTION;
	}
	return SOL_AVAILABLE;
}

// PARITY FindBestEnemy: a unit that must unpack (NeedUnpack) keeps only candidates with an available solution
inline bool UnpackKept(int status, bool needUnpack) { return !needUnpack || status == SOL_AVAILABLE; }

// whether c beats best (best.id < 0: none yet). current: the weapon's present target (-1: none). PARITY FindBestEnemy:
// with a present target, a candidate of the same rank never displaces it once it is the best, and the present target is
// taken over a nearer one of the same rank; distance decides only between two other candidates
inline bool BetterPick(const Candidate& c, const Candidate& best, int current = -1) {
	if (best.id < 0)
		return true;
	if (c.doomed != best.doomed)
		return best.doomed;
	if (c.solution > best.solution)   // PARITY: a worse solution status than the best so far is skipped
		return false;
	if (c.rank != best.rank)
		return c.rank < best.rank;
	if (current >= 0) {
		if (best.id == current) return false;
		if (c.id == current) return true;
	}
	if (c.distSq != best.distSq)
		return c.distSq < best.distSq;
	return c.id < best.id;
}

// The next scheduled scan at or after frame f for a gun whose scans fall on due + k * steps: a lost or killed target
// waits for it (no early wake)
inline int NextScheduledScan(int f, int due, int steps) {
	if (steps < 1) steps = 1;
	if (due >= f) return due;
	const int k = (f - due + steps - 1) / steps;
	return due + k * steps;
}

// CMB-004 v6 R1: a gun without a target scanned at step f and found `found` (< 0: nothing). An enemy that has just come into
// range is only noticed; it is taken `notice` steps later. `every`: steps to the scan after this one.
template<class Slot>
void TakeScan(Slot& gun, int found, int f, int notice, int every) {
	if (found >= 0 && notice > 0 && !gun.noticing) {
		gun.noticing = true;
		gun.nextScan = f + notice;
		return;
	}
	gun.noticing = false;
	gun.target = found;
	gun.nextScan = f + every;
}

// A gun that has lost its target takes the next one at its next scheduled scan, with no notice delay (ORD-001 R1: a few steps
// after a kill, less than one search interval). PARITY: CAcquireTargetTask picks from a list of the enemies in range that is up to
// one interval old, so a second enemy that stood in range is in it already.
template<class Slot>
void LoseTarget(Slot& gun, int f, int every) {
	gun.target = -1;
	gun.noticing = true;
	gun.nextScan = NextScheduledScan(f, gun.nextScan, every);
}

// A gun has lost its target and its script does not know yet. PARITY:faf-re CAcquireTargetTask.cpp:360-372: the loss is told at the gun's
// next look, if that finds nobody else. Still holding one: the engine's weapon let go, the gun has not. noticing: LoseTarget's scan is to
// come. A scan that is due: the frames between an ordered target's end and the scan after it; it stays due as long as an order leads, so it
// counts for a muzzle charge alone, which ends by itself, and not for a rack charge, which would wait ready all the way to the target
template<class Slot>
bool LossUnseen(const Slot& gun, int f, bool muzzleCharge) { return gun.target >= 0 || gun.noticing || (muzzleCharge && gun.nextScan <= f); }

// PARITY:lua DefaultProjectileWeapon.lua:914-933: a gun that stands ready and does not fire drops its target 3 s after a turn of its clock, and its
// next look picks anew (the turret cannot reach the target, or it is past the range). The count starts as the gun gets a target where it had none, and
// with every shot; a change of target does not touch it (faf-re UnitWeapon.cpp:3692-3745). since, shotAt, period, wait: frames
inline bool ReadyTooLong(int f, int since, int shotAt, int period, int wait) {
	return since >= 0 && f - (since > shotAt ? since : shotAt) >= period + wait;
}

// PARITY:faf-re CAcquireTargetTask.cpp:494-520: a held target that the gun cannot reach any more (past its range, though still tracked, or inside its
// minimum range) does not end the search: each look picks again
inline bool HeldOutOfReach(double dist, double rangeMax, double rangeMin) { return dist > rangeMax || (rangeMin > 0.0 && dist <= rangeMin); }

// PARITY:IN2 a gun's own target that no sensor holds any more. faf-re CAcquireTargetTask.cpp:494-520: the hold asks only for life and range
// (UnitWeapon.cpp:3282 CanAttackTarget asks no intel), so a gun that does not look again keeps it. One that does (AlwaysRecheckTarget, by
// lua/system/blueprints-weapons.lua:109-135) searches the contacts at its next look, 546-588, and there it is not. nextLook: frame
inline bool KeepsLost(bool looksAgain, int f, int nextLook) { return !looksAgain || f < nextLook; }

// The original rechecks an idle AutoInitiate weapon (bombers, interceptors, gunships) every 2 ticks
constexpr int AUTO_INITIATE_IDLE_TICKS = 2;

// The idle aircraft's own attack order (the original's AutoInitiateAttackCommand): the target its gun picked when the
// targeting step owns the gun (-1: none, so no order), else the stock search's pick
inline int AutoAttackPick(bool gunOwned, int gunTarget, int stockPick) { return gunOwned? gunTarget: stockPick; }

}

#endif
