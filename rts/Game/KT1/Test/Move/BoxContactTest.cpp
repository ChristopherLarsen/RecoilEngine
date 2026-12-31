/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move/BoxContact.h, engine-free: ground units touch by their collision boxes and push straight apart (DS-000253).

#include "../KT1Test.h"

#include <array>
#include <vector>

#include "Game/KT1/Core/Move/BoxContact.h"
#include "Game/KT1/Core/Move/PushCap.h"

using namespace KT1::Core::Move;

namespace {
// a box 5.6 wide, 4 high, 8.8 long; heading +z unless given
ContactBox Tank(float x, float z, float fx = 0.0f, float fz = 1.0f, float y = 0.0f) { return {x, y, z, fx, fz, 2.8f, 2.0f, 4.4f}; }
bool Touch(const ContactBox& a, const ContactBox& b) { return BoxOverlap(a, b) >= BOX_CONTACT_MIN_PEN; }
bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
}

KT1_CASE("MOVE-DS253-BOX-CONTACT", "two ground units touch by their boxes: free side by side at 7, touching nose to tail at 8.5") {
	// the 8-elmo footprint circles touch at 7.0 and not at 8.5: both are the other way round for the boxes
	KT1_CHECK(!Touch(Tank(0, 0), Tank(7.0f, 0)));
	KT1_CHECK(Touch(Tank(0, 0), Tank(4.0f, 0)));
	KT1_CHECK(Touch(Tank(0, 0), Tank(0, 8.5f)));
	KT1_CHECK(!Touch(Tank(0, 0), Tank(0, 9.0f)));
	// one turned across the other: 4.4 + 2.8 = 7.2 on both axes
	KT1_CHECK(Touch(Tank(0, 0), Tank(7.0f, 0, 1.0f, 0.0f)));
	KT1_CHECK(!Touch(Tank(0, 0), Tank(7.3f, 0, 1.0f, 0.0f)));
	// a diagonal neighbour whose corner is off the other's side is free, though the bounding boxes overlap
	const float d = std::sqrt(0.5f);
	KT1_CHECK(!Touch(Tank(0, 0), Tank(6.0f, 6.0f, d, -d)));
	// one above the other
	KT1_CHECK(!Touch(Tank(0, 0), Tank(1.0f, 0, 0.0f, 1.0f, 4.5f)));
}

KT1_CASE("MOVE-DS253-BOX-OVERLAP", "the overlap is the smallest over the axes, a gap is negative, and the pair sees the same value") {
	KT1_CHECK(Near(BoxOverlap(Tank(0, 0), Tank(4.0f, 0)), 1.6f));
	KT1_CHECK(Near(BoxOverlap(Tank(0, 0), Tank(7.0f, 0)), -1.4f));
	KT1_CHECK(Near(BoxOverlap(Tank(0, 0), Tank(0, 8.5f)), 0.3f));
	const ContactBox a = Tank(1.0f, 2.0f, 0.6f, 0.8f), b = Tank(4.0f, 5.0f, 0.8f, -0.6f);
	KT1_CHECK_EQ(BoxOverlap(a, b), BoxOverlap(b, a));
}

KT1_CASE("MOVE-DS253-FAR", "the cheap test never refuses a pair that touches") {
	for (int i = 0; i < 24; i++) {
		for (int j = -24; j <= 24; j++) {
			const float x = i * 0.5f, z = j * 0.5f;
			const ContactBox a = Tank(0, 0), b = Tank(x, z, 0.6f, 0.8f);
			if (BoxOverlap(a, b) > -4.0f)
				KT1_CHECK(!BoxesFar(x, z, a.hx, a.hz, b.hx, b.hz, 4.0f * 1.5f));
		}
	}
	KT1_CHECK(BoxesFar(20.0f, 0.0f, 2.8f, 4.4f, 2.8f, 4.4f, 0.0f));
}

