/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Targeting core: how a scan orders its candidates, and when a gun scans again. No engine include.
//
// PARITY (faf-re CAiAttackerImpl::FindBestEnemy, read for reference):
// - order: the priority category first, then the flat squared distance; nothing else (no armed-first, no health)
// - a weapon that cannot fire now (no AutoInitiate) counts the squared distance x4
// - a better category counts only for a unit the army has seen with its own eyes (RECON_LOSEver); a radar-only blip
//   gets the worst category, so it is taken only when no seen candidate is there
// - a gun scans on its own fixed interval (TargetCheckInterval, default 3 s = 31 ticks: ScanSteps with scan_extra_ticks 1);
//   a kill or a lost target does not wake it early
// - an idle AutoInitiate weapon turns its own pick into an attack order
// Overkill (a target the shots in flight already kill ranks last) is ours and stays; parity has it off.

#ifndef KT1_CORE_TARGET_PICK_H
#define KT1_CORE_TARGET_PICK_H

#include <climits>
#include <cstdint>

namespace KT1::Core::Targeting {

constexpr int UNSEEN_RANK = INT_MAX;   // RECON_LOSEver missing: the original's category 9999

struct Candidate {
	int id = -1;
	int rank = 0;            // 1 = first priority group
	double distSq = 0.0;     // flat squared distance, already weighted by PickDistanceSq
	bool doomed = false;     // shots in flight kill it
};

// rank: the weapon's rank for the unit (0 = not a target); seenEver: the army has had the unit in its own sight
inline int PickRank(int rank, bool seenEver) { return (rank == 0)? 0: (seenEver? rank: UNSEEN_RANK); }

// d2: flat squared distance; ready: the weapon can fire now; autoInitiate: it turns its pick into an attack order
inline double PickDistanceSq(double d2, bool ready, bool autoInitiate) { return (ready || autoInitiate)? d2: d2 * 4.0; }

// whether c beats best (best.id < 0: none yet)
inline bool BetterPick(const Candidate& c, const Candidate& best) {
	if (best.id < 0)
		return true;
	if (c.doomed != best.doomed)
		return best.doomed;
	if (c.rank != best.rank)
		return c.rank < best.rank;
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

// The original rechecks an idle AutoInitiate weapon (bombers, interceptors, gunships) every 2 ticks
constexpr int AUTO_INITIATE_IDLE_TICKS = 2;

// The idle aircraft's own attack order (the original's AutoInitiateAttackCommand): the target its gun picked when the
// targeting step owns the gun (-1: none, so no order), else the stock search's pick
inline int AutoAttackPick(bool gunOwned, int gunTarget, int stockPick) { return gunOwned? gunTarget: stockPick; }

}

#endif
