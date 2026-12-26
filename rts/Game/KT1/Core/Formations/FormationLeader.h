/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: one leader finds the path of a formation move, the others steer to places that move with it (FRM-006). No engine include.

#ifndef KT1_CORE_FORMATIONS_FORMATION_LEADER_H
#define KT1_CORE_FORMATIONS_FORMATION_LEADER_H

#include <algorithm>
#include <cstdint>
#include <map>
#include <span>
#include <vector>

#include "FormationHold.h"

namespace KT1::Core::Formations {

constexpr Num LEAD_STEP_S = 0.1f;           // PARITY: the places are laid again every tick of the original
constexpr Num LEAD_LOOK_AHEAD = 20;         // PARITY: map units, at most, from the leader to the point it steers for (R3)
constexpr Num AIM_REACH = 50;               // PARITY: map units, the farthest point of its route the leader steers for
constexpr Num AIM_RENEW = 0.5f;             // PARITY: chosen again within this share of the distance it was chosen at
constexpr Num AIM_CHECK_S = 0.7f;           // PARITY: and looked at again this often
constexpr Num LEAD_ARRIVED = 5;             // PARITY: map units from its own slot where the leader has arrived (R3)
constexpr Num PLACE_SMOOTH = 0.1f;          // PARITY: the new place's share, each step (R3)
constexpr Num TURN_KEEP = 0.94f;            // PARITY: the kept share of the turn at the leader (R3)
constexpr Num TURN_KEEP_FAR = 0.05f;        // PARITY: and this much more at the member farthest from it
constexpr Num TURN_MIN_SPAN = 0.001f;       // PARITY: the least farthest distance, map units
constexpr Num PROBE_REACH = 10;             // PARITY: map units a follower looks ahead (R4)
constexpr int32_t PROBE_STEPS = 13;         // PARITY: steps between two looks, 1.3 s (R4)
constexpr Num OWN_PATH_S = 10;              // PARITY: on its own path before it tries its place again (R5)
constexpr Num STALL_S = 3;                  // DESIGN: a follower that has not moved this long is blocked
constexpr Num STALL_MOVED = 1;              // DESIGN: map units that count as moving
constexpr Num STALL_LAG = 2;                // DESIGN: map units off its place before a stop counts as blocked
constexpr Num WAIT_GIVE_UP_S = 8;           // DESIGN: a leg does not wait for a member that has not moved this long
constexpr Num ROAM_MOVED = 5;               // DESIGN: map units; a member that keeps moving but stays this near one spot gets nowhere
constexpr Num ROAM_GIVE_UP_S = 30;          // DESIGN: seconds; a leg does not wait for one that got nowhere this long, the original does   KT1 lint: allow frame-literal seconds
constexpr Num FORMED_SIZES = 2;             // PARITY: in formation within this many of the unit's size (R9)
constexpr Num FORMED_SPEED_S = 0.25f;       // PARITY: or this many seconds at its top speed (R9)
constexpr Num FORMED_FACING = 0.95f;         // PARITY:faf-re CAiFormationInstance.cpp:4021: the least cosine between the unit and the formation's facing

struct Flat { Num x = 0, z = 0; };

struct LeadState {                          // a formation move's leader, by group
	bool form = false;                      // moves in formation: a click's units each go their own way
	std::map<int32_t, int32_t> priority;    // by unit: its leader priority (R1)
	bool arrived = false;                   // the leader is at its slot: the others finish at their own (R3)
	int32_t follows = 0;                    // an air group over a ground group: that group, whose leader it uses (R1); 0 none
	bool formed = false;                    // every member has reached its slot: the leg is over (R10)
	Num reach = 0;                          // elmos from its place that count as there, a ground group's (R9); worked out each leader step
	std::vector<int32_t> counted;           // members this leg no longer waits for: gone on, or aircraft that have been at their places
	template<class A> void Walk(A& a) {
		a(form, priority, arrived, follows, formed, counted);
		a.Since(11, reach);   // DESIGN: FormationState.h SAVE_VERSION
	}
	void NewLeg() {
		arrived = formed = false;
		counted.clear();
	}
	// kept in id order: a 2,000-strong air group asks this for every member each step, so it must not be a scan
	bool Counted(int32_t id) const { return std::binary_search(counted.begin(), counted.end(), id); }
	void Count(int32_t id) {
		const auto at = std::lower_bound(counted.begin(), counted.end(), id);
		if (at == counted.end() || *at != id) counted.insert(at, id);
	}
};
// R3: the point the leader steers for, by group. The route's points lie a square apart near the unit, so its next one is only one or two
// map units off: places laid from it fall behind their members (a place trails its goal by nine steps of the leader's way) and jump at
// every point passed. The original's leader steers for the farthest point of its route in a straight clear line and keeps that one
// until half the way to it is done.
struct LeadAim {
	int32_t unit = -1;                      // the leader it is for
	Num x = 0, z = 0;                       // elmos
	Num dist = 0;                           // elmos: how far off it was when chosen
	int32_t checkAt = 0;                    // frame
	template<class A> void Walk(A& a) { a(unit, x, z, dist, checkAt); }
	bool Due(int32_t leader, Flat at, int32_t frame) const;
	void Take(int32_t leader, Flat at, Flat aim, int32_t frame);
};
struct Follower {                           // by unit
	bool placeSet = false;
	Num x = 0, z = 0;                       // its place, smoothed, elmos
	bool headed = false;
	Num heading = 0;                        // how far its offset is turned with the leader, radians
	Num lag = 0;                            // map units to its unsmoothed place (R6)
	int32_t ownUntil = 0;                   // frame: on its own path until then (R5); 0 not
	bool stillSet = false;
	Num stillX = 0, stillZ = 0;             // where it last moved to
	int32_t stillAt = 0;                    // and when, frame
	Num roamX = 0, roamZ = 0;               // the same for a move of ROAM_MOVED; set with stillSet
	int32_t roamAt = 0;
	int32_t foughtAt = 0;                   // frame: it last fought; standing to fight is not being stuck
	template<class A> void Walk(A& a) { a(placeSet, x, z, headed, heading, lag, ownUntil, stillSet, stillX, stillZ, stillAt, roamX, roamZ, roamAt, foughtAt); }

