/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Formations core (LUA-FREE S15): the formation hold of LuaRules/Gadgets/frm_formations.lua - the record each held
// member keeps, and the decisions and maths of its call-ins (AllowCommand, GameFrame): which order ends the hold, the
// FRM-004 R3 speed cap, the lag boost, the retry of a slot and the turn at rest. Pure; the rule (Rules/Formations)
// reads the unit and gives the orders. No engine include, no trig: the rule hands in the angles it reads (atan2 is the
// engine's synced math).
//
// Every `x ^ 2` of the Lua is pow(x, 2): the square of a float is exact in double, so it rounds to the float x * x.

#ifndef KT1_CORE_FORMATIONS_FORMATION_HOLD_H
#define KT1_CORE_FORMATIONS_FORMATION_HOLD_H

#include <cstdint>
#include <span>
#include <vector>

#include "FormationLayout.h"
#include "RowStart.h"

namespace KT1::Core::Formations {

// frm_formations.lua moving[u]: one held member (the Lua's m)
struct HoldRecord {
	Num x = 0, z = 0;              // the slot, elmos
	Num across = 0, behind = 0;    // the slot's stored offset from the group centre, map units (FRM-001 v10)
	Num fx = 0, fz = 1;            // the facing
	bool front = false;
	bool queued = false;           // Shift: the formation order was queued
	int32_t order = 0;             // the command each slot was given (engine command id)
	bool capped = false;
	bool capPending = false;       // the Lua's capPending (its value is `slowest`)
	int32_t retries = 0;
	int32_t retryAt = 0;           // frame
	bool settledSet = false;
	int32_t settled = 0;           // frame
	bool boostSet = false;
	Num boost = 0;
	int32_t group = -1;            // the group record's index (the Lua's grp table)
	Num slowest = 0;               // positive for pace-matched travel, retained while fighting
	RowStart start;                // MO2b: its wait for its row's turn
	template<class A> void Walk(A& a) {
		a(x, z, across, behind, fx, fz, front, queued, order, capped, capPending, retries, retryAt, settledSet, settled, boostSet, boost, group, slowest);
		a.Since(9, start);   // DESIGN: FormationState.h SAVE_VERSION
	}
};

// frm_formations.lua grp: the ids in slot order and the route direction
void RouteDirection(std::span<const Member> members, Num x, Num z, Num& dx, Num& dz);

// GG.Frm.Move: FRM-004 R3 speed cap for one slot; `pace` is the group pace (FRM-001 v8 R11). `fly` is kept for the
// call sites; MOV-012 v7 caps aircraft too
// GG.Frm.Move: FRM-004 R3 speed cap for one slot; `pace` is the group pace (FRM-001 v8 R11). `slots` is
// the count in the unit's own layer (FRM-002 v2); `fly` no longer excludes it (either layer may cap)
bool CapOnMove(bool travel, int32_t slots, bool fly, Num pace, Num speed);

// AllowCommand: does an order to a held member end its hold? `ends`: ENDS[cmd] or a build order (cmd < 0);
// `positional`: a move, fight, patrol or attack-move with a point. `player`: playerID >= 0. The rule skips its own
// orders (the Lua's `issuing`).
bool OrderEndsHold(bool ends, bool positional, Num px, Num pz, const HoldRecord& m, Num mu, bool player);
// A queued order to (px, pz) is the hold's own slot order: of the hold's kind (`own`: FirstIsOwn, no attack) and at the slot
// or where the game rewrote it to. A patrol start laid at the queue's tail has the slot's point but not its kind.
bool RunsSlot(bool own, Num px, Num pz, const HoldRecord& m, Num mu);
// The original's unit is in the formation of its front order only: an order queued behind a hold still under way (`runs`)
// leaves the hold alone. One of the hold's kind at the slot (`onSlot`) may take the slot's order back: it ends the hold.
bool QueuedBehind(bool shift, bool runs, bool onSlot);
// The slot's order is done and the player's next order is at the front: the unit has left the formation. The hold's internal
// steps and a plain attack (11-049) are no such order. `firstPoint`: a positional order.
bool HoldPassed(bool slotInQueue, bool hasQueue, bool firstInternal, bool firstPoint, bool firstIsOwn);
// The unit is on its way: its slot's order is the front one (`onSlotOrder`: RunsSlot of the front order), no internal step, and no
// queued hold waits behind it (`next`; a patrol's next leg is one). The frame's look at the hold (Formations::Rest) then does
// nothing, but that off its slot it is no longer settled.
inline bool Underway(const HoldRecord& m, bool next, bool firstInternal, bool onSlotOrder) {
	return onSlotOrder && !firstInternal && !next && !m.capPending && !m.start.Waits();
}

// FRM-005 v1: do two units share a formation lane? `a`/`b` are hold groups (issued from 1; absent is -1, never shared);
// an attacking unit shares no lane
bool SameFormationLayer(int32_t a, int32_t b, bool attackingA, bool attackingB);
// 03-036 (CAiFormationInstance lane membership): a capped member that starts attacking leaves its lane: its cap and
// lane facts are dropped (the hold stays) so it is free to fight; a loose member re-joins (re-capped) once its target
// clears and it moves off its slot. What one Lags pass does with a held member:
enum class LaneStep { Keep, Leave, Rejoin, Out };
// FRM-A2 (CUnitAttackTargetTask, HasFormationLeadDesiredTarget): the lead leaves on its own target; a follower with a target
// waits until the lead has one too. A lead that is absent (dead, gone) no longer holds followers back.
bool AttackLeavesLane(bool ownTarget, bool isLead, bool leadPresent, bool leadTarget);
LaneStep LaneStepOf(bool capped, bool capPending, bool attacking, bool offSlotMoving);
LaneStep LaneStepOf(const HoldRecord& m, bool attacking, Num x, Num z, Num vx, Num vz, Num mu, int32_t fps);

// The lag of one member along the route (what is left to its slot), map units
Num Lag(const HoldRecord& m, Num ux, Num uz, Num dx, Num dz, Num mu);
// The same to a point (px, pz): map units along the route (dx, dz) from the unit to it
Num LagTo(Num px, Num pz, Num ux, Num uz, Num dx, Num dz, Num mu);
// A slot's offset along the route from the group's slot centre (map units), held to a rank's depth either way
Num PlaceOffset(Num off);
// FRM-001 v8 R11: the group pace, a share of the slowest member's top speed
Num GroupPace(Num slowest, const SpeedValues& v);
// The group's place along the route: the median of its members' lags (the lower middle one of an even count)
Num MedianLag(std::vector<Num> lags);
// The group's reference lag for the speed law: the midpoint (smallest + largest) / 2 of the members' lags; 0 for none
Num MidpointLag(std::span<const Num> lags);
// FRM-001 v8 R12 to R14: the speed one member wants. `excess`: its lag less the group's (map units, > 0 behind its place);
// `slowestFar`: the group's slowest member is more than FAR behind its place; `isSlowest`: this member is that one;
// `trailed`: a faster member trails the group (R16), so a member not behind its place slows.
Num PlaceWant(Num excess, bool slowestFar, bool isSlowest, Num pace, Num ownSpeed, const SpeedValues& v, bool trailed = false);
// MOV-PAR M-10 (parity plan 3): the original's continuous speed law. The group speed is the slowest top speed times
// LAW_PACE; each member goes at scale x that, scale = 1 + LAW_SHARE x clamp(gain x (its lag - the reference lag), LAW_AHEAD, LAW_BEHIND)
// (lags in map units, > 0 behind), never above its own top speed. gain: LAW_GAIN_GROUND or LAW_GAIN_AIR.
constexpr Num LAW_PACE = 0.85;         // PARITY:faf-re CAiFormationInstance.cpp:3017
constexpr Num LAW_OWN_PATH = 0.85;     // PARITY:faf-re CAiFormationInstance.cpp:3684-3722: a member on a path of its own, over the group speed
constexpr Num LAW_SHARE = 0.1;         // PARITY:faf-re CAiFormationInstance.cpp:3684-3722, as the next four
constexpr Num LAW_GAIN_GROUND = 4;
constexpr Num LAW_GAIN_AIR = 1.5;
constexpr Num LAW_AHEAD = -5;
constexpr Num LAW_BEHIND = 20;
Num LawWant(Num lag, Num refLag, Num slowest, Num ownSpeed, bool fly);
Num OwnPathWant(Num slowest, Num ownSpeed);
// The lag loop visits capped members only. If the pace setter is already at top speed it is absent from that sample.
Num TravelWant(Num lag, Num refLag, Num cappedSlowest, Num ownSpeed, bool fly, const HoldRecord& held, const SpeedValues& speed);
// DS-000049: a member's pace base in the law: its own top speed, clamped to the merged slowest held on it (the original
// gives both merged layers one group speed). 0 held means no merged value.
Num LayerPaceBase(Num ownSpeed, Num heldSlowest);
// R16: a member faster than the group's slowest, far enough behind the median lag to hold the front back
bool Trails(Num lag, Num median, bool faster);
bool SlowestFar(Num excess);
// FRM-001 v9 R15: a member faster than the slowest, more than FAR behind its place, of a kind that causes the back-up (X4
// open: a def may opt out), makes the formed part move back while `elapsed` (seconds since the order) is before the end
bool BackupWanted(Num ownSpeed, Num slowestSpeed, Num excess, bool kindBacks, Num elapsed, const SpeedValues& v);
// Of two members of the same top speed: is lag a nearer the place than lag b (the group's slowest of equals)
bool NearerPlace(Num a, Num b, Num place);
// A member's excess for PlaceWant: the slowest member's lag less the median; any other's lag less the further back of the
// median and the slowest member (while the slowest is behind, the others' places are set by it: they are ahead, R12, R14),
// except one trailing level with or behind a far slowest member: its lag less the median (R13; AI-005-F, L17085)
Num MemberExcess(Num lag, bool isSlowest, Num median, Num slowestLag);

// GameFrame at rest
Num OffSlot(const HoldRecord& m, Num ux, Num uz);
bool OnSlot(Num off, Num mu);
bool Stopped(Num vx, Num vz, int32_t fps);   // the velocity in elmos a step
enum class RestStep : uint8_t { None, Retry, Turn, OtherOrder };
// none: no live order queued; firstIsOwn: the queue's first order is m.order, a move or the waypoint step
RestStep AtRest(const HoldRecord& m, bool none, bool stopped, Num off, Num mu, bool hasQueue, bool firstIsOwn);
// 11-048: the queue's first order belongs to the hold: the held order, a move, the waypoint step, or the game's
// attack-move that an armed member's fight order is rewritten to (FRM-001 R5: the group keeps its ranks)
// 11-049: a plain attack is the hold's own too (FormAttack: the member fights while it keeps formation); an area
// attack is not, and still ends the hold
bool FirstIsOwn(int32_t front, int32_t held, int32_t move, int32_t waypoint, int32_t fight, int32_t amove, int32_t attack);
// a queued order's pace cap goes on once the order is the unit's own: the last one left, or at the front (DS-000128)
bool QueuedCapDue(bool capPending, size_t queued, bool atFront);
// a retry is due at frame f (sets retries and retryAt)
bool RetryDue(HoldRecord& m, int32_t f, int32_t fps);
// Rest looks only at the first two commands. An internal attack over a patrol's
// internal fight can hide the whole route. A retry can replace the queue, so
// check it before spending a try. No extra scan on the ordinary march path.
template<class Queue> bool RetryFromQueue(HoldRecord& m, int32_t f, int32_t fps, const Queue& q) {
	if (f < m.retryAt) return false;
	for (const auto& order: q)
		if (!order.IsInternalOrder()) return false;
	return RetryDue(m, f, fps);
}
// the retry: true: the waypoint step to the slot; false: the back point (out), then the slot
bool RetryByWaypoint(Num off, Num mu);
void BackPoint(const HoldRecord& m, Num mu, Num& bx, Num& bz);
// the next heading (radians) towards `want` from `have` at the def's turn rate (COB units per frame)
Num TurnStep(Num want, Num have, Num turnRate);
// once the heading is the facing: true when the hold ends (kept 10 s against a neighbour's push)
bool SettleEnds(HoldRecord& m, int32_t f, int32_t fps);

} // namespace KT1::Core::Formations

#endif
