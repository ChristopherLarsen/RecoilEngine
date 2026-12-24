/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Targeting: weapons that cannot hit an ordered target keep picking their own (port 06-054).

#include <algorithm>
#include <set>
#include <vector>

#include "Game/KT1/Core/Targeting/OrderFollow.h"
#include "Game/KT1/Core/Targeting/TargetPick.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Targeting;
}

KT1_CASE("TGT-FORGET-REG", "06-054/063: callbacks release every old registration and preserve later assignments") {
	struct Slot { int reg, target, misses, nextScan; bool noticing; };
	std::vector<Slot> slots{{4, 4, 3, 90, true}, {4, 5, 1, 80, false}, {4, 4, 2, 50, false}};
	ForgetRegistration(slots, 4, 12);
	KT1_CHECK(!StillRegistered(slots, 4));
	KT1_CHECK(slots[0].target == -1 && !slots[0].noticing && slots[0].nextScan == 12 && slots[0].misses == 0);
	KT1_CHECK(slots[1].target == 5 && slots[1].nextScan == 80 && slots[1].misses == 1);
	KT1_CHECK(slots[2].target == -1 && slots[2].nextScan == 12 && slots[2].misses == 0);
}

KT1_CASE("TGT-SCRIPT-WAKE", "06-069: a late script wake runs once and preserves newer requests") {
	std::map<int, std::vector<int>> due{{8, {1, 2, 3}}, {9, {1, 3, 3}}, {12, {2}}};
	std::vector<int> next{-1, 8, 12, 9}, out;
	TakeDue(10, due, next, out);
	KT1_CHECK(out == std::vector<int>({1, 3}));
	KT1_CHECK(next[1] == -1 && next[3] == -1 && next[2] == 12 && due.size() == 1);
	out.clear();
	TakeDue(12, due, next, out);
	KT1_CHECK(out == std::vector<int>{2} && due.empty());
}

KT1_CASE("TGT-SHARED-REG", "06-062: a shared id stays registered until the last slot releases it") {
	struct Slot { int reg; };
	std::vector<Slot> slots{{5}, {5}};
	slots.front().reg = 7;
	KT1_CHECK(StillRegistered(slots, 5));
	slots.back().reg = -1;
	KT1_CHECK(!StillRegistered(slots, 5));
}

KT1_CASE("TGT-ORDER-FALLBACK", "06-054: under an attack order only the weapons that can hit the target follow it") {
	KT1_CHECK(WeaponOrderRole(false, false, false) == OrderRole::Free);   // no order: own targets
	KT1_CHECK(WeaponOrderRole(false, true, true) == OrderRole::Follow);   // can hit: takes the ordered target
	KT1_CHECK(WeaponOrderRole(false, true, false) == OrderRole::Free);    // cannot hit: keeps its own targets
	KT1_CHECK(WeaponOrderRole(true, true, true) == OrderRole::Hold);      // hold fire wins
	KT1_CHECK(WeaponOrderRole(true, false, false) == OrderRole::Hold);
	KT1_CHECK(CanTakeGroundOrder(true, false));
	KT1_CHECK(!CanTakeGroundOrder(false, false));                         // anti-air only: free under a ground order
	KT1_CHECK(!CanTakeGroundOrder(true, true));
}

KT1_CASE("TGT-ORDER-REACH", "ORD-003 v3 R15: on the way to an ordered target a ground unit's weapon picks its own; in range it follows the order") {
	const auto role = [](bool canFly, double dist) { return WeaponOrderRole(false, true, OrderInReach(canFly, dist, 5.0, 144.0)); };
	KT1_CHECK(role(false, 145.0) == OrderRole::Free);
	KT1_CHECK(role(false, 144.0) == OrderRole::Follow);
	KT1_CHECK(role(false, 5.0) == OrderRole::Free);      // inside its minimum range
	KT1_CHECK(role(true, 145.0) == OrderRole::Follow);   // an aircraft holds the ordered target
}

KT1_CASE("TGT-PICK-RELOAD", "PARITY FindBestEnemy: a weapon that cannot fire now counts the squared distance x4, unless AutoInitiate") {
	KT1_CHECK(PickDistanceSq(100.0, true, false) == 100.0);
	KT1_CHECK(PickDistanceSq(100.0, false, false) == 400.0);
	KT1_CHECK(PickDistanceSq(100.0, false, true) == 100.0);
}