KT1_CASE("MOVE-PUSH-WEIGHT", "PARITY MO3a: weight is max health x body volume, half for hover: a T1 tank does not shove a T3 assault bot") {
	const float bot = BodyWeight(60, 5.6f, 5.6f, 7.2f, false), tank = BodyWeight(300, 5.6f, 4, 8.8f, false);   // UEL0106, UEL0201
	const float assault = BodyWeight(2400, 9.6f, 9.6f, 9.6f, false);                                          // UEL0303
	KT1_CHECK(std::fabs(bot - 26.46f) < 0.01f && std::fabs(tank - 115.5f) < 0.01f && std::fabs(assault - 4147.2f) < 0.1f);
	KT1_CHECK(tank / (tank + assault) < 0.1f && bot / (bot + tank) > 0.1f);
	KT1_CHECK(Near(BodyWeight(300, 5.6f, 4, 8.8f, true) * 2.0f, tank));
}

KT1_CASE("MOVE-DS253-PUSH", "the push is split by mass and runs along the line between the centres, never sideways") {
	float x = 0.0f, z = 0.0f;
	PushDirection(3.0f, 4.0f, true, x, z);
	KT1_CHECK(Near(x, 0.6f) && Near(z, 0.8f));
	PushDirection(0.0f, 0.0f, true, x, z);
	KT1_CHECK(x == 1.0f && z == 0.0f);
	PushDirection(0.0f, 0.0f, false, x, z);
	KT1_CHECK(x == -1.0f && z == 0.0f);

	// equal masses, 8.8 long, standing: half of 4.4 over a tick of three frames
	KT1_CHECK(Near(BoxPushStep(1.0f, 8.8f, 0.0f, 0.8f, 10.0f, 10.0f, 3.0f), 4.4f / 3.0f * 0.5f));
	// a penetration above half the side counts whole; the owner's step is added, at most its top speed
	KT1_CHECK(Near(BoxPushStep(6.0f, 8.8f, 0.5f, 0.8f, 10.0f, 10.0f, 3.0f), (2.0f + 0.5f) * 0.5f));
	KT1_CHECK(Near(BoxPushStep(6.0f, 8.8f, 9.0f, 0.8f, 10.0f, 10.0f, 3.0f), (2.0f + 0.8f) * 0.5f));
	// three times the mass takes a quarter, the light one three quarters
	const float heavy = BoxPushStep(1.0f, 9.0f, 0.0f, 0.8f, 30.0f, 10.0f, 3.0f);
	const float light = BoxPushStep(1.0f, 9.0f, 0.0f, 0.8f, 10.0f, 30.0f, 3.0f);
	KT1_CHECK(Near(heavy, 1.5f * 0.25f) && Near(light, 1.5f * 0.75f));
	KT1_CHECK_EQ(BoxPushStep(0.0005f, 8.8f, 1.0f, 1.0f, 10.0f, 10.0f, 3.0f), 0.0f);
	KT1_CHECK_EQ(BoxPushStep(-1.0f, 8.8f, 1.0f, 1.0f, 10.0f, 10.0f, 3.0f), 0.0f);
}

KT1_CASE("MOVE-PUSH-PARTS", "a pair that only touches gets one frame of 30's push at 10 steps a second, a deep one all of it; at 30 nothing changes") {
	const float apart = 4.4f;   // a step of 10: half a side of 8.8
	KT1_CHECK_EQ(BoxPushPart(0.01f, apart, 30), 1.0f);
	KT1_CHECK_EQ(BoxPushPart(9.0f, apart, 30), 1.0f);
	KT1_CHECK(Near(BoxPushPart(0.01f, apart, 10), 1.0f / 3.0f));
	KT1_CHECK(Near(BoxPushPart(1.4f, apart, 10), 1.0f / 3.0f));
	KT1_CHECK(Near(BoxPushPart(1.5f, apart, 10), 2.0f / 3.0f));
	KT1_CHECK_EQ(BoxPushPart(3.0f, apart, 10), 1.0f);
	KT1_CHECK_EQ(BoxPushPart(9.0f, apart, 10), 1.0f);
	KT1_CHECK_EQ(BoxPushPart(1.0f, 0.0f, 10), 1.0f);   // nobody can be pushed: ends
}

