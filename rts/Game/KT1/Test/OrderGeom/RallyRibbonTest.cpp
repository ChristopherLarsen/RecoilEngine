/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/OrderGeom RallyRibbon (playtest 1290 bug 7): the rally line runs from the factory's edge to the mark's circle and fades in.

#include "../KT1Test.h"

#include <cmath>
#include <vector>

#include "Game/KT1/Core/OrderGeom/RallyDecal.h"
#include "Game/KT1/Core/OrderGeom/RallyRibbon.h"

using namespace KT1::Core::OrderGeom;

namespace {
LuaNumber P(LuaNumber a, LuaNumber b) { return std::pow(a, b); }
const Pow PW{P};
LuaNumber Flat(LuaNumber, LuaNumber) { return 20.0f; }
bool Near(LuaNumber a, LuaNumber b, LuaNumber e = 0.01f) { return std::fabs(a - b) < e; }
const LuaNumber CIRCLE = RallyLook().decalD / 2;
const RallyBox BOX{100, 100, 0, 1, 32, 32};
}

KT1_CASE("RALLYRIBBON-ENDS", "the line starts at the footprint's edge and ends at the circle's outer edge") {
	const auto c = RallyCut({{100, 0, 100}, {300, 0, 100}}, BOX, CIRCLE);
	KT1_CHECK_EQ(static_cast<int>(c.size()), 2);
	KT1_CHECK(Near(c[0].x, 132) && Near(c[0].z, 100));
	KT1_CHECK(Near(c[1].x, 300 - CIRCLE) && Near(c[1].z, 100));
}

KT1_CASE("RALLYRIBBON-TURNED", "a turned, long footprint (a mobile factory) is left at its own side") {
	RallyBox b{0, 0, 1, 0, 10, 50};                     // facing east: 50 elmos ahead, 10 to the side
	KT1_CHECK(Near(RallyCut({{0, 0, 0}, {200, 0, 0}}, b, CIRCLE)[0].x, 50));
	KT1_CHECK(Near(RallyCut({{0, 0, 0}, {0, 0, 200}}, b, CIRCLE)[0].z, 10));
	b.fx = b.fz = std::sqrt(0.5f);                      // facing between east and south
	KT1_CHECK(Near(RallyCut({{0, 0, 0}, {200, 0, 200}}, b, CIRCLE)[0].x, 50 * std::sqrt(0.5f)));
}

KT1_CASE("RALLYRIBBON-CHAIN", "several rally points in a row: through each of them, the cuts only at the two ends") {
	const auto c = RallyCut({{100, 0, 100}, {110, 0, 110}, {300, 0, 110}, {300, 0, 400}, {100, 0, 400}}, BOX, CIRCLE);
	KT1_CHECK_EQ(static_cast<int>(c.size()), 4);        // the point inside the footprint is not drawn
	KT1_CHECK(Near(c[0].x, 132) && Near(c[0].z, 110));
	KT1_CHECK(Near(c[1].x, 300) && Near(c[1].z, 110));
	KT1_CHECK(Near(c[2].x, 300) && Near(c[2].z, 400));
	KT1_CHECK(Near(c[3].x, 100 + CIRCLE) && Near(c[3].z, 400));
}

KT1_CASE("RALLYRIBBON-NONE", "nothing is drawn for a rally in the factory, at its edge, or without a point") {
	KT1_CHECK(RallyCut({{100, 0, 100}}, BOX, CIRCLE).empty());
	KT1_CHECK(RallyCut({{100, 0, 100}, {110, 0, 90}}, BOX, CIRCLE).empty());
	KT1_CHECK(RallyCut({{100, 0, 100}, {135, 0, 100}}, BOX, CIRCLE).empty());
	std::vector<RallyVertex> v;
	KT1_CHECK_EQ(RallyStrip({}, Flat, RallyRibbonLook(), 0, 1, 1, PW, v), 0);
}

KT1_CASE("RALLYRIBBON-FADE", "clear at the factory, densest and widest at the circle, never fading back") {
	const RallyRibbonLook look;
	std::vector<RallyVertex> v;
	const int n = RallyStrip({{0, 0, 0}, {100, 0, 0}, {100, 0, 100}}, Flat, look, 0, 1, 1, PW, v);
	KT1_CHECK_EQ(n, static_cast<int>(v.size()));
	KT1_CHECK_EQ(v[0].a, 0.0f);
	KT1_CHECK(Near(v.back().a, look.alpha));
	for (size_t i = 2; i < v.size(); i += 2) KT1_CHECK(v[i].a > v[i - 2].a);
	KT1_CHECK(Near(std::fabs(v[1].z - v[0].z), 2 * look.half0));
	KT1_CHECK(Near(std::fabs(v[n - 1].x - v[n - 2].x), 2 * look.half1));
	KT1_CHECK(Near(v.back().y, 20 + RallyLook().lift));   // it meets the mark on the ground
}

KT1_CASE("RALLYRIBBON-FAR", "zoomed out the line keeps its least width on screen; a long line keeps its sample cap") {
	const RallyRibbonLook look;
	std::vector<RallyVertex> v;
	RallyStrip({{0, 0, 0}, {8000, 0, 0}}, Flat, look, 4, 1, 1, PW, v);
	KT1_CHECK(Near(std::fabs(v.back().z - v[v.size() - 2].z), 2 * look.px1 * 4));
	KT1_CHECK(static_cast<int>(v.size()) <= 2 * (look.maxSteps + 2));
}

KT1_CASE("RALLYRIBBON-BEND", "a turn straight back or the same point twice gives finite vertices of bounded width") {
	const RallyRibbonLook look;
	std::vector<RallyVertex> v;
	RallyStrip({{0, 0, 0}, {100, 0, 0}, {100, 0, 0}, {20, 0, 0}, {60, 0, 60}}, Flat, look, 0, 1, 1, PW, v);
	KT1_CHECK(v.size() > 8);
	for (size_t i = 0; i + 1 < v.size(); i += 2) {
		const LuaNumber w = std::hypot(v[i + 1].x - v[i].x, v[i + 1].z - v[i].z);
		KT1_CHECK(w > 0 && w <= 2 * look.half1 * look.miter + 0.01f);
	}
}
