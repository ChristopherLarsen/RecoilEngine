/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Move core cases: a giant skirts large buildings with a small effort, and never walks away from its target.

#include <cmath>
#include <vector>

#include "Game/KT1/Core/Move/GiantWay.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Move::GiantWay;
constexpr float F = 20;   // half a factory
constexpr float R = 24;   // half a wide giant

struct Walk { float extra = 0, budget = 0, offDeg = 0, inside = 0, straight = 0, aside = 0; bool there = false; int looks = 0; };

// a mover that goes at its aim, 1.6 elmos a step, ten steps between looks; late: buildings that come up when it is a third of the way
Walk Go(Point a, Point b, std::vector<Box> boxes, float half = R, const std::vector<Box>& late = {}) {
	Walk w;
	Track t;
	Point p = a;
	const Line line = LineOf(a, b);
	w.budget = Budget(line.length);
	std::vector<Box> all = boxes;
	all.insert(all.end(), late.begin(), late.end());
	for (float s = 0; s < line.length; s += 1.6f) w.straight += 1.6f * Deep(line.At(s, 0), all, half);
	float walked = 0;
	for (int step = 0; step < 20000; ++step) {
		const float left = LineOf(p, b).length;
		if (left <= 2) { w.there = true; break; }
		if (!late.empty() && boxes.size() != all.size() && line.Along(p) > line.length / 3) boxes = all;
		if (Follow(t, p, b, b, step)) { Look(t, p, boxes, half, step, 10); ++w.looks; }
		const Line to = LineOf(p, t.aims ? Point{t.aimX, t.aimZ} : b), dest = LineOf(p, b);
		w.offDeg = std::max(w.offDeg, std::acos(std::clamp(to.u.x * dest.u.x + to.u.z * dest.u.z, -1.0f, 1.0f)) * 57.29578f);
		const float go = std::min(1.6f, to.length);
		p = to.At(go, 0);
		walked += go;
		w.inside += go * Deep(p, boxes, half);
		w.aside = std::max(w.aside, std::fabs(line.Aside(p)));
	}
	w.extra = walked + LineOf(p, b).length - line.length;
	return w;
}
bool Rules(const Walk& w) { return w.there && w.offDeg <= 60 && w.extra <= w.budget + 1; }   // the owner's hard rules
}

KT1_CASE("GIANTWAY-LARGE", "factories, large generators and gates count; small generators, walls and turrets do not") {
	KT1_CHECK(Large(5, 5) && Large(3, 3) && Large(4, 10) && Large(7, 7));
	KT1_CHECK(!Large(1, 1) && !Large(2, 2) && !Large(1, 12));
	KT1_CHECK(Budget(1000) == 100 && Budget(200) == 40);
}

KT1_CASE("GIANTWAY-SKIRT", "a factory on the line is gone round with a small bend, and straight where nothing stands") {
	const Walk w = Go({0, 0}, {600, 0}, {{300, 0, F, F}});
	KT1_CHECK(Rules(w) && w.straight > 200 && w.inside < 0.1f * w.straight && w.extra < 20 && w.offDeg < 30);
	const Walk none = Go({0, 0}, {600, 0}, {{300, 200, F, F}});
	KT1_CHECK(none.there && none.aside < 0.01f);
	const Walk side = Go({0, 0}, {600, 0}, {{300, 15, F, F}});
	KT1_CHECK(Rules(side) && side.inside < 0.1f * side.straight);
}

KT1_CASE("GIANTWAY-THROUGH", "a wall of factories and a closed base: straight on, no walk along it") {
	std::vector<Box> wall, ring;
	for (int i = -10; i <= 10; ++i) wall.push_back({300, i * 40.0f, F, F});
	const Walk w = Go({0, 0}, {600, 0}, wall);
	KT1_CHECK(Rules(w) && w.aside <= 24 && w.extra < 5);
	for (int i = -3; i <= 3; ++i) for (const float e : {-120.0f, 120.0f}) { ring.push_back({e, i * 40.0f, F, F}); ring.push_back({i * 40.0f, e, F, F}); }
	for (const Point to : {Point{600, 0}, Point{0, -600}, Point{400, 400}}) KT1_CHECK(Rules(Go({0, 0}, to, ring)));
	KT1_CHECK(Rules(Go({0, 0}, {600, 0}, {{0, 0, F, F}})));   // it stands in one
}

