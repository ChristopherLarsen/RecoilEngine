/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/OrderGeom DragPreview (bug 26): a dragged waypoint is read at the pointer by every list that holds it, and only while
// it is dragged or its drop reads back.

#include "../KT1Test.h"

#include <vector>

#include "Game/KT1/Core/OrderGeom/DragPreview.h"

using namespace KT1::Core::OrderGeom;

namespace {
struct Cmd {
	int id = 0;
	int nParams = 0;
	float params[8] = {};
	int options = 0;
};
Cmd At(int id, float x, float z, int options = 0) { Cmd c; c.id = id; c.nParams = 3; c.params[0] = x; c.params[1] = 5; c.params[2] = z; c.options = options; return c; }
Cmd On(int id, float target) { Cmd c; c.id = id; c.nParams = 1; c.params[0] = target; return c; }
constexpr int MOVE = 10, PATROL = 15, FIGHT = 16, ATTACK = 20, INTERNAL = 8;
}

KT1_CASE("DRAGPV-PATROL", "a dragged patrol point moves in every holder's list, by its place or by its point, both legs follow") {
	DragPreview d;
	// unit 4 found by its place (index 1); unit 7 by the point; unit 9 holds no such order
	d.Begin({PATROL, 100.0f, 200.0f}, {{7, -1}, {4, 1, 100, 200}}, {});
	std::vector<Cmd> a{At(PATROL, 0, 0), At(PATROL, 100, 200), At(PATROL, 300, 0)};
	KT1_CHECK(!d.Apply(4, a));                       // pressed, not moved yet: nothing changes
	d.To(150.0f, 6.0f, 250.0f);
	KT1_CHECK(d.Shown());
	KT1_CHECK(d.Apply(4, a));
	KT1_CHECK_EQ(a[1].params[0], 150.0f);
	KT1_CHECK_EQ(a[1].params[2], 250.0f);
	KT1_CHECK_EQ(a[0].params[0], 0.0f);              // the points before and after stay: the legs into and out of it follow
	KT1_CHECK_EQ(a[2].params[0], 300.0f);
	std::vector<Cmd> b{At(MOVE, 100, 200), At(PATROL, 100, 200), At(FIGHT, 100, 200, INTERNAL)};
	KT1_CHECK(d.Apply(7, b, INTERNAL));
	KT1_CHECK_EQ(b[0].params[0], 100.0f);            // another kind of order at the same point stays
	KT1_CHECK_EQ(b[1].params[0], 150.0f);
	KT1_CHECK_EQ(b[2].params[0], 150.0f);            // the engine's own leading fight at the point follows
	std::vector<Cmd> c{At(PATROL, 100, 200)};
	KT1_CHECK(!d.Apply(9, c));
	KT1_CHECK_EQ(c[0].params[0], 100.0f);
}

KT1_CASE("DRAGPV-SLOT", "a formation slot found by its place moves though its own point differs from the grabbed one") {
	DragPreview d;
	d.Begin({MOVE, 100.0f, 200.0f}, {{3, 0, 112, 196}}, {});
	d.To(400.0f, 0.0f, 400.0f);
	std::vector<Cmd> a{At(MOVE, 112, 196), At(MOVE, 500, 500)};
	KT1_CHECK(d.Apply(3, a));
	KT1_CHECK_EQ(a[0].params[0], 400.0f);
	KT1_CHECK_EQ(a[1].params[0], 500.0f);
	// the order there changed kind (the unit moved on): found by its point instead, here none
	std::vector<Cmd> b{At(ATTACK, 112, 196)};
	KT1_CHECK(!d.Apply(3, b));
	std::vector<Cmd> changed{At(MOVE, 700, 800)};
	KT1_CHECK(!d.Apply(3, changed));
	KT1_CHECK_EQ(changed[0].params[0], 700.0f);
}