// M21P: units on a line in elmos, driven as GroundMoveType's collision pass and SupComGroundMoveType do it: each step a unit
// drives or is pushed, then the scan of a tick's last step finds the pairs that touch.
namespace {
struct Way { float x, z; };
struct Mover {
	float x, drive, top, brake, mass;   // drive: its own speed, + or - (a second)
	bool refuses = false;               // too heavy for the others: no push reaches it
	int step = -1, pushes = 0, pushed = 0;   // step: of the push; pushes taken; steps being pushed
	float v = 0, next = 0, nextKeep = 1;     // a step's speed
};

template <size_t N>
void Drive(std::array<Mover, N>& all, int steps, int sps) {
	const float square = static_cast<float>(sps) * static_cast<float>(sps);
	const auto limit = [&](const Mover& m) { return PushCap::TOTAL_FRACTION * m.top / sps; };
	for (int frame = 1; frame <= steps; ++frame) {
		for (Mover& m : all) {
			if (m.step < 0) {
				m.v = m.drive / sps;
			} else {
				++m.step;
				++m.pushed;
				m.v = std::copysign(PushCap::PushSpeed(m.step, std::fabs(m.v), m.brake / square, sps), m.v);
			}
			m.x += m.v;
			if (m.step < 0 || !PushCap::TickEnds(m.step, sps)) continue;
			if (m.nextKeep < 1) m.v = PushCap::Pushed(Way{m.next, 0}, m.nextKeep, Way{m.v, 0}, limit(m)).x;
			m.nextKeep = 1;
			if (PushCap::PushOver(std::fabs(m.v), m.top / sps)) m.step = -1;
		}
		if (!PushCap::ScanStep(frame, sps)) continue;
		std::vector<PushCap::Found<Way>> found;
		for (int i = 0; i < int(N); ++i) {
			for (int k = 0; k < int(N) && !all[i].refuses; ++k) {
				const float pen = 8.8f - std::fabs(all[i].x - all[k].x);
				if (k == i || pen < BOX_CONTACT_MIN_PEN) continue;
				for (const int scanner : {i, k}) {
					const Mover& first = all[scanner];
					const float len = BoxPushStep(pen, 8.8f, first.step < 0 ? std::fabs(first.v) : 0, first.top / sps, all[i].mass, all[k].mass, sps * 0.1f);
					found.push_back({scanner, i + k - scanner, i, Way{all[i].x > all[k].x ? len : -len, 0}});
				}
			}
		}
		std::array<Way, N> push[2] = {};
		std::array<float, N> keep[2];
		keep[0].fill(1), keep[1].fill(1);
		PushCap::TakeTurns(found, [&](int id) { return all[id].step >= 0 || keep[0][id] < 1; }, [&](int id, bool after, const Way& more) {
			PushCap::AddPush(push[after][id], keep[after][id], more, limit(all[id]));
			++all[id].pushes;
		});
		for (int i = 0; i < int(N); ++i) {
			if (keep[0][i] < 1) {
				all[i].v = PushCap::Pushed(push[0][i], keep[0][i], Way{all[i].v, 0}, limit(all[i])).x;
				all[i].step = PushCap::TickSteps(sps) - 1;
			}
			if (keep[1][i] < 1) all[i].next = push[1][i].x, all[i].nextKeep = keep[1][i];
		}
	}
}
}

KT1_RATE_CASE("MOVE-PUSH-LASTS", "a push is a velocity that dies away over the next ticks, and two pushed units do not push each other again, at both rates") {
	const int sps = testCase.StepsPerSecond(), tick = sps / 10;
	// head on at 60 elmos a second, braking 40; after the first tick they are 8 apart and touch. In a tick: the push is
	// (4.4 + 6) / 2 = 5.2, less half the step of 6 = 2.2; kept to 0.8, less 0.4: 1.36, then 0.688, then 0.1504, under 0.6
	std::array<Mover, 2> pair{{{0, 60, 60, 40, 100}, {20, -60, 60, 40, 100}}};
	Drive(pair, tick, sps);
	KT1_CHECK(Near(pair[0].x, 6) && Near(pair[1].x, 14));
	Drive(pair, tick, sps);
	KT1_CHECK(Near(pair[0].x, 6 - 1.36f) && Near(pair[1].x, 14 + 1.36f));
	Drive(pair, tick, sps);
	KT1_CHECK(Near(pair[0].x, 6 - 1.36f - 0.688f));
	Drive(pair, tick, sps);
	KT1_CHECK(Near(pair[0].x, 6 - 1.36f - 0.688f - 0.1504f));
	KT1_CHECK_EQ(pair[0].pushed, 3 * tick);
	KT1_CHECK_EQ(pair[0].pushes, 1);
	KT1_CHECK_EQ(pair[1].pushes, 1);
	KT1_CHECK_EQ(pair[0].step, -1);                 // it drives again
}

