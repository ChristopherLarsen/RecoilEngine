/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Formations core cases (FRM-006): who leads, where a follower's place is, and what a leg waits for.
// Each expected value is worked by hand from the requirement's rule named in the case text.

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <vector>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Formations/FormationLayout.h"
#include "Game/KT1/Core/Formations/FormationLeader.h"
#include "Game/KT1/Core/Formations/FormationState.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "Game/KT1/Core/Registry/SaveWalk.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Formations;

namespace {
bool Near(Num a, Num b) { return std::fabs(a - b) < 0.001f; }

struct Alive {
	std::set<int32_t> dead;
	bool operator()(int32_t id) const { return dead.count(id) == 0; }
};

// a formation move of these units (unit -> priority), each held in it
int32_t Move(State& s, const std::map<int32_t, int32_t>& priority) {
	const int32_t group = s.NewGroup(1, 0);
	LeadState& lead = s.leads[group];
	lead.form = true;
	lead.priority = priority;
	for (const auto& [id, p]: priority) {
		s.groups[group].ids.push_back(id);
		s.held[id].group = group;
	}
	return group;
}
}

KT1_CASE("FRM-006-LEADER", "R1: the highest priority leads, a tie goes to the lowest id, and nobody left means no leader") {
	const std::map<int32_t, int32_t> priority = {{3, 5}, {4, 9}, {6, 9}, {8, 0}};
	Alive all;
	KT1_CHECK_EQ(NextLeader(priority, all), 4);
	KT1_CHECK_EQ(NextLeader(priority, Alive{{4}}), 6);
	KT1_CHECK_EQ(NextLeader(priority, Alive{{4, 6}}), 3);
	KT1_CHECK_EQ(NextLeader(priority, Alive{{3, 4, 6}}), 8);   // priority 0 leads when it is alone
	KT1_CHECK_EQ(NextLeader(priority, Alive{{3, 4, 6, 8}}), -1);
}

KT1_CASE("FRM-006-HANDOVER", "R2: the leader changes on death or leaving only, never back to a better one") {
	State s;
	const int32_t g = Move(s, {{1, 2}, {2, 7}, {3, 4}});
	Alive living;
	KT1_CHECK_EQ(s.LeaderNow(g, living), 2);
	living.dead = {2};
	KT1_CHECK_EQ(s.LeaderNow(g, living), 3);
	living.dead.clear();
	KT1_CHECK_EQ(s.LeaderNow(g, living), 3);     // the one leading stays
	s.DropHold(3);                               // it got another order
	KT1_CHECK_EQ(s.LeaderNow(g, living), 2);
	KT1_CHECK_EQ(s.LeaderOf(g + 1, living), -1);   // no such group
}

KT1_CASE("FRM-006-LEADER-CANCEL", "Cancelling a leader's marker before a queued leg elects another leader on the first") {
	State s;
	const int32_t g = Move(s, {{1, 2}, {2, 7}, {3, 4}});
	const int32_t later = s.NewGroup(0, 1);
	s.next[2].emplace_back().group = later;
	Alive living;
	KT1_CHECK_EQ(s.LeaderNow(g, living), 2);
	s.TakeAfterRemoval(2);
	KT1_CHECK(!s.leads[g].arrived && !s.leads[g].Counted(2));
	KT1_CHECK_EQ(s.LeaderNow(g, living), 3);
	KT1_CHECK(s.held[2].group == later && s.next.empty());
}

KT1_CASE("FRM-006-LEADER-DONE", "R2, R3: a leader that finished its leg and went on is not replaced; the others finish at their slots") {
	State s;
	const int32_t g = Move(s, {{1, 2}, {2, 7}});
	Alive living;
	s.LeaderNow(g, living);
	s.LeftDone(1, g);                            // a follower: the leader has not arrived
	KT1_CHECK(!s.leads[g].arrived && s.leads[g].Counted(1));
	s.LeftDone(2, g);
	KT1_CHECK(s.leads[g].arrived && s.leads[g].Counted(2));
	s.held.erase(2);
	KT1_CHECK_EQ(s.LeaderNow(g, living), 2);
	s.LeftDone(2, g);
	KT1_CHECK_EQ(s.leads[g].counted.size(), size_t(2));   // counted once
}

