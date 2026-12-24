/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move Priority: the original's unit priority rules (03-023).

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/Priority.h"

using namespace KT1::Core::Move;

namespace {
PriorityFacts Unit(std::uint32_t id, float x, float z, float dirX, float dirZ)
{
	PriorityFacts f;
	f.id = id;
	f.x = x;
	f.z = z;
	f.dirX = dirX;
	f.dirZ = dirZ;
	f.footprint = 2;
	f.role = Role::Other;
	return f;
}
}

KT1_CASE("MOVE-PRIORITY-STATE", "idle before moving; the larger footprint; the state flags (rules 2-5); the 0.02 alignment gate; otherwise facing away the lower id") {
	PriorityFacts idle = Unit(1, 0.0f, 0.0f, 1.0f, 0.0f);
	idle.footprint = 2;
	PriorityFacts moving = Unit(2, 5.0f, 0.0f, 1.0f, 0.0f);
	moving.footprint = 4;
	moving.moving = true;

	KT1_CHECK_EQ(ComparePriority(idle, moving), 1);
	KT1_CHECK_EQ(ComparePriority(moving, idle), -1);

	PriorityFacts big = Unit(3, 0.0f, 0.0f, 1.0f, 0.0f);
	big.footprint = 3;
	PriorityFacts small = Unit(4, 5.0f, 0.0f, 1.0f, 0.0f);
	small.footprint = 2;

	KT1_CHECK_EQ(ComparePriority(big, small), 1);
	KT1_CHECK_EQ(ComparePriority(small, big), -1);

	PriorityFacts high = Unit(10, 0.0f, 0.0f, -1.0f, 0.0f);
	PriorityFacts low = Unit(3, 10.0f, 0.0f, 1.0f, 0.0f);

	KT1_CHECK_EQ(ComparePriority(high, low), 0);
	KT1_CHECK(!HigherPriority(high, low));
	KT1_CHECK(HigherPriority(low, high));

	// the one-way waiting-for-transport rule: the waiting side wins from either side of the comparison
	PriorityFacts waiting = Unit(5, 0.0f, 0.0f, 1.0f, 0.0f);
	waiting.waitingTransport = true;
	PriorityFacts ready = Unit(6, 5.0f, 0.0f, 1.0f, 0.0f);

	KT1_CHECK_EQ(ComparePriority(waiting, ready), 1);
	KT1_CHECK_EQ(ComparePriority(ready, waiting), -1);

	// both waiting for transport: rule 6 decides nothing (facing away, so the in-line rule does not either)
	PriorityFacts alsoWaiting = Unit(7, 5.0f, 0.0f, 1.0f, 0.0f);
	alsoWaiting.waitingTransport = true;
	PriorityFacts awayWaiting = Unit(8, 0.0f, 0.0f, -1.0f, 0.0f);
	awayWaiting.waitingTransport = true;

	KT1_CHECK_EQ(ComparePriority(awayWaiting, alsoWaiting), 0);
	KT1_CHECK_EQ(ComparePriority(alsoWaiting, awayWaiting), 0);

	// rules 2-5: immobile/upgrading, naval, ignore-structures and flying off the air layer each outrank the
	// plain unit from either side; with the flag on both, the rule decides nothing and the larger footprint
	// (a later rule) separates them
	for (bool PriorityFacts::* flag : {&PriorityFacts::immobile, &PriorityFacts::upgrading, &PriorityFacts::naval, &PriorityFacts::ignoreStructures, &PriorityFacts::flyingOffLayer}) {
		PriorityFacts flagged = Unit(20, 0.0f, 0.0f, -1.0f, 0.0f);
		flagged.*flag = true;
		PriorityFacts plain = Unit(21, 5.0f, 0.0f, 1.0f, 0.0f);

		KT1_CHECK_EQ(ComparePriority(flagged, plain), 1);
		KT1_CHECK_EQ(ComparePriority(plain, flagged), -1);

		PriorityFacts bothFlagged = plain;
		bothFlagged.*flag = true;
		bothFlagged.footprint = 3;

		KT1_CHECK_EQ(ComparePriority(flagged, bothFlagged), -1);
		KT1_CHECK_EQ(ComparePriority(bothFlagged, flagged), 1);
	}

	// rule 2 mixes its two states: immobile against upgrading is still both-at-once, so the footprint decides
	PriorityFacts beingBuilt = Unit(22, 0.0f, 0.0f, -1.0f, 0.0f);
	beingBuilt.immobile = true;
	PriorityFacts upgrading = Unit(23, 5.0f, 0.0f, 1.0f, 0.0f);
	upgrading.upgrading = true;
	upgrading.footprint = 3;

	KT1_CHECK_EQ(ComparePriority(beingBuilt, upgrading), -1);
	KT1_CHECK_EQ(ComparePriority(upgrading, beingBuilt), 1);

	// the alignment gate at ALIGN_EPS (0.02, not the original's exact 0): both dots just over 0 but at or
	// under the gate (about 0.01 and 0.005 here) decide nothing, where the exact-0 gate would have let the
	// less aligned unit win
	PriorityFacts nearSideways = Unit(24, 0.0f, 0.0f, 0.01f, 0.99995f);
	PriorityFacts farSideways = Unit(25, 10.0f, 0.0f, -0.005f, 0.99999f);

	KT1_CHECK_EQ(ComparePriority(nearSideways, farSideways), 0);
	KT1_CHECK_EQ(ComparePriority(farSideways, nearSideways), 0);

	// one dot over the gate (about 0.5 against 0.01) and the less aligned unit wins, as rule 11 says
	PriorityFacts turned = Unit(26, 10.0f, 0.0f, -0.5f, 0.86602f);

	KT1_CHECK_EQ(ComparePriority(nearSideways, turned), 1);
	KT1_CHECK_EQ(ComparePriority(turned, nearSideways), -1);
}

