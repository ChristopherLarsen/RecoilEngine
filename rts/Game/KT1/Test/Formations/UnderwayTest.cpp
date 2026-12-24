/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Formations core cases (march cost): where Underway says that a held unit is on its way, the frame's whole look at its hold
// (Formations::Rest) does nothing but clear `settledSet` off the slot. The look is replayed step by step from the Core functions it
// calls, with its small queue helpers written out here; 400,000 random holds, seeded, nothing is timed. The second case drops one
// condition of Underway at a time and must then find a hold that the look does change.

#include <algorithm>
#include <cstdint>
#include <random>
#include <string>
#include <vector>

#include "Game/KT1/Core/Formations/FormationHold.h"
#include "Game/KT1/Core/Formations/FormationState.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Formations;

namespace {

constexpr Num MU = 8;
constexpr int32_t STOP = 0, MOVE = 10, PATROL = 15, FIGHT = 16, ATTACK = 20, WAYPOINT = 39001, AMOVE = 39002;

struct Dice {
	std::mt19937 engine;   // the same numbers with every standard library
	int32_t Below(int32_t n) { return static_cast<int32_t>(engine() % static_cast<uint32_t>(n)); }
	bool One(int32_t in) { return Below(in) == 0; }
};

struct Order {
	int32_t id;
	Num x, z;
	bool internal;
};
struct Unit {
	std::vector<Order> queue;
	Num x = 0, z = 0, vx = 0, vz = 0;
	bool backs = false;
};

bool OwnKind(int32_t cmd, const HoldRecord& m) {
	return (m.order == PATROL && cmd == FIGHT) || FirstIsOwn(cmd, m.order, MOVE, WAYPOINT, FIGHT, AMOVE, ATTACK);
}
bool OnSlotOrder(const Order& c, const HoldRecord& m) { return RunsSlot(c.id != ATTACK && OwnKind(c.id, m), c.x, c.z, m, MU); }
bool IsSlotOrder(const Order& c, const HoldRecord& m) { return c.id != ATTACK && OwnKind(c.id, m) && c.x == m.x && c.z == m.z; }
bool Positional(int32_t cmd) { return cmd == MOVE || cmd == FIGHT || cmd == PATROL || cmd == AMOVE; }

// Formations::Rest without the shortcut: what it does, as a word; "": nothing. `m` changes as the hold does
std::string Look(State& state, int32_t id, const Unit& u, HoldRecord& m, int32_t frame) {
	const auto& q = u.queue;
	const auto onFront = [&q](const HoldRecord& r) { return !q.empty() && OnSlotOrder(q.front(), r); };
	std::string did;
	if (m.order == PATROL && !q.empty() && !(q.front().x == m.x && q.front().z == m.z) && state.next.contains(id)) did += "leg ";
	if (state.NextDue(id, [&q](const HoldRecord& r) { return std::any_of(q.begin(), q.end(), [&r](const Order& c) { return IsSlotOrder(c, r); }); }) != nullptr) did += "advance ";
	HoldRecord* now = onFront(m) ? &m : nullptr;
	if (const auto n = state.next.find(id); now == nullptr && n != state.next.end()) {
		const auto r = std::find_if(n->second.begin(), n->second.end(), onFront);
		if (r != n->second.end()) now = &*r;
	}
	if (now != nullptr && now->start.Waits()) did += "row ";
	if (now != nullptr && now->start.Step(frame, 30)) return did + "turn-of-row ";
	if (u.backs) return did;
	if (QueuedCapDue(m.capPending, q.size(), !q.empty() && IsSlotOrder(q.front(), m))) did += "cap ";
	const Num off = OffSlot(m, u.x, u.z);
	if (!OnSlot(off, MU)) m.settledSet = false;
	const int32_t front = q.empty() ? 0 : q.front().id;
	const bool own = OwnKind(front, m);
	const bool slot = std::any_of(q.begin(), q.end(), [&m](const Order& c) { return OnSlotOrder(c, m); });
	if (HoldPassed(slot, !q.empty(), !q.empty() && q.front().internal, Positional(front), own)) return did + "passed ";
	int32_t live = 0;
	for (size_t i = 0; i < std::min<size_t>(q.size(), 2); ++i) live += q[i].internal ? 0 : 1;
	if (AtRest(m, live == 0, Stopped(u.vx, u.vz, 30), off, MU, !q.empty(), own) != RestStep::None) did += "rest ";
	return did;
}

enum Condition { ON_SLOT_ORDER, INTERNAL, NEXT, CAP, ROW, ALL_KEPT };

struct Found {
	int32_t underway = 0, cleared = 0, wrong = 0;
};

// over `n` random holds: those on their way (with one condition dropped), and those of them that the look changes
Found Search(int32_t n, Condition dropped) {
	Dice rng{std::mt19937(7)};
	Found out;
	for (int32_t i = 0; i < n; ++i) {
		State state;
		const int32_t id = 1 + rng.Below(100);
		HoldRecord m;
		m.x = static_cast<Num>(800 + rng.Below(400));
		m.z = static_cast<Num>(800 + rng.Below(400));
		const int32_t orders[] = {MOVE, MOVE, FIGHT, AMOVE, PATROL};
		m.order = orders[rng.Below(5)];
		m.capPending = rng.One(4);
		m.capped = rng.One(2);
		m.queued = rng.One(2);
		m.slowest = static_cast<Num>(rng.Below(3));
		m.retries = rng.Below(4);
		m.settledSet = rng.One(2);
		m.start.row = rng.Below(3);
		m.start.over = !rng.One(3);
		Unit u;
		u.x = m.x + static_cast<Num>(rng.One(2) ? rng.Below(3) : rng.Below(300));
		u.z = m.z;
		u.vx = rng.One(2) ? static_cast<Num>(0) : static_cast<Num>(1);
		u.backs = rng.One(8);
		const int32_t ids[] = {STOP, MOVE, MOVE, FIGHT, AMOVE, ATTACK, WAYPOINT, PATROL};
		for (int32_t k = rng.Below(4); k > 0; --k) {
			const Num away = static_cast<Num>(rng.One(2) ? 0 : (rng.One(2) ? rng.Below(12) : 400));
			u.queue.push_back({ids[rng.Below(8)], m.x + away, m.z, rng.One(4)});
		}
		if (rng.One(4)) {
			HoldRecord later = m;
			later.x += static_cast<Num>(rng.One(2) ? 400 : 0);
			later.start.over = !rng.One(2);
			state.next[id].push_back(later);
		}

		const bool internal = !u.queue.empty() && u.queue.front().internal;
		HoldRecord seen = m;   // with the dropped condition always met
		if (dropped == CAP) seen.capPending = false;
		if (dropped == ROW) seen.start.over = true;
		if (u.queue.empty() || !Underway(seen, dropped != NEXT && state.next.contains(id),
			dropped != INTERNAL && internal, dropped == ON_SLOT_ORDER || OnSlotOrder(u.queue.front(), m))) continue;

		++out.underway;
		HoldRecord want = m;
		if (want.settledSet && !OnSlot(OffSlot(want, u.x, u.z), MU) && !u.backs) want.settledSet = false;
		out.cleared += want.settledSet != m.settledSet;
		state.held[id] = m;
		const std::string did = Look(state, id, u, m, 100);
		const bool same = want.settledSet == m.settledSet && want.capped == m.capped && want.capPending == m.capPending && want.retries == m.retries
			&& want.start.begun == m.start.begun && want.start.over == m.start.over && want.start.at == m.start.at;
		out.wrong += !did.empty() || !same;
	}
	return out;
}

}   // namespace

KT1_CASE("FRM-UNDERWAY-SAME", "a held unit on its way: the frame's look does nothing but unsettle it off its slot") {
	const Found f = Search(400000, ALL_KEPT);
	KT1_CHECK(f.underway > 20000);
	KT1_CHECK(f.cleared > 2000);
	KT1_CHECK_EQ(f.wrong, 0);
}

KT1_CASE("FRM-UNDERWAY-NEEDED", "without any one of its conditions the look would be missed") {
	for (const Condition c : {ON_SLOT_ORDER, INTERNAL, NEXT, CAP, ROW}) KT1_CHECK_MSG(Search(400000, c).wrong > 0, std::string("condition ") + std::to_string(c));
}

KT1_RATE_CASE("FRM-STOPPED-RATE", "a member has stopped under 0.3 elmos a second, at both rates") {
	const int32_t sps = testCase.StepsPerSecond();
	KT1_CHECK(Stopped(0, 0, sps) && Stopped(static_cast<Num>(0.25) / sps, 0, sps));
	KT1_CHECK(!Stopped(static_cast<Num>(0.35) / sps, 0, sps) && !Stopped(0, static_cast<Num>(-0.35) / sps, sps));
}