KT1_CASE("FRM-006-LAYERS", "R1: aircraft over a ground group use its leader, and lead themselves once the ground group is gone") {
	State s;
	const int32_t ground = Move(s, {{1, 2}, {2, 7}}), air = Move(s, {{5, 9}, {6, 3}});
	s.leads[air].follows = ground;
	Alive living;
	KT1_CHECK_EQ(s.LeaderNow(air, living), 2);
	living.dead = {2};
	KT1_CHECK_EQ(s.LeaderNow(air, living), 1);
	living.dead = {1, 2};
	KT1_CHECK_EQ(s.LeaderNow(air, living), 5);
}

KT1_CASE("FRM-006-CLICK", "acceptance F: a move that is not in formation has no follower record and keeps its first leader") {
	State s;
	const int32_t g = Move(s, {{1, 2}, {2, 7}});
	s.leads[g].form = false;
	s.groups[g].leader = 1;
	KT1_CHECK(s.FormOf(g) == nullptr);
	KT1_CHECK_EQ(s.LeaderNow(g, Alive{}), 1);
	s.LeftDone(1, g);
	KT1_CHECK(!s.leads[g].arrived && s.leads[g].counted.empty());
}

KT1_CASE("FRM-006-PLACE", "R3: the first place is the goal, then each step takes a tenth of the new one") {
	Follower f;
	f.MovePlace({100, 40});
	KT1_CHECK(Near(f.x, 100) && Near(f.z, 40));
	f.MovePlace({200, 0});                       // 200 * 0.1 + 100 * 0.9; 40 * 0.9
	KT1_CHECK(Near(f.x, 110) && Near(f.z, 36));
	f.DropPlace();
	f.MovePlace({5, 6});
	KT1_CHECK(Near(f.x, 5) && Near(f.z, 6));
}

KT1_CASE("FRM-006-TURN", "R3: the offset turns with the leader, slower the farther out the member stands") {
	Follower nearest, farthest;
	nearest.Turn(1, 0);
	KT1_CHECK(nearest.heading == 0);             // the first step has no turn
	nearest.Turn(1, 0);                          // 1 - 0.94
	farthest.Turn(1, 1);
	farthest.Turn(1, 1);                         // 1 - 0.99
	KT1_CHECK(Near(nearest.heading, 0.06f) && Near(farthest.heading, 0.01f));
	nearest.Turn(1, 0);                          // 0.06 + 0.06 * 0.94
	KT1_CHECK(Near(nearest.heading, 0.1164f));
	// a heading is atan2(x, z): a quarter turn takes "ahead" (z) to x, and "right" (x) to -z
	const Flat ahead = TurnOffset({0, 10}, 1, 0), right = TurnOffset({10, 0}, 1, 0), same = TurnOffset({3, 4}, 0, 1);
	KT1_CHECK(Near(ahead.x, 10) && Near(ahead.z, 0));
	KT1_CHECK(Near(right.x, 0) && Near(right.z, -10));
	KT1_CHECK(Near(same.x, 3) && Near(same.z, 4));
}

KT1_CASE("FRM-006-CLAMP", "R3: the point the leader steers for is at most the look-ahead away") {
	const Flat cut = ClampLength({30, 40}, 20), kept = ClampLength({3, 4}, 20), none = ClampLength({0, 0}, 20);
	KT1_CHECK(Near(cut.x, 12) && Near(cut.z, 16));
	KT1_CHECK(kept.x == 3 && kept.z == 4);
	KT1_CHECK(none.x == 0 && none.z == 0);
}