KT1_CASE("TGT-PICK-DISTANCE-ONLY", "PARITY FindBestEnemy: same rank, the nearer wins; armed and health play no part") {
	Candidate best;
	Candidate unarmedNear{7, 1, 100.0, false};   // was ranked after an armed unit
	Candidate armedFar{3, 1, 400.0, false};
	KT1_CHECK(BetterPick(armedFar, best));
	KT1_CHECK(BetterPick(unarmedNear, armedFar));
	KT1_CHECK(!BetterPick(armedFar, unarmedNear));
	KT1_CHECK(BetterPick(Candidate{2, 1, 100.0, false}, unarmedNear));   // full tie: lower id
	KT1_CHECK(BetterPick(Candidate{9, 2, 1.0, false}, Candidate{8, 2, 1.0, true}));   // overkill (ours) still first
	KT1_CHECK(BetterPick(Candidate{9, 1, 900.0, false}, Candidate{8, 2, 1.0, false}));   // rank before distance
}

KT1_CASE("TGT-PICK-SEEN", "PARITY RECON_LOSEver: a better rank counts only for a unit seen with own eyes, not radar alone") {
	const Candidate radarFirst{5, PickRank(1, false), 1.0, false};
	const Candidate seenSecond{6, PickRank(2, true), 900.0, false};
	KT1_CHECK(PickRank(0, true) == 0 && PickRank(0, false) == 0);
	KT1_CHECK(BetterPick(seenSecond, radarFirst));
	KT1_CHECK(!BetterPick(radarFirst, seenSecond));
	KT1_CHECK(BetterPick(Candidate{4, PickRank(3, false), 1.0, false}, radarFirst));   // two blips: the nearer
}

KT1_CASE("TGT-RECHECK-SCHEDULED", "PARITY TargetCheckInterval: a lost or killed target waits for the gun's next scheduled scan") {
	KT1_CHECK(NextScheduledScan(100, 130, 31) == 130);   // scan still ahead: kept
	KT1_CHECK(NextScheduledScan(130, 130, 31) == 130);
	KT1_CHECK(NextScheduledScan(140, 130, 31) == 161);   // was f (at once)
	KT1_CHECK(NextScheduledScan(200, 130, 31) == 223);
	struct Slot { int reg, target, misses, nextScan; bool noticing; };
	std::vector<Slot> slots{{4, 4, 1, 90, false}};
	ForgetRegistration(slots, 4, 100, [](const Slot& s) { return NextScheduledScan(100, s.nextScan, 31); });
	KT1_CHECK(slots[0].target == -1 && slots[0].nextScan == 121);   // not 100
}

namespace {
struct ScanGun { int reg = -1, target = -1, misses = 0, nextScan = 0; bool noticing = false; };
} // namespace

KT1_CASE("TGT-READY-DROP", "CO18: a ready gun that does not fire drops its target 3 s after a turn of its clock, counted from the target or the last shot") {
	KT1_CHECK(!ReadyTooLong(1000, -1, 0, 60, 90));         // no target
	KT1_CHECK(!ReadyTooLong(349, 200, 0, 60, 90));
	KT1_CHECK(ReadyTooLong(350, 200, 0, 60, 90));          // 1 / 0.5 + 3 s
	KT1_CHECK(!ReadyTooLong(350, 200, 260, 60, 90));       // it fired since
	KT1_CHECK(ReadyTooLong(410, 200, 260, 60, 90));
}

KT1_CASE("TGT-HELD-REACH", "CO18: a held target past the range or inside the minimum range is searched for again") {
	KT1_CHECK(!HeldOutOfReach(100.0, 100.0, 0.0));
	KT1_CHECK(HeldOutOfReach(100.1, 100.0, 0.0));
	KT1_CHECK(!HeldOutOfReach(0.0, 100.0, 0.0));           // no minimum range
	KT1_CHECK(HeldOutOfReach(40.0, 100.0, 40.0));
}

KT1_CASE("TGT-KEEPS-LOST", "IN2: with no contact left a gun that looks again keeps its target until that look, the others keep it") {
	KT1_CHECK(KeepsLost(false, 500, 0));                   // a mobile anti-air gun
	KT1_CHECK(KeepsLost(true, 99, 100));
	KT1_CHECK(!KeepsLost(true, 100, 100));
}

