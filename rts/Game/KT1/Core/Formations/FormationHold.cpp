/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Formations core: the hold of LuaRules/Gadgets/frm_formations.lua (FormationHold.h). No engine include.

#include "FormationHold.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "Game/KT1/Core/Common/PerStep.h"

namespace KT1::Core::Formations {

namespace {

constexpr Num REWRITE_MU = 4;                            // DESIGN (frm_formations.lua REWRITE, 2026-10-27): 4 map units
constexpr Num PLACE_BAND = 2;                            // DESIGN (FRM-001 v8 R12, R13): a member within this many map units of its place is at it
constexpr Num PLACE_DEPTH = 2;                           // DESIGN (FRM-001-H, J): half a default slot (4): a travelling rank's depth either way
constexpr Num FAR = 20;                                  // DESIGN (FRM-001 v8 R14): "far" as case O and the pack's waiting_share note give it (over 20 behind); no threshold measured
constexpr Num TRAIL = 6;                                 // DESIGN (FRM-001 v10 R16): a faster member over this many map units behind trails the front
constexpr Num ON_SLOT_MU = 1;                            // DESIGN (2026-11-12, ON_SLOT 1.0 * MU)
constexpr Num STOPPED_SQ = static_cast<Num>(1e-4);       // DESIGN (frm_formations.lua `vx * vx + vz * vz < 1e-4`), elmos a step of 30 a second
constexpr int32_t MAX_RETRIES = 10;                      // DESIGN (frm_formations.lua `< 10`)
constexpr Num WAYPOINT_MU = 4;                           // DESIGN (frm_formations.lua `off <= 4 * MU`)
constexpr Num BACK_MU = 3;                               // DESIGN (frm_formations.lua `3 * MU` in front or behind)
constexpr int32_t SETTLE_S = 10;                         // DESIGN (frm_formations.lua `10 * FPS`)
constexpr Num COB_FULL_TURN = 65536;                     // PARITY:engine COB angle units per turn (frm_formations.lua)
constexpr Num PI = static_cast<Num>(3.14159265358979323846);   // PARITY:Lua math.pi as the float LUA_NUMBER
constexpr Num TWO = 2;   // DESIGN: halving (a midpoint), as frm_formations.lua

Num LuaMin(Num a, Num b) { return (b < a) ? b : a; }
Num LuaMax(Num a, Num b) { return (b > a) ? b : a; }

} // namespace

void RouteDirection(std::span<const Member> members, Num x, Num z, Num& dx, Num& dz) {
	Num cx = 0, cz = 0;
	const Num n = static_cast<Num>(members.size());
	for (const Member& m: members) {
		cx = cx + m.x / n;
		cz = cz + m.z / n;
	}
	const Num rl = std::sqrt((x - cx) * (x - cx) + (z - cz) * (z - cz));
	dx = rl > 1 ? (x - cx) / rl : 0;
	dz = rl > 1 ? (z - cz) / rl : 0;
}

bool CapOnMove(bool travel, int32_t slots, bool /*fly*/, Num pace, Num speed) {
	// MOV-012 v7: fliers are capped too (the rule's SetSpeed now accepts SupCom aircraft)
	return travel && slots > 1 && pace < speed;   // FRM-002 v2: counted per layer by the caller, either layer caps
}

bool OrderEndsHold(bool ends, bool positional, Num px, Num pz, const HoldRecord& m, Num mu, bool player) {
	if (!ends) return false;
	const Num rewrite = REWRITE_MU * mu;
	const bool far = positional && (px - m.x) * (px - m.x) + (pz - m.z) * (pz - m.z) > rewrite * rewrite;
	return far || player;   // Reference 2026-11-10 item 2: any player order ends it
}

bool RunsSlot(bool own, Num px, Num pz, const HoldRecord& m, Num mu) {
	const Num rewrite = REWRITE_MU * mu;
	return own && (px - m.x) * (px - m.x) + (pz - m.z) * (pz - m.z) <= rewrite * rewrite;
}

bool QueuedBehind(bool shift, bool runs, bool onSlot) { return shift && runs && !onSlot; }

bool HoldPassed(bool slotInQueue, bool hasQueue, bool firstInternal, bool firstPoint, bool firstIsOwn) {
	return hasQueue && !slotInQueue && !firstInternal && (firstPoint || !firstIsOwn);
}

bool FirstIsOwn(int32_t front, int32_t held, int32_t move, int32_t waypoint, int32_t fight, int32_t amove, int32_t attack) {
	if (front == attack) return true;   // 11-049: a plain attack keeps the hold while the member fights (FormAttack)
	if (front == held || front == move || front == waypoint) return true;
	return (held == fight || held == amove) && (front == fight || front == amove);
}

bool SameFormationLayer(int32_t a, int32_t b, bool attackingA, bool attackingB) {
	return a > 0 && a == b && !attackingA && !attackingB;
}

Num Lag(const HoldRecord& m, Num ux, Num uz, Num dx, Num dz, Num mu) { return LagTo(m.x, m.z, ux, uz, dx, dz, mu); }

Num PlaceOffset(Num off) { return LuaMax(-PLACE_DEPTH, LuaMin(PLACE_DEPTH, off)); }

Num LagTo(Num px, Num pz, Num ux, Num uz, Num dx, Num dz, Num mu) {
	return ((px - ux) * dx + (pz - uz) * dz) / mu;
}

Num GroupPace(Num slowest, const SpeedValues& v) { return slowest * v.paceFactor; }

Num LawWant(Num lag, Num refLag, Num slowest, Num ownSpeed, bool fly) {
	const Num gain = fly ? LAW_GAIN_AIR : LAW_GAIN_GROUND;
	const Num scale = 1 + LAW_SHARE * std::clamp(gain * (lag - refLag), LAW_AHEAD, LAW_BEHIND);
	return std::min(ownSpeed, scale * slowest * LAW_PACE);
}

Num OwnPathWant(Num slowest, Num ownSpeed) { return std::min(ownSpeed, LAW_OWN_PATH * slowest * LAW_PACE); }

Num TravelWant(Num lag, Num refLag, Num cappedSlowest, Num ownSpeed, bool fly, const HoldRecord& held, const SpeedValues& speed) {
	// FRM-001 R10: at full pace CapOnMove leaves the slowest members uncapped. A correction based on the
	// faster subset's midpoint would drive that subset away from the members setting the group's pace.
	const Num pace = GroupPace(held.slowest, speed);
	if (held.slowest > 0 && pace >= held.slowest) return std::min(ownSpeed, pace);
	return LawWant(lag, refLag, cappedSlowest, ownSpeed, fly);
}

Num LayerPaceBase(Num ownSpeed, Num heldSlowest) { return heldSlowest > 0 ? std::min(ownSpeed, heldSlowest) : ownSpeed; }

Num MedianLag(std::vector<Num> lags) {
	if (lags.empty()) return 0;
	std::sort(lags.begin(), lags.end());
	return lags[(lags.size() - 1) / 2];
}

Num MidpointLag(std::span<const Num> lags) {
	if (lags.empty()) return 0;
	Num lo = lags[0], hi = lags[0];
	for (const Num v: lags) {
		if (v < lo) lo = v;
		if (v > hi) hi = v;
	}
	return (lo + hi) / TWO;
}

bool SlowestFar(Num excess) { return excess > FAR; }

bool Trails(Num lag, Num median, bool faster) { return faster && lag - median > TRAIL; }

bool BackupWanted(Num ownSpeed, Num slowestSpeed, Num excess, bool kindBacks, Num elapsed, const SpeedValues& v) {
	return kindBacks && v.backupDistance > 0 && v.backupPeakShare > 0 && elapsed < v.backupEndS && ownSpeed > slowestSpeed && excess > FAR;
}

bool NearerPlace(Num a, Num b, Num place) {
	const Num da = a < place ? place - a : a - place, db = b < place ? place - b : b - place;
	return da < db;
}

Num MemberExcess(Num lag, bool isSlowest, Num median, Num slowestLag) {
	// as far back as a far slowest member, or further: behind its own place (R13), not part of the formed group that waits (R14)
	const bool trailing = SlowestFar(slowestLag - median) && lag >= slowestLag - PLACE_BAND;
	return (isSlowest || trailing) ? lag - median : lag - LuaMax(median, slowestLag);
}

Num PlaceWant(Num excess, bool slowestFar, bool isSlowest, Num pace, Num ownSpeed, const SpeedValues& v, bool trailed) {
	if (excess > PLACE_BAND || (slowestFar && isSlowest)) return ownSpeed;        // R13: behind its place, at its own top speed
	if (slowestFar) return LuaMin(ownSpeed, pace * v.waitingShare);               // R14: the formed part waits, slower than R12
	if (excess < -PLACE_BAND || trailed) return LuaMin(ownSpeed, pace * v.aheadShare);   // R12: ahead of its place; R16: faster members closing from behind
	return LuaMin(ownSpeed, pace);                                                 // R11: at its place
}

Num OffSlot(const HoldRecord& m, Num ux, Num uz) {
	return std::sqrt((ux - m.x) * (ux - m.x) + (uz - m.z) * (uz - m.z));
}

bool OnSlot(Num off, Num mu) { return !(off > ON_SLOT_MU * mu); }

bool Stopped(Num vx, Num vz, int32_t fps) { return vx * vx + vz * vz < PerStep::SpeedSq(STOPPED_SQ, fps); }

RestStep AtRest(const HoldRecord& m, bool none, bool stopped, Num off, Num mu, bool hasQueue, bool firstIsOwn) {
	if (none && stopped && !OnSlot(off, mu) && m.retries < MAX_RETRIES) return RestStep::Retry;
	if (none && stopped) return RestStep::Turn;
	if (!m.queued && hasQueue && !firstIsOwn) return RestStep::OtherOrder;
	return RestStep::None;
}

bool QueuedCapDue(bool capPending, size_t queued, bool atFront) { return capPending && (queued <= 1 || atFront); }

bool RetryDue(HoldRecord& m, int32_t f, int32_t fps) {
	if (f < m.retryAt) return false;
	m.retries = m.retries + 1;
	m.retryAt = f + fps;   // DESIGN: at most once a second
	return true;
}

bool RetryByWaypoint(Num off, Num mu) { return off <= WAYPOINT_MU * mu; }

void BackPoint(const HoldRecord& m, Num mu, Num& bx, Num& bz) {
	const Num side = m.front ? 1 : -1;
	bx = m.x + side * m.fx * BACK_MU * mu;
	bz = m.z + side * m.fz * BACK_MU * mu;
}

Num TurnStep(Num want, Num have, Num turnRate) {
	const Num diff = DetMath::Mod(want - have + PI, TWO * PI) - PI;
	const Num step = LuaMax(1, turnRate) * TWO * PI / COB_FULL_TURN;   // radians per frame
	if (std::fabs(diff) <= step) return want;
	return have + (diff > 0 ? step : -step);
}

bool SettleEnds(HoldRecord& m, int32_t f, int32_t fps) {
	if (!m.settledSet) {
		m.settledSet = true;
		m.settled = f;
	}
	return f - m.settled > SETTLE_S * fps;
}

bool AttackLeavesLane(bool ownTarget, bool isLead, bool leadPresent, bool leadTarget) {
	return ownTarget && (isLead || !leadPresent || leadTarget);
}

LaneStep LaneStepOf(bool capped, bool capPending, bool attacking, bool offSlotMoving) {
	if (capped) return attacking ? LaneStep::Leave : LaneStep::Keep;
	if (capPending || attacking) return LaneStep::Out;
	return offSlotMoving ? LaneStep::Rejoin : LaneStep::Out;
}

LaneStep LaneStepOf(const HoldRecord& m, bool attacking, Num x, Num z, Num vx, Num vz, Num mu, int32_t fps) {
	const bool resume = !m.capped && m.slowest > 0 && !Stopped(vx, vz, fps) && !OnSlot(OffSlot(m, x, z), mu);
	return LaneStepOf(m.capped, m.capPending, attacking, resume);
}

} // namespace KT1::Core::Formations