KT1_CASE("FRM-006-PROBE", "R4: each follower looks ahead once in 13 steps, and 26 followers spread two to a step") {
	for (int32_t step = 40; step < 40 + PROBE_STEPS; ++step) {
		int32_t looks = 0;
		for (int32_t unit = 100; unit < 126; ++unit) looks += ProbeDue(unit, step) ? 1 : 0;
		KT1_CHECK_EQ(looks, 2);
	}
}

KT1_CASE("FRM-006-STILL", "R5: how long a unit has not moved counts from its last real move") {
	Follower f;
	const Num mu = 8;
	KT1_CHECK_EQ(f.Still(100, 100, 30, mu), 0);
	KT1_CHECK_EQ(f.Still(104, 100, 60, mu), 30);     // half a map unit is no move
	KT1_CHECK_EQ(f.Still(109, 100, 90, mu), 0);      // over one map unit from where it was noted
	KT1_CHECK_EQ(f.Still(109, 100, 120, mu), 30);
}

KT1_CASE("FRM-006-GIVEN-UP", "R10: a leg stops waiting for a member that stood 8 s, or that jittered on one spot 30 s; not for one that gets on or fights") {
	KT1::Core::Rate::SetStepsPerSecond(30);
	const Num mu = 8;
	Follower none, stands, jitters, slow, fights;
	KT1_CHECK(!none.GivenUp(100000));            // never seen yet
	stands.Still(100, 100, 0, mu);
	KT1_CHECK(!stands.GivenUp(239) && stands.GivenUp(240));
	for (int32_t frame = 0; frame <= 900; frame += 3) {
		jitters.Still(100 + (frame % 2 == 0 ? 0 : 16), 100, frame, mu);   // two map units to and fro
		slow.Still(100 + frame * 0.1f, 100, frame, mu);                   // three elmos a second
		fights.Still(100, 100, frame, mu);
		if (frame <= 720) fights.foughtAt = frame;
		KT1_CHECK(jitters.GivenUp(frame) == (frame >= 900));
		KT1_CHECK(!slow.GivenUp(frame) && !fights.GivenUp(frame));
	}
	KT1_CHECK(!fights.GivenUp(959) && fights.GivenUp(960));   // 8 s after its last shot
	jitters.Still(141, 100, 903, mu);            // over five map units from the spot: it gets on again
	KT1_CHECK(!jitters.GivenUp(903));
}

KT1_CASE("FRM-006-AIM-MAP", "R3: a place beside a leader at the map's edge is brought back onto the map") {
	const Flat last = {4095, 2047};
	const Flat in = ClampToMap({10, 2000}, last), low = ClampToMap({-50, -1}, last), high = ClampToMap({5000, 3000}, last), side = ClampToMap({700, 2100}, last);
	KT1_CHECK(in.x == 10 && in.z == 2000);
	KT1_CHECK(low.x == 0 && low.z == 0);
	KT1_CHECK(high.x == 4095 && high.z == 2047);
	KT1_CHECK(side.x == 700 && side.z == 2047);
}

KT1_CASE("FRM-006-FORMED", "R9: in formation within twice the size, or a quarter second at top speed when that is more") {
	KT1_CHECK(Near(FormedRadius(8, 40), 16));
	KT1_CHECK(Near(FormedRadius(8, 200), 50));
	KT1_CHECK(Near(FormedRadius(48, 16), 96));   // four URL0401 end 9.1 to 11.9 map units short: within 2 x 6 (SITTING.md, 2026-12-26)
	KT1_CHECK(FormedFacing({0, 1}, {0, 1}) && FormedFacing({0.31f, 0.9507f}, {0, 1}));   // 18 degrees
	KT1_CHECK(!FormedFacing({0.32f, 0.9474f}, {0, 1}) && !FormedFacing({0, -1}, {0, 1}));
	KT1_CHECK(FormedFacing({0, -1}, {0, 0}));
}