KT1_RATE_CASE("MOVE-PUSH-NO-LOOK", "a unit being pushed does not look for contacts: two that are pushed deep into each other stay so until one is free") {
	const int sps = testCase.StepsPerSecond();
	std::array<Mover, 2> pair{{{0, 0, 60, 40, 100}, {2, 0, 60, 40, 100}}};
	pair[0].step = pair[1].step = sps / 10 - 1;
	pair[0].v = 30.0f / sps, pair[1].v = 30.0f / sps;
	Drive(pair, sps / 10, sps);                     // both still pushed after a tick, 2 apart
	KT1_CHECK_EQ(pair[0].pushes + pair[1].pushes, 0);
	KT1_CHECK(Near(pair[1].x - pair[0].x, 2));
}

KT1_RATE_CASE("MOVE-PUSH-HEAVY", "a heavy unit no push reaches goes on driving and pushes in every tick; one whose tick is over moves a tick later, at both rates") {
	const int sps = testCase.StepsPerSecond(), tick = sps / 10;
	// the heavy one at 20 elmos a second: a push of nine tenths of 4.4 + 2 in a tick, 5.76
	const auto damped = [](float v) { return v * 0.8f - 0.4f; };
	const float push = 5.76f, first = damped(push), second = damped(push + first / 2);   // the damped velocity is what is halved
	std::array<Mover, 2> before{{{0, 20, 20, 40, 900, true}, {8, 0, 60, 40, 100}}};      // the heavy one has its tick first
	Drive(before, tick, sps);
	KT1_CHECK(Near(before[1].x, 8));
	Drive(before, tick, sps);
	KT1_CHECK(Near(before[0].x, 4) && Near(before[1].x, 8 + first));
	Drive(before, tick, sps);
	KT1_CHECK(Near(before[1].x, 8 + first + second));
	KT1_CHECK_EQ(before[0].pushes, 0);
	KT1_CHECK_EQ(before[1].pushes, 2);

	std::array<Mover, 2> after{{{8, 0, 60, 40, 100}, {0, 20, 20, 40, 900, true}}};        // the light one first, pushed already
	after[0].step = tick - 1, after[0].v = 30.0f / sps;
	const float one = damped(3), two = damped(one), three = damped(push + two / 2);
	Drive(after, tick, sps);
	KT1_CHECK(Near(after[0].x, 8 + one));
	KT1_CHECK_EQ(after[0].pushes, 1);
	Drive(after, tick, sps);                        // the heavy one looks after the light one's tick: no push in this one yet
	KT1_CHECK(Near(after[0].x, 8 + one + two));
	Drive(after, tick, sps);
	KT1_CHECK(Near(after[0].x, 8 + one + two + three));
}

KT1_RATE_CASE("MOVE-PUSH-TURNS", "units look one after another: a unit pushed before its turn does not look, at both rates") {
	const int sps = testCase.StepsPerSecond(), tick = sps / 10;
	// all three touch: the first one's look pushes the other two, and those do not push each other
	std::array<Mover, 3> knot{{{0, 0, 60, 40, 100}, {3, 0, 60, 40, 100}, {6, 0, 60, 40, 100}}};
	Drive(knot, tick, sps);
	KT1_CHECK_EQ(knot[0].pushes, 2);
	KT1_CHECK_EQ(knot[1].pushes, 1);
	KT1_CHECK_EQ(knot[2].pushes, 1);
	// a row, the ends apart: the first pushes the second, and the third, free, looks last and pushes the second again, a tick later
	std::array<Mover, 3> row{{{0, 0, 60, 40, 100}, {8, 0, 60, 40, 100}, {16, 0, 60, 40, 100}}};
	Drive(row, tick, sps);
	KT1_CHECK_EQ(row[0].pushes, 1);
	KT1_CHECK_EQ(row[1].pushes, 2);
	KT1_CHECK_EQ(row[2].pushes, 1);
	const float way = 2.2f * 0.8f - 0.4f;           // half of 4.4 each
	Drive(row, tick, sps);
	KT1_CHECK(Near(row[0].x, -way) && Near(row[1].x, 8 + way) && Near(row[2].x, 16 + way));
}