KT1_CASE("TGT-LOSS-UNSEEN", "CO1: a gun's lost target is unseen until its next scheduled scan has found nobody") {
	for (const bool killed : {false, true}) {
		std::vector<ScanGun> guns{{4, 4, 0, 90, false}};   // looks at 90 + 48 k (T2-PD-Y, 1.6 s)
		ScanGun& gun = guns[0];
		KT1_CHECK(LossUnseen(gun, 100, false));   // the gun still holds it
		if (killed) ForgetRegistration(guns, 4, 100, [](const ScanGun& g) { return NextScheduledScan(100, g.nextScan, 48); });
		else LoseTarget(gun, 100, 48);
		KT1_CHECK(gun.nextScan == 138 && LossUnseen(gun, 100, false) && LossUnseen(gun, 137, true));
		ScanGun found = gun;
		TakeScan(found, 5, 138, 9, 48);           // at once, no notice delay
		KT1_CHECK(found.target == 5);
		TakeScan(gun, -1, 138, 9, 48);
		KT1_CHECK(!LossUnseen(gun, 138, true) && !LossUnseen(gun, 185, false));
	}
	const ScanGun ordered{-1, -1, 0, 90, false};  // its scan stays due while an order leads
	KT1_CHECK(LossUnseen(ordered, 100, true) && !LossUnseen(ordered, 100, false));
}

namespace {

// steps from `from` until the gun holds a target, `found` being in range from then on
int Reaction(ScanGun& gun, int from, int found, int notice, int every) {
	for (int f = from; f < from + 10 * every; ++f) {
		if (gun.target < 0 && f >= gun.nextScan) TakeScan(gun, found, f, notice, every);
		if (gun.target == found) return f - from;
	}
	return -1;
}
} // namespace

KT1_RATE_CASE("ORD-001-E", "an idle gun reacts after the notice delay plus the wait for its scan: 0.2 to 0.7 s, spread over the span") {
	const int sps = testCase.StepsPerSecond();
	const int every = sps / 2, notice = sps / 5;     // 0.5 s, 0.2 s
	std::set<int> seen;
	for (int phase = 0; phase < 20; ++phase) {
		ScanGun gun;
		int f = 0;
		for (; f < 2 * every + phase; ++f)
			if (f >= gun.nextScan) TakeScan(gun, -1, f, notice, every);   // nothing in range yet
		const int delay = Reaction(gun, f, 7, notice, every);
		KT1_CHECK(delay >= notice && delay <= notice + every);
		seen.insert(delay);
	}
	KT1_CHECK_EQ(static_cast<int>(seen.size()), std::min(20, every));   // every phase of the interval has its own delay
}

KT1_RATE_CASE("ORD-001-F", "after a kill the gun takes the second target at its next scan, before one interval is over; the notice delay is not added") {
	const int sps = testCase.StepsPerSecond();
	const int every = sps / 2, notice = sps * 3 / 10;
	for (int kill = 1; kill <= every; ++kill) {
		std::vector<ScanGun> guns(1);
		TakeScan(guns[0], 4, 0, 0, every);           // engaged on 4 since the scan at step 0
		guns[0].reg = 4;
		ForgetRegistration(guns, 4, kill, [&](const ScanGun& g) { return NextScheduledScan(kill, g.nextScan, every); });
		const int delay = Reaction(guns[0], kill, 7, notice, every);
		KT1_CHECK_EQ(delay, every - kill);
		ScanGun lost;                               // the same when the target leaves its range
		TakeScan(lost, 4, 0, 0, every);
		LoseTarget(lost, kill, every);
		KT1_CHECK_EQ(Reaction(lost, kill, 7, notice, every), every - kill);
	}
	ScanGun idle;                                  // nobody else in range: the next enemy to come is noticed first again
	LoseTarget(idle, 0, every);
	TakeScan(idle, -1, 0, notice, every);
	KT1_CHECK(Reaction(idle, 1, 7, notice, every) >= notice);
}

KT1_CASE("TGT-AUTO-INITIATE", "PARITY AutoInitiateAttackCommand: an idle aircraft's order is its gun's own pick") {
	KT1_CHECK(AutoAttackPick(true, 12, 30) == 12);    // the gun's priority pick, not the nearest unit
	KT1_CHECK(AutoAttackPick(true, -1, 30) == -1);    // gun has none: no order
	KT1_CHECK(AutoAttackPick(false, -1, 30) == 30);   // stock weapon: the stock search
	KT1_CHECK(AUTO_INITIATE_IDLE_TICKS == 2);
}