KT1_CASE("FRM-006-PATROL-LEG", "R10: a new patrol leg takes the queued hold and queues the old one again") {
	State s;
	const int32_t a = Move(s, {{1, 2}, {2, 7}}), b = s.NewGroup(0, 1);
	s.groups[b].ids = {1, 2};
	s.leads[b].form = true;
	s.leads[b].priority = s.leads[a].priority;
	Alive living;
	s.LeaderNow(a, living);
	for (const int32_t id: {1, 2}) {
		HoldRecord m;
		m.group = b;
		s.next[id] = {m};
		s.follow[id].MovePlace({1, 1});
	}
	KT1_CHECK(!s.TakePatrolLeg(1, 1));           // no such leg
	KT1_CHECK(s.TakePatrolLeg(1, 0) && s.TakePatrolLeg(2, 0));
	KT1_CHECK(s.held[1].group == b && s.next[1].size() == 1 && s.next[1][0].group == a);
	KT1_CHECK(s.follow.empty());                 // the new leg's places start afresh
	KT1_CHECK(s.leads[a].arrived && s.leads[a].Counted(1) && s.leads[a].Counted(2));
	KT1_CHECK_EQ(s.LeaderNow(b, living), 2);
	s.DropEmptyGroups();
	KT1_CHECK_EQ(s.groups.size(), size_t(2));    // both legs stay for the way back

	s.leads[a].NewLeg();
	KT1_CHECK(!s.leads[a].arrived && !s.leads[a].formed && s.leads[a].counted.empty());
	KT1_CHECK(s.TakePatrolLeg(1, 0) && s.held[1].group == a);
}

KT1_CASE("FRM-006-COUNTED-SORTED", "R10: the members a leg no longer waits for are kept in id order and counted once, so asking for a big group is not a scan") {
	LeadState lead;
	for (const int32_t id: {9, 3, 7, 3, 9, 1}) lead.Count(id);
	KT1_CHECK(lead.counted == (std::vector<int32_t>{1, 3, 7, 9}));
	KT1_CHECK(lead.Counted(7) && !lead.Counted(8) && !lead.Counted(0) && !lead.Counted(10));
	lead.NewLeg();
	KT1_CHECK(lead.counted.empty() && !lead.Counted(7));
}

KT1_CASE("FRM-006-LEADER-CARRIED", "R2: a leader that is carried (not living for the formation) passes the lead on, and takes it back once it is out") {
	State s;
	const int32_t g = Move(s, {{1, 2}, {2, 7}, {3, 7}});
	Alive living;
	KT1_CHECK_EQ(s.LeaderNow(g, living), 2);
	living.dead.insert(2);                       // carried: the rule's predicate says no, the hold stays
	KT1_CHECK_EQ(s.LeaderNow(g, living), 3);
	living.dead.clear();
	KT1_CHECK_EQ(s.LeaderOf(g, living), 3);      // the group keeps the one it has until that one is gone
}

namespace {
// A leader on a straight route whose points lie a square apart, as the engine's do, and a member beside it: the least distance the
// member's place is ahead of the member's spot beside the leader (elmos), from a second after the start. `far`: the rule's aim, else
// the route's next point (what the places were laid from before).
struct Ride { Num least = 1e9f; bool back = false; };
Ride RideAlong(bool far) {
	const Num mu = 8, step = 2.4f, reached = 10;   // 3 map units a second in steps of 0.1 s; the engine drops points within 10 elmos
	const auto open = [](Flat) { return true; };
	Ride out;
	LeadAim aim;
	Follower f;
	Flat leader;
	for (int32_t n = 0; n < 300; ++n, leader.z += step) {
		std::vector<Flat> route;
		for (int32_t k = 1; k <= 200; ++k)
			if (k * mu - leader.z > reached) route.push_back({0, k * mu});
		if (!far) aim.Take(1, leader, route.front(), n * 3);
		else if (aim.Due(1, leader, n * 3)) aim.Take(1, leader, FarthestClear(route, leader, AIM_REACH * mu, open), n * 3);
		const Flat ahead = ClampLength({aim.x - leader.x, aim.z - leader.z}, LEAD_LOOK_AHEAD * mu);
		const Num before = f.z;
		f.MovePlace({leader.x + 24 + ahead.x, leader.z + ahead.z});
		if (n > 0 && f.z < before) out.back = true;
		if (n >= 10) out.least = std::min(out.least, f.z - leader.z);
	}
	return out;
}
}