KT1_CASE("MOVE-PUSH-ORDER", "a look meets units by the cells of the original's grid, the one that entered a cell last first; one that shares the order ends it") {
	using namespace PushCap;
	const auto order = [](std::vector<Found<Way>> found) {
		std::vector<int> met;
		TakeTurns(found, [](int) { return false; }, [&](int id, bool, const Way&) { met.push_back(id); });
		return met;
	};
	// cells of 4, whole units only: a box from 3.5 to 5.2 covers two, one to 4.9 not yet the second, one from 4 to 8 its own only
	GridCells c;
	c.Enter(3.5f, 4, 5.2f, 8, 30);
	KT1_CHECK(c.x0 == 0 && c.x1 == 1 && c.z0 == 1 && c.z1 == 1 && c.since == 30);
	c.Enter(3.9f, 4.2f, 5.6f, 4.9f, 33);             // the same cells: not entered anew
	KT1_CHECK_EQ(c.since, 30);
	c.Enter(3.9f, 4.2f, 4.9f, 4.9f, 36);
	KT1_CHECK(c.x0 == 0 && c.x1 == 0 && c.since == 36);

	const GridCells scanner{1, 1, 2, 2, 3};
	const GridCells below{1, 2, 1, 2, 60}, right{2, 1, 2, 1, 3}, early{1, 1, 1, 1, 6}, late{0, 0, 1, 1, 9};
	const auto at = [&](const GridCells& o) { return MeetAt(scanner, o); };
	const auto found = [&](int id, const GridCells& o, bool mate = false) { return Found<Way>{9, id, id, Way{1, 0}, mate, at(o)}; };
	KT1_CHECK(order({found(1, below), found(2, right), found(3, early), found(4, late)}) == (std::vector<int>{4, 3, 2, 1}));
	KT1_CHECK(order({found(1, early), found(2, early)}) == (std::vector<int>{2, 1}));   // entered in one tick: the higher id was later
	// a mate ends the look: only what was met before it is pushed
	KT1_CHECK(order({found(1, below), found(2, right, true), found(3, early), found(4, late)}) == (std::vector<int>{4, 3}));
	KT1_CHECK(order({found(1, below), found(4, late, true)}).empty());
	// without cells it goes by id
	KT1_CHECK(order({{9, 2, 2, Way{1, 0}}, {9, 1, 1, Way{1, 0}}, {9, 3, 3, Way{1, 0}, true}}) == (std::vector<int>{1, 2}));
}

KT1_CASE("MOVE-FULL-GOAL-REST", "a step into a parked unit is put back, along it or away from it is a step") {
	const auto box = [](float x, float z) { return ContactBox{x, 0.0f, z, 0.0f, 1.0f, 3.5f, 3.0f, 3.5f}; };
	const ContactBox parked = box(0.0f, 0.0f);
	const auto putBack = [&](float x, float z, float sx, float sz) { return StepPutBack(BoxOverlap(box(x, z), parked), BoxOverlap(box(x + sx, z + sz), parked)); };
	KT1_CHECK(putBack(0.0f, 7.1f, 0.0f, -0.5f));     // pr-move-89: at it, half an elmo in
	KT1_CHECK(!putBack(0.0f, 7.6f, 0.0f, -0.5f));    // up to it
	KT1_CHECK(!putBack(0.0f, 7.0f, 0.5f, 0.0f));     // along it
	KT1_CHECK(!putBack(0.0f, 6.5f, 0.0f, 0.5f));     // out of it
	KT1_CHECK(putBack(0.0f, 6.5f, 0.0f, -0.1f));
}

KT1_CASE("MOVE-FRONT-SLIDE", "FAC-002-U (tm-fac-4 at 10 steps): the slide along a factory's front into the tank parked beside it is put back, the one away from it is not") {
	// the slide of step 1962 and the way between the two tanks, one turned 32 degrees; boxes of 3 by 3.5 half
	const auto leaving = [](float x, float z) { return ContactBox{x, 0.0f, z, -0.53f, 0.848f, 3.0f, 3.0f, 3.5f}; };
	const ContactBox parked{0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 3.0f, 3.0f, 3.5f};
	const auto putBack = [&](float x, float z, float sx, float sz) { return StepPutBack(BoxOverlap(leaving(x, z), parked), BoxOverlap(leaving(x + sx, z + sz), parked)); };
	KT1_CHECK(putBack(-4.04f, -3.82f, 0.77f, 0.49f));
	KT1_CHECK(putBack(-3.32f, -3.82f, 0.76f, 0.48f));      // the further in, the same
	KT1_CHECK(!putBack(-4.04f, -3.82f, -0.77f, -0.49f));   // the other way along the front
	KT1_CHECK(!putBack(-12.0f, -3.82f, 0.77f, 0.49f));     // nobody near
}