KT1_CASE("DRAGPV-HOLDERS", "point preview follows its own slot after a completed prefix, never an unrelated queue") {
	DragPreview d;
	d.Begin({PATROL, 100, 200}, {{4, 1, 112, 196}}, {});
	d.To(500, 0, 600);
	std::vector<Cmd> unrelated{At(PATROL, 0, 0), At(PATROL, 900, 900)};
	KT1_CHECK(!d.Apply(5, unrelated));
	std::vector<Cmd> route{At(PATROL, 112, 196), At(PATROL, 900, 900)};
	KT1_CHECK(d.Apply(4, route));
	KT1_CHECK_EQ(route[0].params[0], 500.0f);
	KT1_CHECK_EQ(route[1].params[0], 900.0f);
	std::vector<Cmd> active{At(FIGHT, 112, 196, INTERNAL), At(PATROL, 112, 196)};
	KT1_CHECK(d.Apply(4, active, INTERNAL));
	KT1_CHECK_EQ(active[0].params[0], 500.0f);
	KT1_CHECK_EQ(active[1].params[0], 500.0f);
	d.Release(false);
	std::vector<Cmd> cancelled{At(PATROL, 112, 196)};
	KT1_CHECK(!d.Apply(4, cancelled));
}

KT1_CASE("DRAGPV-RALLY-VISIT", "A-B-A keeps its final flag when the first A moves, even during drop readback") {
	const auto a = At(MOVE, 100, 200), b = At(MOVE, 200, 300);
	const std::vector<Cmd> route{a, b, a};
	DragPreview d;
	d.Begin({MOVE, 100, 200}, {{5, 0, 100, 200, true}}, {});
	d.To(400, 0, 500);
	auto own = route, rally = route;
	KT1_CHECK(!d.Apply(5, own));   // a mobile factory's own orders are a different list
	KT1_CHECK(d.Apply(5, rally, 0, true));
	KT1_CHECK_EQ(rally[0].params[0], 400.0f);
	KT1_CHECK_EQ(rally[1].params[0], 200.0f);
	KT1_CHECK_EQ(rally[2].params[0], 100.0f);
	d.Release(true);
	KT1_CHECK(!d.Apply(5, rally, 0, true));
	KT1_CHECK_EQ(rally[2].params[0], 100.0f);
	d.Begin({MOVE, 100, 200}, {{5, 2, 100, 200, true}}, {});
	d.To(400, 0, 500);
	rally = route;
	KT1_CHECK(d.Apply(5, rally, 0, true));
	KT1_CHECK_EQ(rally[0].params[0], 100.0f);
	KT1_CHECK_EQ(rally[2].params[0], 400.0f);
	d.Release(false);
	rally = route;
	KT1_CHECK(!d.Apply(5, rally, 0, true));
}

KT1_CASE("DRAGPV-RALLY-SHARED", "each shared rally and each inherited order uses its own visit index") {
	const auto a = At(MOVE, 100, 200), b = At(MOVE, 200, 300);
	DragPreview d;
	d.Begin({MOVE, 100, 200}, {{5, 0, 100, 200, true}, {7, 1, 100, 200, true}, {7, 0, 100, 200}}, {});
	d.To(400, 0, 500);
	KT1_CHECK_EQ(d.Units().size(), 2u);
	std::vector<Cmd> origin{a, b, a}, peer{b, a, a}, own{a, b, a};
	KT1_CHECK(d.Apply(5, origin, 0, true));
	KT1_CHECK(d.Apply(7, peer, 0, true));
	KT1_CHECK(d.Apply(7, own));
	KT1_CHECK_EQ(origin[0].params[0], 400.0f);
	KT1_CHECK_EQ(peer[1].params[0], 400.0f);
	KT1_CHECK_EQ(peer[2].params[0], 100.0f);
	KT1_CHECK_EQ(own[0].params[0], 400.0f);
	std::vector<Cmd> changed{a, b};
	KT1_CHECK(!d.Apply(7, changed, 0, true));   // rally slot 1 changed, do not grab slot 0
	KT1_CHECK(!d.Apply(8, changed, 0, true));
}