KT1_CASE("FRM-006-AIM-AHEAD", "R3: the places stay well ahead of their members on a route of near points; laid from its next point they fell behind them") {
	KT1::Core::Rate::SetStepsPerSecond(30);
	const Ride rule = RideAlong(true), next = RideAlong(false);
	// 20 map units less the nine steps a smoothed place trails: 160 - 9 * 2.4 = 138.4
	KT1_CHECK(rule.least > 138 && rule.least < 139);
	KT1_CHECK(!rule.back);
	KT1_CHECK(next.least < 0);                   // at most 18 - 21.6: the member brakes for a place behind it
}

KT1_CASE("FRM-006-AIM-CHOICE", "R3: the farthest point in a clear straight line within reach, the nearest when none is clear") {
	const std::vector<Flat> route = {{0, 8}, {0, 16}, {0, 24}, {8, 32}, {16, 40}};
	const auto open = [](Flat) { return true; };
	const auto wall = [](Flat p) { return p.x == 0; };
	const auto none = [](Flat) { return false; };
	const Flat at = {0, 0};
	KT1_CHECK_EQ(FarthestClear(route, at, 400, open).z, Num(40));
	KT1_CHECK_EQ(FarthestClear(route, at, 400, wall).z, Num(24));
	KT1_CHECK_EQ(FarthestClear(route, at, 20, open).z, Num(16));
	KT1_CHECK_EQ(FarthestClear(route, at, 400, none).z, Num(8));
	KT1_CHECK_EQ(FarthestClear(std::vector<Flat>{}, {3, 4}, 400, open).z, Num(4));   // no route: where it is
}

KT1_CASE("FRM-006-AIM-KEPT", "R3: the point is kept until half the way to it is done, 0.7 s have gone or another unit leads") {
	KT1::Core::Rate::SetStepsPerSecond(30);
	LeadAim aim;
	KT1_CHECK(aim.Due(4, {0, 0}, 0));            // none yet
	aim.Take(4, {0, 0}, {0, 100}, 300);
	KT1_CHECK(!aim.Due(4, {0, 49}, 310) && aim.Due(4, {0, 50}, 310));
	KT1_CHECK(!aim.Due(4, {0, 10}, 320) && aim.Due(4, {0, 10}, 321));
	KT1_CHECK(aim.Due(5, {0, 10}, 310));
}

KT1_CASE("FRM-006-LEADER-WAITS", "R6: the leader's own distance counts, so it slows while members trail; a follower on its own path has 0.85 of the group speed") {
	// the leader 20 from its point, one member 20 and one 26 from theirs: the middle is 23
	const Num middle = MidpointLag(std::vector<Num>{20, 20, 26});
	KT1_CHECK_EQ(middle, Num(23));
	const Num plain = LawWant(middle, middle, 10, 10, false);
	const Num leader = LawWant(20, middle, 10, 10, false);
	KT1_CHECK(Near(plain, 8.5f));
	KT1_CHECK(Near(leader, 4.25f));                    // 3 under the middle: 1 - 0.1 x 5
	KT1_CHECK(!FixedShare(true, true) && !FixedShare(false, false) && FixedShare(false, true));
	KT1_CHECK(Near(OwnPathWant(10, 10), 7.225f) && Near(OwnPathWant(10, 5), 5.0f));
	KT1_CHECK(LawWant(26, middle, 10, 10, false) > plain);
}