KT1_CASE("TGT-PICK-FACING", "PARITY FindBestEnemy use3DDistance: the key is the dot of the unit direction and the weapon forward; +4 when it cannot fire") {
	KT1_CHECK(FacingKey(10.0, 0.0, 0.0, 1.0, 0.0, 0.0) == 1.0);    // dead ahead
	KT1_CHECK(FacingKey(0.0, 0.0, 5.0, 1.0, 0.0, 0.0) == 0.0);     // abeam
	KT1_CHECK(FacingKey(-3.0, 0.0, 0.0, 1.0, 0.0, 0.0) == -1.0);   // behind
	KT1_CHECK(FacingKey(0.0, 0.0, 0.0, 1.0, 0.0, 0.0) == 0.0);     // zero length stays zero
	KT1_CHECK(FacingKey(0.0, 4.0, 0.0, 0.0, 1.0, 0.0) == 1.0);     // height counts: 3D
	KT1_CHECK(NotReadyKey(0.5, true, true, false) == 0.5);
	KT1_CHECK(NotReadyKey(0.5, true, false, false) == 4.5);        // +4, not x4
	KT1_CHECK(NotReadyKey(0.5, true, false, true) == 0.5);         // AutoInitiate: none
	KT1_CHECK(NotReadyKey(100.0, false, false, false) == 400.0);   // flat weapon: x4
	// smaller key wins, as the original's best > used
	KT1_CHECK(BetterPick(Candidate{2, 1, -1.0, false}, Candidate{1, 1, 1.0, false}));
}

KT1_CASE("TGT-PICK-SOLUTION", "PARITY FindBestEnemy: a worse solution status than the best is skipped; min range or no solution only for a mobile AutoInitiate or slaved weapon") {
	const Candidate avail{1, 2, 900.0, false, SOL_AVAILABLE};
	const Candidate inside{2, 1, 1.0, false, SOL_INSIDE_MIN_RANGE};
	KT1_CHECK(!BetterPick(inside, avail));    // better rank and nearer, still skipped: worse status
	KT1_CHECK(!BetterPick(avail, inside));    // a better status is no win by itself: rank 2 still loses to rank 1
	KT1_CHECK(BetterPick(Candidate{3, 1, 5.0, false, SOL_AVAILABLE}, avail));
	KT1_CHECK(SolutionKept(SOL_AVAILABLE, false, false, false));
	KT1_CHECK(!SolutionKept(SOL_INSIDE_MIN_RANGE, false, true, true));   // not mobile
	KT1_CHECK(!SolutionKept(SOL_INSIDE_MIN_RANGE, true, false, false));
	KT1_CHECK(SolutionKept(SOL_INSIDE_MIN_RANGE, true, true, false));
	KT1_CHECK(SolutionKept(SOL_NO_SOLUTION, true, false, true));
}

KT1_CASE("TGT-PICK-SOLUTION-SURCHARGE", "PARITY FindBestEnemy: the x4 and +4 surcharge follow the solution status, so a kept min-range candidate loses to an available one") {
	const double nearIn = NotReadyKey(25.0, false, false, false);      // inside min range, 5 elmos: 100
	const double farOk = NotReadyKey(81.0, false, true, false);        // available, 9 elmos: 81
	Candidate inside{1, 1, nearIn, false, SOL_INSIDE_MIN_RANGE};
	Candidate ok{2, 1, farOk, false, SOL_AVAILABLE};
	KT1_CHECK(nearIn == 100.0 && farOk == 81.0);
	KT1_CHECK(BetterPick(ok, inside));          // a better status and a smaller key
	KT1_CHECK(!BetterPick(inside, ok));         // a worse status than the best so far is skipped
	KT1_CHECK(NotReadyKey(-0.5, true, false, false) == 3.5);              // facing: +4 for no solution
	KT1_CHECK(NotReadyKey(-0.5, true, false, true) == -0.5);              // AutoInitiate: none
}