	// the place moves on towards `goal`; the first is the goal itself
	void MovePlace(Flat goal);
	// `error`: the leader's hull against the formation's facing, radians in [-pi, pi]; `share`: this member's distance from
	// the leader over the farthest member's. The first step of a move has no turn.
	void Turn(Num error, Num share);
	// notes where the unit is; the frames since it last moved
	int32_t Still(Num ux, Num uz, int32_t frame, Num mu);
	// R10: a leg waits for it no longer: it has stood for WAIT_GIVE_UP_S, or got nowhere for ROAM_GIVE_UP_S
	bool GivenUp(int32_t frame) const;
	// the leader has arrived or the unit has left: nothing of the moving place stays
	void DropPlace() { placeSet = headed = false; heading = 0; lag = 0; }
};

Num Dist(Flat a, Flat b);
// R3: the farthest of the route's points (nearest first, elmos) within `reach` that `clear` reaches in a straight line, else the nearest
template<class L> Flat FarthestClear(std::span<const Flat> route, Flat at, Num reach, const L& clear) {
	for (size_t k = route.size(); k > 1; --k) {
		if (Dist(at, route[k - 1]) <= reach && clear(route[k - 1])) return route[k - 1];
	}
	return route.empty() ? at : route.front();
}
// R6: a follower on a path of its own has a fixed share of the group's speed (OwnPathWant). The leader never does: it slows while the
// others trail.
inline bool FixedShare(bool leads, bool ownPath) { return ownPath && !leads; }
// `v` cut to at most `len`
Flat ClampLength(Flat v, Num len);
// the point on the map nearest `p`; `last`: the map's far corner, elmos. A place beside a leader at the edge can lie outside.
Flat ClampToMap(Flat p, Flat last);
// the offset turned by a heading whose sine and cosine these are (a heading is atan2(x, z))
Flat TurnOffset(Flat offset, Num s, Num c);
// R1: the highest priority among the units `living` accepts, ties to the lowest id; -1 none
template<class L> int32_t NextLeader(const std::map<int32_t, int32_t>& priority, const L& living) {
	int32_t best = -1, bestPriority = 0;
	for (const auto& [id, p]: priority) {
		if ((best != -1 && p <= bestPriority) || !living(id)) continue;
		best = id;
		bestPriority = p;
	}
	return best;
}
// R9: how near its slot a unit is in formation; `size` and the result in elmos, `speed` elmos a second
Num FormedRadius(Num size, Num speed);
// R9: turned the formation's way (both flat and of length 1); a formation without a facing asks for none
bool FormedFacing(Flat unit, Flat formation);
// R4: this unit's turn to look ahead; `step` counts the leader steps
inline bool ProbeDue(int32_t unit, int32_t step) { return unit % PROBE_STEPS == step % PROBE_STEPS; }

} // namespace KT1::Core::Formations

#endif
