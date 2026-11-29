/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/AMove: the route and the strip search (AMoveRoute.h). The expected answers are ord_orders.lua's.

#include <algorithm>
#include <vector>

#include "../KT1Test.h"

#include "Game/KT1/Core/AMove/AMoveRoute.h"

using namespace KT1::Core::AMove;

namespace {
	Route Bent() {   // east, then south, then east again
		Route r;
		const std::vector<Point> path = {{400, 0}, {400, 400}};
		BuildRoute(r, 0, 0, path, 800, 400);
		return r;
	}
}

KT1_CASE("AM-ROUTE-BUILD", "the route starts at the unit, ends at the goal and always has a leg") {
	Route r;
	BuildRoute(r, 10, 10, {}, 10, 10);
	KT1_CHECK_EQ(r.points.size(), size_t(2));
	const std::vector<Point> short_ = {{100, 0}};
	BuildRoute(r, 0, 0, short_, 200, 0);
	KT1_CHECK_EQ(r.points.size(), size_t(3));
	BuildRoute(r, 0, 0, short_, 100, 0);
	KT1_CHECK_EQ(r.points.size(), size_t(2));
	KT1_CHECK_EQ(r.leg, 0);
}

KT1_CASE("AM-ROUTE-NEAR", "RouteNear answers as RouteDistSq does, on every leg the unit has not passed") {
	Route r = Bent();
	const float g = 90;
	for (const int32_t leg : {0, 1, 2}) {
		r.leg = leg;
		int wrong = 0, near = 0;
		for (int x = -150; x <= 950; x += 25) {
			for (int z = -150; z <= 550; z += 25) {
				const float px = static_cast<float>(x), pz = static_cast<float>(z);
				const float ax = r.points[leg].x, az = r.points[leg].z;
				const bool by = RouteDistSq(r, px, pz, ax, az) <= g * g;
				if (by != RouteNear(r, px, pz, ax, az, g)) ++wrong;
				if (by) ++near;
			}
		}
		KT1_CHECK_EQ(wrong, 0);
		KT1_CHECK(near > 0);
	}
}

KT1_CASE("AM-ROUTE-LEG", "the unit's leg is the nearest one at or after the current one") {
	Route r = Bent();
	AdvanceLeg(r, 390, 200);
	KT1_CHECK_EQ(r.leg, 1);
	AdvanceLeg(r, 10, 0);       // back near the start: never back
	KT1_CHECK_EQ(r.leg, 1);
	AdvanceLeg(r, 700, 410);
	KT1_CHECK_EQ(r.leg, 2);
}

KT1_CASE("AM-SEEN-REUSE", "an army's list is built once per reuse period and all lists drop together") {
	SeenCache seen;
	seen.Init(2, 16, 256);
	seen.Refresh(10, 4);
	KT1_CHECK(!seen.Built(0));
	const std::vector<SeenUnit> units = {{3, 10, 10}, {5, 600, 10}, {9, 20, 20}};
	seen.Build(0, units);
	seen.Refresh(13, 4);
	KT1_CHECK(seen.Built(0));
	KT1_CHECK_EQ(seen.All(0).size(), size_t(3));
	std::vector<int64_t> visited;
	std::vector<KT1::Core::Orders::UnitId> out;
	seen.Cells(0, 0, 0, 100, visited, out);
	seen.Cells(0, 50, 50, 100, visited, out);   // the same cells: nothing twice
	KT1_CHECK_EQ(out.size(), size_t(2));
	KT1_CHECK_EQ(out[0], 3);
	KT1_CHECK_EQ(out[1], 9);
	seen.Refresh(14, 4);
	KT1_CHECK(!seen.Built(0));
}

KT1_CASE("AM-STRIP-COVER", "the candidates hold every enemy near the route, on the direct path and on the circle walk") {
	Route r = Bent();
	SeenCache seen;
	seen.Init(1, 512, 64);
	std::vector<SeenUnit> units;
	for (int i = 0; i < 400; ++i)   // a spread over the map, far more than the direct path takes
		units.push_back({i, static_cast<float>((i * 137) % 1600 - 400), static_cast<float>((i * 311) % 1200 - 400)});
	seen.Refresh(1, 4);
	seen.Build(0, units);
	StripShape shape;
	shape.g = 90;
	shape.radius = 90 * 1.42f;
	shape.spacing = 90 * 0.8f;
	shape.directPerCircle = 4;
	std::vector<int64_t> visited;
	std::vector<KT1::Core::Orders::UnitId> out;
	StripCandidates(r, 0, 0, shape, seen, 0, visited, out);
	KT1_CHECK(out.size() < units.size());   // the walk, not the direct path
	std::vector<KT1::Core::Orders::UnitId> sorted = out;
	std::sort(sorted.begin(), sorted.end());
	KT1_CHECK(std::adjacent_find(sorted.begin(), sorted.end()) == sorted.end());
	int missed = 0;
	for (const SeenUnit& u : units)
		if (RouteNear(r, u.x, u.z, 0, 0, shape.g) && !std::binary_search(sorted.begin(), sorted.end(), u.id)) ++missed;
	KT1_CHECK_EQ(missed, 0);
	shape.directPerCircle = 1000;
	StripCandidates(r, 0, 0, shape, seen, 0, visited, out);
	KT1_CHECK_EQ(out.size(), units.size());
}