KT1_CASE("TGT-SOLUTION-GUN", "PARITY TargetSolutionStatusGun: range, min range, height gap and heading arc") {
	const double PI = 3.14159265358979323846;
	KT1_CHECK(GunSolution(50, 40, 5, 0, 1e30, 0, 0, 180) == SOL_OUTSIDE_MAX_RANGE);
	KT1_CHECK(GunSolution(5, 40, 5, 0, 1e30, 0, 0, 180) == SOL_INSIDE_MIN_RANGE);     // inclusive
	KT1_CHECK(GunSolution(20, 40, 5, 12, 10, 0, 0, 180) == SOL_OUTSIDE_MAX_RANGE);   // height gap
	KT1_CHECK(GunSolution(20, 40, 5, -12, 10, 0, 0, 180) == SOL_OUTSIDE_MAX_RANGE);
	KT1_CHECK(GunSolution(20, 40, 5, 0, 1e30, PI, 0, 180) == SOL_AVAILABLE);          // 180: no arc check
	KT1_CHECK(GunSolution(20, 40, 5, 0, 1e30, PI / 2, 0, 45) == SOL_NO_SOLUTION);     // 90 deg off, arc 45
	KT1_CHECK(GunSolution(20, 40, 5, 0, 1e30, PI / 6, 0, 45) == SOL_AVAILABLE);
	KT1_CHECK(GunSolution(20, 40, 5, 0, 1e30, PI, 180, 30) == SOL_AVAILABLE);         // rear arc
	KT1_CHECK(GunSolution(20, 40, 5, 0, 1e30, 1.9 * PI, 0, 30) == SOL_AVAILABLE);     // wraps to -0.1 pi
}

KT1_CASE("TGT-UNPACK-SKIP", "PARITY FindBestEnemy: a NeedUnpack unit keeps only available solutions") {
	KT1_CHECK(UnpackKept(SOL_AVAILABLE, true));
	KT1_CHECK(!UnpackKept(SOL_INSIDE_MIN_RANGE, true));
	KT1_CHECK(!UnpackKept(SOL_OUTSIDE_MAX_RANGE, true));
	KT1_CHECK(UnpackKept(SOL_NO_SOLUTION, false));
}

KT1_CASE("TGT-PICK-CURRENT", "PARITY FindBestEnemy: the present target holds against a nearer one of its rank, not a better rank") {
	Candidate cur{5, 1, 400.0, false, SOL_AVAILABLE};
	Candidate nearer{9, 1, 100.0, false, SOL_AVAILABLE};
	Candidate better{11, 0, 900.0, false, SOL_AVAILABLE};
	KT1_CHECK(!BetterPick(nearer, cur, 5));     // the present target, once best, stays
	KT1_CHECK(BetterPick(cur, nearer, 5));      // and is taken over a nearer one
	KT1_CHECK(BetterPick(better, cur, 5));      // a better rank still wins
	KT1_CHECK(BetterPick(nearer, cur, -1));     // no present target: distance
	Candidate other{12, 1, 50.0, false, SOL_AVAILABLE};
	KT1_CHECK(BetterPick(other, nearer, 5));    // between two others, distance
}

KT1_CASE("TGT-FIRE-INTO-HILL", "RR-14: a weapon with a target or an order fires into a hill; its friendly-fire flags stay") {
	constexpr int FRIENDLY = 2, NEUTRAL = 8, GROUND = 64;
	KT1_CHECK(ShotIgnoresGround(false, 17));    // its own pick
	KT1_CHECK(ShotIgnoresGround(true, -1));     // a player's order: the pick is cleared then
	KT1_CHECK(!ShotIgnoresGround(false, -1));   // idle: it asks before it takes anything
	int saved = -1;
	const int held = GroundAvoidFlags(FRIENDLY | NEUTRAL, GROUND, true, saved);
	KT1_CHECK(held == (FRIENDLY | NEUTRAL | GROUND));
	KT1_CHECK(GroundAvoidFlags(held, GROUND, true, saved) == held && saved == (FRIENDLY | NEUTRAL));   // a second time changes nothing
	KT1_CHECK(GroundAvoidFlags(held, GROUND, false, saved) == (FRIENDLY | NEUTRAL) && saved == -1);
	// a weapon whose definition never asks about the ground keeps its bit when the target is gone
	const int def = GroundAvoidFlags(GROUND | NEUTRAL, GROUND, true, saved);
	KT1_CHECK(def == (GROUND | NEUTRAL) && saved == -1);
	KT1_CHECK(GroundAvoidFlags(def, GROUND, false, saved) == def);
}