KT1_CASE("FRM-006-NO-TIMED-REPLAN", "R2: behind a leader the layout is made again for its members or a new order only, not every three seconds") {
	KT1_CHECK(!ReplansOnTimer(true));
	KT1_CHECK(ReplansOnTimer(false));
}

KT1_CASE("FRM-006-AIM-SAVE", "the leader's point is saved with its group; a save from before it still reads and chooses the point again") {
	KT1::Core::Rate::SetStepsPerSecond(30);
	State s;
	const int32_t g = Move(s, {{1, 2}, {2, 7}});
	s.aims[g].Take(2, {0, 0}, {30, 40}, 60);
	KT1::Core::Registry::Writer now, old;
	KT1::Core::Registry::WalkOut out(now), outOld(old);
	out(s);
	s.WalkNoAim(outOld);
	State back, before;
	KT1::Core::Registry::Reader r(now.Bytes()), ro(old.Bytes());
	KT1::Core::Registry::WalkIn in(r), inOld(ro);
	in(back);
	before.WalkNoAim(inOld);
	KT1_CHECK(in.Ok() && inOld.Ok());
	KT1_CHECK(back.aims.count(g) == 1 && Near(back.aims[g].dist, 50) && back.aims[g].unit == 2);
	KT1_CHECK(before.aims.empty() && before.held.size() == 2);
	s.held.clear();
	s.DropEmptyGroups();
	KT1_CHECK(s.aims.empty());                   // goes with its group
}

KT1_CASE("FRM-UNIT-MAP", "the map by unit id answers as a plain map does: finds, new entries, removals, copies and a loaded save") {
	UnitMap<int32_t> fast;
	std::map<int32_t, int32_t> plain;
	const auto same = [&](const UnitMap<int32_t>& m) {
		bool ok = m.size() == plain.size() && m.empty() == plain.empty();
		auto p = plain.begin();
		for (const auto& [id, v] : m) {
			ok = ok && p != plain.end() && p->first == id && p->second == v;
			if (p != plain.end()) ++p;
		}
		for (int32_t id = -2; id < 70; ++id) {
			const auto a = m.find(id);
			const auto b = plain.find(id);
			ok = ok && (a == m.end()) == (b == plain.end()) && m.contains(id) == plain.contains(id) && (b == plain.end() || a->second == b->second);
		}
		return ok;
	};
	uint32_t seed = 1;
	for (int32_t step = 0; step < 2000; ++step) {
		seed = seed * 1664525u + 1013904223u;
		const int32_t id = static_cast<int32_t>((seed >> 16) % 64);
		if ((seed >> 8) % 3 == 0) KT1_CHECK_EQ(fast.erase(id), plain.erase(id));
		else fast[id] = plain[id] = step;
		if (step % 100 == 0) KT1_CHECK(same(fast));
	}
	const int32_t* kept = &fast[7];
	plain[7] = fast[7];
	for (int32_t id = 0; id < 64; ++id) fast[id] = plain[id] = id;
	KT1_CHECK(kept == &fast[7]);                  // new entries move no old one
	UnitMap<int32_t> copy = fast;
	fast.erase(fast.find(3));
	KT1_CHECK(same(copy));                        // the copy finds its own entries
	KT1_CHECK(&copy[7] != &fast[7]);
	KT1::Core::Registry::Writer w, wp;
	KT1::Core::Registry::WalkOut out(w), outPlain(wp);
	out(copy);
	outPlain(plain);
	KT1_CHECK(std::ranges::equal(w.Bytes(), wp.Bytes()));
	UnitMap<int32_t> back;
	back[69] = 1;
	KT1::Core::Registry::Reader r(w.Bytes());
	KT1::Core::Registry::WalkIn in(r);
	in(back);
	KT1_CHECK(in.Ok() && same(back));
	back.clear();
	plain.clear();
	KT1_CHECK(same(back));
}