KT1_CASE("GIANTWAY-TARGET", "a target behind, beside and in a building is reached") {
	KT1_CHECK(Rules(Go({0, 0}, {300, 0}, {{240, 0, F, F}})));
	KT1_CHECK(Rules(Go({0, 0}, {300, 0}, {{300, 30, F, F}})));
	KT1_CHECK(Rules(Go({0, 0}, {300, 0}, {{300, 0, F, F}})));
	KT1_CHECK(Rules(Go({0, 0}, {20, 0}, {{10, 0, F, F}})));
}

KT1_CASE("GIANTWAY-LATE", "a factory put in the way is seen on the march") {
	const Walk w = Go({0, 0}, {900, 0}, {}, R, {{600, 0, F, F}});
	KT1_CHECK(Rules(w) && w.inside < 0.1f * w.straight);
}

KT1_CASE("GIANTWAY-RULES", "the hard rules over 400 made-up bases, and well under the way of today inside buildings") {
	uint32_t seed = 12345;
	const auto pick = [&seed](float lo, float hi) { seed = seed * 1664525u + 1013904223u; return lo + (hi - lo) * static_cast<float>(seed >> 8) / 16777216.0f; };
	float inside = 0, straight = 0;
	for (int i = 0; i < 400; ++i) {
		const float length = pick(40, 1000), turn = pick(0, 6.28f);
		const Point b{length * std::cos(turn), length * std::sin(turn)};
		const Line line = LineOf({0, 0}, b);
		std::vector<Box> boxes;
		for (int n = static_cast<int>(pick(1, 26)); n > 0; --n) {
			const Point at = line.At(pick(-100, length + 100), pick(-200, 200));
			boxes.push_back({at.x, at.z, pick(12, 40), pick(12, 40)});
		}
		const Walk w = Go({0, 0}, b, boxes, pick(12, 28));
		KT1_CHECK(Rules(w));
		inside += w.inside; straight += w.straight;
	}
	KT1_CHECK(inside < 0.7f * straight);
}

KT1_CASE("GIANTWAY-LINE", "a target that moves on along the line keeps it; one off it, or a new order, begins anew") {
	Track t;
	KT1_CHECK(Follow(t, {0, 0}, {900, 0}, {100, 0}, 0));
	Look(t, {0, 0}, {}, R, 0, 10);
	KT1_CHECK(!Follow(t, {10, 2}, {900, 0}, {110, 4}, 5) && t.ax == 0 && t.bx == 110);
	KT1_CHECK(Follow(t, {10, 2}, {900, 0}, {110, 60}, 6) && t.ax == 10 && t.az == 2);
	const float budget = t.budget;
	t.spent = 30;
	KT1_CHECK(Follow(t, {20, 2}, {900, 0}, {110, -60}, 7) && t.spent == 30 && t.budget == budget);   // the same order: the same budget
	KT1_CHECK(Follow(t, {20, 2}, {20, 500}, {20, 500}, 8) && t.spent == 0);
}

// the outer giant of three, as the match had it (Mac log, 2027-01-02): the factory stands before the middle one
KT1_CASE("GIANTWAY-ROW", "an outer giant a little beside its line with a clear way has no bend; one that skirts keeps on alongside its place") {
	const std::vector<Box> base{{790, 1200, F, F}, {990, 1260, 28, 28}};
	const Line line = LineOf({340, 1130}, {1338, 1068});
	Point aim;
	for (const float x : {500.0f, 609.0f, 671.0f, 760.0f})
		for (const float aside : {-12.0f, -5.0f, 0.0f, 5.0f}) KT1_CHECK(!Aim(line, line.At(x - 340, aside), 100, base, 21, aim));
	KT1_CHECK(Aim(line, {609, 1108}, 100, {{790, 1100, F, F}}, 21, aim));   // one in its own way still counts
	const Point p{700, 1100}, end{1338, 1100};
	KT1_CHECK(KeepsWay(p, end, {860, 1140}) && KeepsWay(p, end, {730, 1060}) && KeepsWay(p, end, {690, 1140}));
	KT1_CHECK(!KeepsWay(p, end, {800, 1220}) && !KeepsWay(p, end, {600, 1100}) && !KeepsWay(p, end, {700, 1180}));   // the leader goes elsewhere
}