KT1_CASE("MOVE-PRIORITY-FORM", "no group: role order; same group: lead, then slot order, then the nearer lead") {
	PriorityFacts front = Unit(1, 0.0f, 0.0f, 1.0f, 0.0f);
	front.role = Role::Front;
	PriorityFacts support = Unit(2, 10.0f, 0.0f, 1.0f, 0.0f);
	support.role = Role::Support;

	KT1_CHECK_EQ(ComparePriority(front, support), 1);
	KT1_CHECK_EQ(ComparePriority(support, front), -1);

	PriorityFacts lead = Unit(3, 0.0f, 0.0f, 1.0f, 0.0f);
	lead.formation = 7;
	lead.lead = lead.id;
	lead.order = 2;
	lead.distance = 4.0f;
	PriorityFacts follower = Unit(4, 10.0f, 0.0f, 1.0f, 0.0f);
	follower.formation = 7;
	follower.lead = lead.id;
	follower.order = 0;
	follower.distance = 1.0f;

	KT1_CHECK_EQ(ComparePriority(lead, follower), 1);
	KT1_CHECK_EQ(ComparePriority(follower, lead), -1);

	PriorityFacts early = Unit(5, 0.0f, 0.0f, 1.0f, 0.0f);
	early.formation = 8;
	early.lead = 99;
	early.order = 3;
	early.distance = 8.0f;
	PriorityFacts late = Unit(6, 10.0f, 0.0f, 1.0f, 0.0f);
	late.formation = 8;
	late.lead = 99;
	late.order = 5;
	late.distance = 4.0f;

	KT1_CHECK_EQ(ComparePriority(early, late), 1);
	KT1_CHECK_EQ(ComparePriority(late, early), -1);

	PriorityFacts near = Unit(7, 0.0f, 0.0f, 1.0f, 0.0f);
	near.formation = 9;
	near.lead = 99;
	near.order = 1;
	near.distance = 8.0f;
	PriorityFacts far = Unit(8, 10.0f, 0.0f, 1.0f, 0.0f);
	far.formation = 9;
	far.lead = 99;
	far.order = 1;
	far.distance = 12.0f;

	KT1_CHECK_EQ(ComparePriority(near, far), 1);
	KT1_CHECK_EQ(ComparePriority(far, near), -1);

	// the lead is also named when only the follower's lead field points at it (the leader's own field unset)
	PriorityFacts unnamedLead = Unit(11, 0.0f, 0.0f, 1.0f, 0.0f);
	unnamedLead.formation = 10;
	unnamedLead.order = 4;
	unnamedLead.distance = 9.0f;
	PriorityFacts namedFollower = Unit(12, 10.0f, 0.0f, 1.0f, 0.0f);
	namedFollower.formation = 10;
	namedFollower.lead = unnamedLead.id;
	namedFollower.order = 0;
	namedFollower.distance = 1.0f;

	KT1_CHECK_EQ(ComparePriority(unnamedLead, namedFollower), 1);
	KT1_CHECK_EQ(ComparePriority(namedFollower, unnamedLead), -1);
}