KT1_CASE("DRAGPV-RALLY-PRODUCT", "a product can complete a prefix but must not transfer the drag to the return visit") {
	const auto a = At(MOVE, 100, 200), b = At(MOVE, 200, 300);
	DragPreview d;
	d.Begin({MOVE, 100, 200}, {{7, 1, 100, 200, false, 1}}, {});
	d.To(400, 0, 500);
	std::vector<Cmd> shifted{a, b, a}, advanced{b, a}, last{a};
	KT1_CHECK(d.Apply(7, shifted));
	KT1_CHECK_EQ(shifted[0].params[0], 400.0f);
	KT1_CHECK_EQ(shifted[2].params[0], 100.0f);
	KT1_CHECK(!d.Apply(7, advanced));
	KT1_CHECK(!d.Apply(7, last));
	std::vector<Cmd> appended{b, a, b, a, a};
	KT1_CHECK(!d.Apply(7, appended));   // never jump forward onto another visit
	d.Release(true);
	KT1_CHECK(!d.Apply(7, shifted));
}

KT1_CASE("DRAGPV-RALLY-FALLBACK", "an unindexed point preview moves one matching visit only") {
	DragPreview d;
	d.Begin({MOVE, 100, 200}, {{5, -1, 0, 0, true}}, {});
	d.To(400, 0, 500);
	std::vector<Cmd> route{At(PATROL, 100, 200), At(MOVE, 100, 200), At(MOVE, 100, 200)};
	KT1_CHECK(d.Apply(5, route, 0, true));
	KT1_CHECK_EQ(route[0].params[0], 100.0f);
	KT1_CHECK_EQ(route[1].params[0], 400.0f);
	KT1_CHECK_EQ(route[2].params[0], 100.0f);
}

KT1_CASE("DRAGPV-TARGET", "an order on a unit is read as a point at the pointer while dragged") {
	DragPreview d;
	d.Begin({ATTACK, 0.0f, 0.0f, 42.0f}, {{5, -1}}, {});
	d.To(10.0f, 1.0f, 20.0f);
	std::vector<Cmd> a{On(ATTACK, 42.0f), On(ATTACK, 43.0f)};
	KT1_CHECK(d.Apply(5, a));
	KT1_CHECK_EQ(a[0].nParams, 3);
	KT1_CHECK_EQ(a[0].params[2], 20.0f);
	KT1_CHECK_EQ(a[1].nParams, 1);
}

KT1_CASE("DRAGPV-FERRY", "a ferry route's dragged point is read at the pointer for its beacons only") {
	DragPreview d;
	d.Begin({MOVE, 0.0f, 0.0f}, {}, {{11, 2}, {12, 2}});
	d.To(70.0f, 0.0f, 80.0f);
	float x = 1, z = 1;
	KT1_CHECK(d.Ferry(11, 2, x, z));
	KT1_CHECK_EQ(x, 70.0f);
	KT1_CHECK_EQ(z, 80.0f);
	x = 1;
	KT1_CHECK(!d.Ferry(11, 1, x, z));
	KT1_CHECK(!d.Ferry(13, 2, x, z));
	KT1_CHECK_EQ(x, 1.0f);
	KT1_CHECK(d.Ferries());
}

KT1_CASE("DRAGPV-RELEASE", "the drop shows until it reads back (at most HOLD_S); a click without a move shows nothing; the revision marks redraws") {
	DragPreview d;
	const unsigned r0 = d.Revision();
	d.Begin({MOVE, 100.0f, 200.0f}, {{1, -1}}, {});
	const unsigned r1 = d.Revision();
	KT1_CHECK(r1 != r0);
	d.To(5.0f, 0.0f, 5.0f);
	const unsigned r2 = d.Revision();
	KT1_CHECK(r2 != r1);
	d.To(5.0f, 0.0f, 5.0f);
	KT1_CHECK_EQ(d.Revision(), r2);                  // the same point: no redraw
	d.Release(true);
	KT1_CHECK(d.Shown());
	d.Age(DragPreview::HOLD_S * 0.5f);
	KT1_CHECK(d.Shown());
	std::vector<Cmd> a{At(MOVE, 5, 5)};               // read back changed: nothing at the old point, the list is its own
	KT1_CHECK(!d.Apply(1, a));
	d.Age(DragPreview::HOLD_S);
	KT1_CHECK(!d.Shown());
	KT1_CHECK(d.Revision() != r2);
	KT1_CHECK_EQ(static_cast<int>(d.LastUnits().size()), 1);   // the last drag's lists are read again once more
	d.Begin({MOVE, 100.0f, 200.0f}, {{1, -1}}, {});
	d.Release(false);
	KT1_CHECK(!d.Shown());
}
