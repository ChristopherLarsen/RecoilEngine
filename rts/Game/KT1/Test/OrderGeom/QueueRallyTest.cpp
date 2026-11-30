/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core tests: replace/append feedback (hud_queuefeedback.lua) and the factory rally decal (hud_rally.lua), ported.
// Expected values are the Lua's formulas worked by hand.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "Game/KT1/Core/OrderGeom/QueueRally.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::OrderGeom;

namespace {
bool Near(double a, double b) { return std::fabs(a - b) <= 1e-9 * std::max(double(1), std::fabs(b)); }
}

KT1_CASE("OQR-01", "the route key skips the unit's own position and floors by 8 elmos, negatives included") {
	const std::vector<V3> pts = {{3, 0, 3}, {17, 5, 31}, {-1, 0, 8}};
	KT1_CHECK_EQ(RouteKey(pts), std::string("2:3|-1:1"));
	KT1_CHECK_EQ(RouteKey({{1, 1, 1}}), std::string(""));
}

KT1_CASE("OQR-02", "a plain order ghosts the old route once; the same route within 0.05 s draws once; not watched: nothing") {
	QueueFeedback q;
	q.SetLast({{1, {{0, 0, 0}, {80, 0, 80}}}, {2, {{5, 0, 5}, {80, 0, 80}}}, {3, {{0, 0, 0}}}});
	q.OnCommand(1, false, false, nullptr, 0, 10);
	q.OnCommand(2, false, false, nullptr, 0, 10.01);   // same key, inside 0.05 s
	q.OnCommand(3, false, false, nullptr, 0, 10);      // a single point: no ghost
	q.OnCommand(9, false, false, nullptr, 0, 10);      // not watched
	KT1_CHECK_EQ(q.replaced, 1);
	q.OnCommand(2, false, false, nullptr, 0, 10.1);    // later: a second ghost
	KT1_CHECK_EQ(q.replaced, 2);
}

KT1_CASE("OQR-03", "shift appends at the point with place n+1, deduped within 16 elmos and 0.05 s; a shift build order shows nothing") {
	QueueFeedback q;
	q.SetLast({{1, {{0, 0, 0}}}, {2, {{0, 0, 0}}}});
	const V3 p{100, 7, 200}, near{110, 7, 190}, far{120, 7, 200};
	q.OnCommand(1, true, false, &p, 3, 5);
	q.OnCommand(2, true, false, &near, 3, 5.02);
	q.OnCommand(2, true, false, &far, 3, 5.02);
	q.OnCommand(1, true, true, &p, 3, 9);
	KT1_CHECK_EQ(q.appended, 2);
	KT1_CHECK_EQ(q.Appends()[0].n, 4);
	KT1_CHECK_EQ(q.replaced, 0);
}

KT1_CASE("OQR-04", "the frame: ghost fades and sinks over 0.6 s, ring grows over 0.8 s, both dropped after; newest first") {
	QueueFeedback q;
	q.SetLast({{1, {{0, 0, 0}, {80, 0, 80}}}, {2, {{0, 0, 0}, {800, 0, 80}}}});
	const V3 p{100, 7, 200};
	q.OnCommand(1, false, false, nullptr, 0, 0);
	q.OnCommand(2, false, false, nullptr, 0, double(3) / 10);
	q.OnCommand(1, true, false, &p, 0, 0);
	std::vector<GhostDraw> g; std::vector<AppendDraw> a;
	q.Frame(double(45) / 100, g, a);
	KT1_CHECK_EQ(int(g.size()), 2);
	KT1_CHECK_EQ(int(g[0].index), 1);
	const double f0 = 1 - (double(45) / 100) / (double(6) / 10);   // the older one
	KT1_CHECK(Near(g[1].alpha, double(8) / 10 * f0) && Near(g[1].sink, 4 - 8 * (1 - f0)) && Near(g[1].ring, 7 * f0 + 2));
	const double fa = (double(45) / 100) / (double(8) / 10);
	KT1_CHECK(a.size() == 1 && Near(a[0].alpha, 1 - fa) && Near(a[0].ring, 10 + 22 * fa) && Near(a[0].textDy, 8 + 14 * fa));
	q.Frame(double(7) / 10, g, a);
	KT1_CHECK_EQ(int(g.size()), 1);
	KT1_CHECK_EQ(int(q.Ghosts().size()), 1);
	q.Frame(double(81) / 100, g, a);
	KT1_CHECK(a.empty() && q.Appends().empty());
	q.Frame(double(91) / 100, g, a);
	KT1_CHECK(g.empty());
}

KT1_CASE("OQR-05", "the rally: the last family order with a point; n counts them; others and pointless ones are skipped") {
	std::vector<RallyOrder> o = {{10, true, {1, 0, 2}}, {5, true, {9, 9, 9}}, {25, false, {}}, {90, true, {30, 0, 40}}};
	Rally r;
	KT1_CHECK(RallyOf(o, r) && r.n == 2 && r.cmd == 90 && r.p[0] == 30 && r.p[2] == 40);
	KT1_CHECK(!RallyOf({{5, true, {}}}, r));
	KT1_CHECK(RallyFamily(39404) && RallyFamily(16) && !RallyFamily(70));
	Rally k; k.n = 3; k.p = {12.5, 0, -3.4};
	KT1_CHECK_EQ(RallyKey(&k), std::string("3:12:-3"));
	KT1_CHECK_EQ(RallyKey(nullptr), std::string(""));
}

KT1_CASE("OQR-06", "the rally decal rises once on a set or a change (0.2 to 1 over 0.45 s), not on the first sight") {
	RallyMarks m;
	Rally r; r.n = 1; r.p = {100, 0, 100};
	double k = 0;
	KT1_CHECK(m.Frame(7, &r, 0, k) && k == 1);          // first sight: no rise
	r.p = {200, 0, 100};
	KT1_CHECK(m.Frame(7, &r, 1, k) && Near(k, double(2) / 10));
	KT1_CHECK(m.Frame(7, &r, double(1) + double(9) / 40, k) && Near(k, double(2) / 10 + double(8) / 10 / 2));
	KT1_CHECK(m.Frame(7, &r, 2, k) && k == 1 && !m.Rising(7));
	m.OnRallyOrder(7, 3);
	KT1_CHECK(m.Rising(7));
	KT1_CHECK(!m.Frame(7, nullptr, 3, k));
	m.OnClear(7);
	KT1_CHECK(!m.Rising(7));
}

KT1_CASE("OQR-07", "the decal: ring of 41 steps at R and R - 1.6, flag pole and pennant at 0.9 of the inner radius, +v north") {
	RallyMarks m;
	std::vector<XZ> ring, pole, pen;
	m.Decal(100, 200, 1, ring, pole, pen);
	const double R = double(25) / 10 * 8 / 2, ri = R - double(16) / 10, f = ri * (double(9) / 10);
	KT1_CHECK_EQ(int(ring.size()), 82);
	KT1_CHECK(Near(ring[0][0], 100 + R) && Near(ring[1][0], 100 + ri) && Near(ring[0][1], 200));
	KT1_CHECK(pole.size() == 4 && Near(pole[2][0], 100 - double(2) / 10 * f) && Near(pole[2][1], 200 - double(5) / 10 * f));
	KT1_CHECK(pen.size() == 3 && Near(pen[1][0], 100 + double(4) / 10 * f) && Near(pen[1][1], 200 - double(28) / 100 * f));
}
