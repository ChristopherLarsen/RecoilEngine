/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/OrderGeom FormationCentres (UI-153 R27): a formation's slot legs draw at the move's centre and share one line,
// however wide the formation.

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Core/OrderGeom/FormationCentres.h"
#include "Game/KT1/Core/OrderGeom/RibbonGroups.h"

using namespace KT1::Core::OrderGeom;

namespace {
LuaNumber Powf(LuaNumber a, LuaNumber b) { return std::pow(a, b); }
const Pow PW{Powf};

REntry Slotted(const FormationCentres& book, int unit, LuaNumber x, LuaNumber z, const float (*slots)[2], int n) {
	REntry e;
	e.unit = unit; e.x = x; e.z = z;
	for (int i = 0; i < n; ++i) {
		RLeg l; l.id = 10; l.fam = Fam::Movement; l.x = slots[i][0]; l.z = slots[i][1]; l.shape = ShapeOf(10);
		float cx = 0, cz = 0;
		if (book.Centre(unit, l.x, l.z, cx, cz)) { l.x = cx; l.z = cz; l.centred = true; }
		e.legs.push_back(l);
	}
	return e;
}
}

KT1_CASE("RIBBON-FORM-BOOK", "UI-153 R27: a slot leg reads back its move's centre; a fresh order replaces, a queued one adds; other points and units miss; prune drops") {
	FormationCentres b;
	b.Note(1, 100, 200, 0, 0, false);
	b.Note(1, 900, 200, 800, 0, true);
	float cx = -1, cz = -1;
	KT1_CHECK(b.Centre(1, 100.2f, 199.8f, cx, cz) && cx == 0 && cz == 0);
	KT1_CHECK(b.Centre(1, 900, 200, cx, cz) && cx == 800 && cz == 0);
	KT1_CHECK(b.Centre(1, 101.9f, 203.8f, cx, cz) && cx == 0 && cz == 0);   // the engine snaps the order point (L20247)
	KT1_CHECK(!b.Centre(1, 110, 200, cx, cz));
	KT1_CHECK(!b.Centre(2, 100, 200, cx, cz));
	b.Note(1, 50, 50, 10, 10, false);
	KT1_CHECK(!b.Centre(1, 100, 200, cx, cz));
	for (int i = 0; i < 100; ++i) b.Note(3, static_cast<float>(i), 0, 0, 0, true);
	KT1_CHECK(!b.Centre(3, 0, 0, cx, cz) && b.Centre(3, 99, 0, cx, cz));    // the oldest go past MAX_LEGS
	b.Prune([](int u) { return u != 3; });
	KT1_CHECK_EQ(b.Units(), static_cast<size_t>(1));
}

KT1_CASE("RIBBON-FORM-WIDE", "UI-153 R27: 400 units of one 2-point formation move, slots 1,000 elmos wide, make one group at the centres; a plain move beside stays apart") {
	FormationCentres book;
	RibbonGrouper g;
	int first = -1;
	for (int u = 0; u < 400; ++u) {
		const float ox = static_cast<float>((u % 20) * 50), oz = static_cast<float>((u / 20) * 50);   // a 950 by 950 block
		const float slots[2][2] = {{3000 + ox, 3000 + oz}, {6000 + ox, 3000 + oz}};
		book.Note(u, slots[0][0], slots[0][1], 3475, 3475, false);
		book.Note(u, slots[1][0], slots[1][1], 6475, 3475, true);
		const int h = g.Add(Slotted(book, u, ox, oz, slots, 2), PW);
		if (u == 0) first = h;
		KT1_CHECK_EQ(h, first);
	}
	KT1_CHECK_EQ(g.list.size(), static_cast<size_t>(1));
	KT1_CHECK(g.pool[first].legs[0].x == 3475 && g.pool[first].legs[1].x == 6475 && g.pool[first].legs[1].z == 3475);
	const float plain[2][2] = {{3000, 3000}, {6000, 3000}};
	KT1_CHECK(g.Add(Slotted(book, 999, 0, 0, plain, 2), PW) != first);  // not a formation leg: the old nearness rule
}

KT1_CASE("RIBBON-FORM-ROUTE", "UI-153 R27: the per-unit route steps ahead of a centred formation leg are not drawn; a plain queue keeps them") {
	std::vector<RLeg> legs(3);
	legs[0].id = 10; legs[1].id = 10; legs[2].id = 10; legs[2].centred = true;
	KT1_CHECK_EQ(FormationCentres::RouteHead(legs, 10), static_cast<size_t>(2));
	legs[2].centred = false;
	KT1_CHECK_EQ(FormationCentres::RouteHead(legs, 10), static_cast<size_t>(0));
	legs[0].centred = true;
	KT1_CHECK_EQ(FormationCentres::RouteHead(legs, 10), static_cast<size_t>(0));
	legs[0].centred = false; legs[1].id = 20; legs[2].centred = true;   // an attack before the formation leg stays
	KT1_CHECK_EQ(FormationCentres::RouteHead(legs, 10), static_cast<size_t>(0));
}

KT1_CASE("RIBBON-FORM-PATROL", "UI-153 R27: a formation patrol's members, each at its own point of the loop, make one group; another loop stays apart") {
	const auto loop = [&](int unit, LuaNumber x, int turn, LuaNumber shift) {
		const LuaNumber pts[3][2] = {{1000, 3000}, {1600, 3000}, {2000 + shift, 3000}};
		REntry e;
		e.unit = unit; e.x = x; e.z = 3000;
		for (int i = 0; i < 3; ++i) {
			RLeg l; l.id = 15; l.fam = Fam::Movement; l.x = pts[(i + turn) % 3][0]; l.z = pts[(i + turn) % 3][1]; l.centred = true;
			e.legs.push_back(l);
		}
		RLeg c;
		KT1_CHECK(PatrolClosing(e.legs, c));
		e.legs.push_back(c);
		return e;
	};
	RibbonGrouper g;
	const int first = g.Add(loop(0, 900, 0, 0), PW);
	for (int u = 1; u < 20; ++u) KT1_CHECK_EQ(g.Add(loop(u, 900 + u * 30, u % 3, 0), PW), first);
	KT1_CHECK_EQ(g.list.size(), static_cast<size_t>(1));
	const auto& gl = g.pool[first].legs;   // the loop in the lead's order, not an average of turned points
	KT1_CHECK(gl.size() == 4 && gl[0].x == 1000 && gl[1].x == 1600 && gl[2].x == 2000 && gl[3].x == 1000 && gl[3].closing);
	KT1_CHECK(g.Add(loop(99, 900, 1, 900), PW) != first);   // a loop through another point
	std::vector<RLeg> plain = loop(0, 0, 0, 0).legs;
	plain[1].id = 10;
	KT1_CHECK(!PatrolLoop(plain));
}