KT1_CASE("MOVE-PRIORITY-LINE", "the follower behind loses; a guard loses to the guarded unit; facing away falls to the id") {
	PriorityFacts follower = Unit(1, -10.0f, 0.0f, 1.0f, 0.0f);
	PriorityFacts leader = Unit(2, 0.0f, 0.0f, 1.0f, 0.0f);

	KT1_CHECK_EQ(ComparePriority(follower, leader), -1);
	KT1_CHECK_EQ(ComparePriority(leader, follower), 1);

	// the guard stands in front of the guarded unit, so only rule 7 (not the in-line rule) can decide
	PriorityFacts guard = Unit(3, 10.0f, 0.0f, 1.0f, 0.0f);
	PriorityFacts guarded = Unit(4, 0.0f, 0.0f, 1.0f, 0.0f);
	guard.guards = guarded.id;

	KT1_CHECK_EQ(ComparePriority(guard, guarded), -1);
	KT1_CHECK_EQ(ComparePriority(guarded, guard), 1);

	// The engine's id pool starts at zero. It is a real guard target.
	guarded.id = 0;
	KT1_CHECK_EQ(ComparePriority(guard, guarded), 1);
	guard.guards = 0;
	KT1_CHECK_EQ(ComparePriority(guard, guarded), -1);
	KT1_CHECK_EQ(ComparePriority(guarded, guard), 1);

	PriorityFacts high = Unit(9, 0.0f, 0.0f, -1.0f, 0.0f);
	PriorityFacts low = Unit(4, 10.0f, 0.0f, 1.0f, 0.0f);

	KT1_CHECK_EQ(ComparePriority(high, low), 0);
	KT1_CHECK(!HigherPriority(high, low));
	KT1_CHECK(HigherPriority(low, high));
}

KT1_CASE("MOVE-PRIORITY-ORDER", "the original's order: a formation's lead, then standing before moving, then the slot order or the role") {
	// same formation, not the lead: the standing member outranks the moving one whatever the slot order
	PriorityFacts early = Unit(1, 0.0f, 0.0f, 1.0f, 0.0f);
	early.formation = 5;
	early.lead = 99;
	early.order = 0;
	early.moving = true;
	PriorityFacts late = Unit(2, 10.0f, 0.0f, 1.0f, 0.0f);
	late.formation = 5;
	late.lead = 99;
	late.order = 4;

	KT1_CHECK_EQ(ComparePriority(late, early), 1);
	KT1_CHECK_EQ(ComparePriority(early, late), -1);

	// the lead still outranks a standing member while it moves
	PriorityFacts lead = early;
	lead.id = 99;
	KT1_CHECK_EQ(ComparePriority(lead, late), 1);
	KT1_CHECK_EQ(ComparePriority(late, lead), -1);

	// no shared formation: standing before the role order
	PriorityFacts front = Unit(3, 0.0f, 0.0f, 1.0f, 0.0f);
	front.role = Role::Front;
	front.moving = true;
	PriorityFacts support = Unit(4, 10.0f, 0.0f, 1.0f, 0.0f);
	support.role = Role::Support;

	KT1_CHECK_EQ(ComparePriority(support, front), 1);
	KT1_CHECK_EQ(ComparePriority(front, support), -1);

	// both moving: the slot order and the role order still decide
	late.moving = true;
	KT1_CHECK_EQ(ComparePriority(early, late), 1);
	support.moving = true;
	KT1_CHECK_EQ(ComparePriority(front, support), 1);
}

KT1_RATE_CASE("MOV-MOVES-RATE", "a unit counts as moving traffic from 3 elmos a second and leaves blocked terrain at 3 or more, at both rates") {
	const int sps = testCase.StepsPerSecond();
	const auto moves = [sps](float elmosPerSecond) { return Moves(elmosPerSecond / sps * (elmosPerSecond / sps), sps); };
	KT1_CHECK(!moves(0) && !moves(2.9f) && moves(3.1f));
	const float escape = LeastEscape(sps) * sps;
	KT1_CHECK(escape > 2.999f && escape < 3.001f);
}
