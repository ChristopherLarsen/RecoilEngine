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

#include "FormationLayout.h"

namespace KT1::Core::Formations {

// frm_formations.lua moving[u]: one held member (the Lua's m)
struct HoldRecord {
	Num x = 0, z = 0;              // the slot, elmos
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
	Num slowest = 0;
	template<class A> void Walk(A& a) {
		a(x, z, fx, fz, front, queued, order, capped, capPending, retries, retryAt, settledSet, settled, boostSet, boost, group, slowest);
	}
};

// frm_formations.lua grp: the ids in slot order and the route direction
void RouteDirection(std::span<const Member> members, Num x, Num z, Num& dx, Num& dz);

// GG.Frm.Move: FRM-004 R3 speed cap for one slot
bool CapOnMove(bool travel, int32_t slots, bool fly, Num slowest, Num speed);

// AllowCommand: does an order to a held member end its hold? `ends`: ENDS[cmd] or a build order (cmd < 0);
// `positional`: a move, fight, patrol or attack-move with a point. `player`: playerID >= 0. The rule skips its own
// orders (the Lua's `issuing`).
bool OrderEndsHold(bool ends, bool positional, Num px, Num pz, const HoldRecord& m, Num mu, bool player);

// GameFrame lag boost (FRM-001 v7 R10): the lag of one member along the route, map units
Num Lag(const HoldRecord& m, Num ux, Num uz, Num dx, Num dz, Num mu);
// the speed it wants: sum and n over the group's capped members in slot order
Num LagWant(Num lag, Num sum, int32_t n, Num slowest, Num ownSpeed);

// GameFrame at rest
Num OffSlot(const HoldRecord& m, Num ux, Num uz);
bool OnSlot(Num off, Num mu);
bool Stopped(Num vx, Num vz);
enum class RestStep : uint8_t { None, Retry, Turn, OtherOrder };
// none: no live order queued; firstIsOwn: the queue's first order is m.order, a move or the waypoint step
RestStep AtRest(const HoldRecord& m, bool none, bool stopped, Num off, Num mu, bool hasQueue, bool firstIsOwn);
// a retry is due at frame f (sets retries and retryAt)
bool RetryDue(HoldRecord& m, int32_t f, int32_t fps);
// the retry: true: the waypoint step to the slot; false: the back point (out), then the slot
bool RetryByWaypoint(Num off, Num mu);
void BackPoint(const HoldRecord& m, Num mu, Num& bx, Num& bz);
// the next heading (radians) towards `want` from `have` at the def's turn rate (COB units per frame)
Num TurnStep(Num want, Num have, Num turnRate);
// once the heading is the facing: true when the hold ends (kept 10 s against a neighbour's push)
bool SettleEnds(HoldRecord& m, int32_t f, int32_t fps);

} // namespace KT1::Core::Formations

#endif