KT1_CASE("MOVE-CONTACT-REACH", "PTH-002-J (pth_m1 seed 17): a neighbour whose box still overlaps is found, though its centre is past its radius") {
	// pth_m1: 8 by 8 half, search 8 + 8 + 4; pth_m2: 16 by 16 half, radius 6.93. Corner to corner, turned an eighth
	const float reach = 20.0f, radius = 6.93f, out = CornerOut(16.0f, 16.0f, radius);
	const auto turned = [](float x, float h) { return ContactBox{x, 0.0f, 0.0f, 0.70710678f, 0.70710678f, h, 5.0f, h}; };
	KT1_CHECK(BoxOverlap(turned(0.0f, 8.0f), turned(27.5f, 16.0f)) > 2.8f);
	KT1_CHECK(!InContactReach(27.5f * 27.5f, reach, radius, 0.0f));   // by the radius alone it was lost there
	KT1_CHECK(InContactReach(27.5f * 27.5f, reach, radius, out));
	// wherever two such boxes touch, the search finds the other
	for (int d = 0; d < 400; d++) {
		const float x = float(d) * 0.1f;
		for (int k = 0; k < 8; k++) {
			const float c[8] = {1.0f, 0.9238795f, 0.7071068f, 0.3826834f, 0.0f, -0.3826834f, -0.7071068f, -0.9238795f};
			const float s[8] = {0.0f, 0.3826834f, 0.7071068f, 0.9238795f, 1.0f, 0.9238795f, 0.7071068f, 0.3826834f};
			const ContactBox a{0.0f, 0.0f, 0.0f, c[k], s[k], 8.0f, 5.0f, 8.0f};
			for (int m = 0; m < 8; m++) {
				const ContactBox b{x, 0.0f, 0.0f, c[m], s[m], 16.0f, 5.0f, 16.0f};
				if (BoxOverlap(a, b) >= BOX_CONTACT_MIN_PEN)
					KT1_CHECK(InContactReach(x * x, reach, radius, out));
			}
		}
	}
	KT1_CHECK_EQ(CornerOut(3.0f, 4.0f, 5.0f), 0.0f);    // a radius that holds the box: the search as it was
	KT1_CHECK_EQ(CornerOut(3.0f, 4.0f, 9.0f), 0.0f);
}

KT1_CASE("MOVE-32-FIXED-ROOT", "long base against permanently occupied cells, tangency and escape") {
	KT1_CHECK(LongRoot(2.83528f, 7.52801f, 8.8f, 8.0f));
	KT1_CHECK(LongRoot(2.50534f, 7.39829f, 6.4f, 8.0f));
	KT1_CHECK(!LongRoot(2.0f, 6.0f, 8.0f, 8.0f));
	KT1_CHECK(!LongRoot(2.0f, 7.0f, 10.0f, 8.0f));
	KT1_CHECK(!LongRoot(4.0f, 8.0f, 8.0f, 8.0f));
	KT1_CHECK(!LongRoot(2.0f, 8.1f, 8.0f, 8.0f));
	const auto rootLength = static_cast<float (*)(float)>(std::sqrt);
	// L25119. Use the logged pair position and pre-translation heading.
	const ContactBox a{2181.91919f, 0, 2207.32690f, 0.24600f, -0.96926f, 2.83528f, 0, 7.52801f};
	KT1_CHECK(DeepensFixedContact(rootLength, a, 0.13208f, -0.57153f, 2188, 2196, 4, 4));
	const ContactBox b{2071.83179f - 0.87136f * 0.3082f, 0, 1959.79016f - 0.49062f * 0.3082f, -0.87136f, -0.49062f, 2.50534f, 0, 7.09009f};
	KT1_CHECK(!DeepensFixedContact(rootLength, b, -0.52319f, -0.26563f, 2052, 1948, 12, 12));
	const ContactBox c{2071.30859f - 0.89165f * 0.3082f, 0, 1959.52454f - 0.45271f * 0.3082f, -0.89165f, -0.45271f, 2.50534f, 0, 7.09009f};
	KT1_CHECK(DeepensFixedContact(rootLength, c, -0.53442f, -0.24207f, 2052, 1948, 12, 12));
	// A reversed approach stays clear at this corner. Copying the nose length to the tail would block it.
	const ContactBox back{-18.75f - 0.52319f + c.fx * 0.3082f, 0, -14.5f - 0.26563f + c.fz * 0.3082f, c.fx, c.fz, c.hx, 0, c.hz};
	KT1_CHECK(!DeepensFixedContact(rootLength, back, 0.52319f, 0.26563f, 0, 0, 12, 12));
	const ContactBox lane{0, 0, 0, 0, 1, 2.8f, 0, 7.5f};
	for (const float side: {-1.0f, 1.0f})
		KT1_CHECK(!DeepensFixedContact(rootLength, lane, 0, 1, 8 * side, 0, 4, 4));
	KT1_CHECK(!DeepensFixedContact(rootLength, lane, 0.2f, 0, 7, 0, 4, 4));
	KT1_CHECK( DeepensFixedContact(rootLength, lane, 0.3f, 0, 7, 0, 4, 4));
	KT1_CHECK(!DeepensFixedContact(rootLength, lane, -1, 0, 6, 0, 4, 4));
	KT1_CHECK(!DeepensFixedContact(rootLength, lane, 0, 1, 6, 0, 4, 4));
}

KT1_CASE("MOVE-32-FIXED-PROXY", "only the centered fixed A and Y proxies can separate at a corner") {
	const auto rootLength = static_cast<float (*)(float)>(std::sqrt);
	ContactRoot a{ContactRoot::Rigid, {-2.8352797f, 1.16144f, -7.5280085f}, {2.8352797f, 5.294799f, 7.5280085f}, 0.0f};
	ContactRoot y{ContactRoot::Site, {}, {}, 176.66519f};
	const auto clear = [&](float x, float z, float dx, float dz, float half = 12.0f) {
		return SeparatedProxyCorner(rootLength, a, y, x, z, dx, dz, 5.6f, 8.8f, half, 8.0f);
	};
	// L25136/37 X1 slot 312. Two rated directions, including mirrors.
	for (float sx: {-1.0f, 1.0f}) {
		for (float sz: {-1.0f, 1.0f}) {
			KT1_CHECK(clear(sx * 18.821045f, sz * 10.770142f, sx * 0.586667f, 0));
			KT1_CHECK(clear(sx * 18.981934f, sz * 10.691284f, sx * 0.52747f, sz * -0.25676f));
		}
	}
	KT1_CHECK(!clear(19, 8, 0, 0));
	KT1_CHECK(!clear(19, 11, 2, 0));
	KT1_CHECK(!clear(19, 11, 8, -8));
	KT1_CHECK(!clear(19, 11, 0, 0, 4));
	KT1_CHECK(!clear(18, 9, 0, 0));
	KT1_CHECK(!clear(17.7f, 11, -1.4f, 2.69f)); // both endpoints outside, midpoint inside
	KT1_CHECK(!OutsideFixedSide(18, 11, 18, 11, 12, 12, 6, 8));
	for (auto mover: {ContactRoot::Absent, ContactRoot::Rigid, ContactRoot::Veto, ContactRoot::Site}) {
		for (auto site: {ContactRoot::Absent, ContactRoot::Rigid, ContactRoot::Veto, ContactRoot::Site}) {
			a.role = mover;
			y.role = site;
			KT1_CHECK(clear(19, 11, 0.5f, 0) == (mover == ContactRoot::Rigid && site == ContactRoot::Site));
		}
	}
	a.role = ContactRoot::Rigid;
	y.role = ContactRoot::Site;
	a.mins[2] += 0.1f;
	KT1_CHECK(!clear(19, 11, 0, 0));
	a.mins[2] = -a.maxs[2];
	for (float bad: {0.0f, 143.0f, 288.0f}) {
		y.radiusSq = bad;
		KT1_CHECK(!clear(19, 11, 0, 0));
	}
}
