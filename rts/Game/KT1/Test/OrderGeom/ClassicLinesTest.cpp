/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/OrderGeom ClassicLines: the port of hud_orderlines' families and waypoint glyphs and orderline_geom's grouping (D12).

#include "../KT1Test.h"

#include <cmath>
#include <vector>

#include "Game/KT1/Core/OrderGeom/ClassicLines.h"
#include "Game/KT1/Core/OrderGeom/RibbonGeom.h"

using namespace KT1::Core::OrderGeom;

namespace {
LuaNumber Cos(LuaNumber a) { return std::cos(a); }
LuaNumber Sin(LuaNumber a) { return std::sin(a); }
Entry E(int unit, LuaNumber x, LuaNumber z, std::vector<std::array<LuaNumber, 2>> pts, int id = 10) {
	Entry e;
	e.unit = unit; e.x = x; e.z = z;
	for (const auto& p : pts) { Leg l; l.id = id; l.fam = FamilyOf(id); l.x = p[0]; l.z = p[1]; e.legs.push_back(l); }
	return e;
}
}

KT1_CASE("ORDLINE-FAMILY", "hud_orderlines FAMILY, NODRAW and the default style (GEOM.Kind)") {
	KT1_CHECK(FamilyOf(-5) == Fam::Construction);
	KT1_CHECK(FamilyOf(0) == Fam::None);
	KT1_CHECK(FamilyOf(5) == Fam::None);
	KT1_CHECK(FamilyOf(10) == Fam::Movement);
	KT1_CHECK(FamilyOf(39404) == Fam::Hostile);
	KT1_CHECK(FamilyOf(80) == Fam::Logistics);
	KT1_CHECK(FamilyOf(90) == Fam::Construction);
	KT1_CHECK(FamilyOf(105) == Fam::Special);
	KT1_CHECK(FamilyOf(70) == Fam::Default);
	KT1_CHECK(FamilyOf(12345) == Fam::None);
}

KT1_CASE("ORDLINE-GLYPH", "waypoint glyphs: move and guard ring only, attack eight bracket arms, load and unload scaled by 1/0.7") {
	const SegTrig t{Cos, Sin, 3.14159265358979323846f};
	KT1_CHECK(Segs(MarkKind::Move, 7.0f, t).empty());
	KT1_CHECK(Ringed(MarkKind::Guard) && Segs(MarkKind::Guard, 7.0f, t).empty());
	KT1_CHECK_EQ(Segs(MarkKind::Attack, 7.0f, t).size(), static_cast<size_t>(8));
	KT1_CHECK_EQ(Segs(MarkKind::Capture, 7.0f, t).size(), static_cast<size_t>(7));
	KT1_CHECK_EQ(Segs(MarkKind::Ferry, 7.0f, t).size(), static_cast<size_t>(5));
	const auto u = Segs(MarkKind::Unload, 7.0f, t);
	KT1_CHECK_EQ(u[0].x1, -0.7f * 7.0f * (1 / 0.7f));
	KT1_CHECK(!Ringed(MarkKind::Load));
}

KT1_CASE("ORDLINE-GROUP", "same orders to the same points share one group at the mean; far members, other targets and factories alone") {
	std::vector<Entry> es;
	es.push_back(E(1, 100, 100, {{1000, 1000}, {1200, 1000}}));
	es.push_back(E(2, 140, 100, {{1004, 1000}, {1200, 1004}}));
	es.push_back(E(3, 2000, 100, {{1000, 1000}, {1200, 1000}}));    // 1,900 elmos away: its own line
	es.push_back(E(4, 120, 100, {{1000, 1000}}));                    // a shorter queue: another signature
	es.push_back(E(5, 120, 100, {{1000, 1000}, {1200, 1000}}, 20));  // other orders
	Entry fac = E(6, 120, 100, {{1000, 1000}, {1200, 1000}});
	fac.factory = true;
	es.push_back(fac);
	const auto g = Groups(es);
	KT1_CHECK_EQ(g.size(), static_cast<size_t>(5));
	KT1_CHECK_EQ(g[0].n, 2);
	KT1_CHECK_EQ(g[0].x, 120.0f);
	KT1_CHECK_EQ(g[0].legs[0].x, 1002.0f);
	KT1_CHECK_EQ(g[0].legs[1].z, 1002.0f);
	KT1_CHECK_EQ(g[0].leader, 0);
	KT1_CHECK_EQ(g[4].n, 1);
}

KT1_CASE("ORDLINE-TRANSPORT-654BC2", "transport, ferry and load lines use the original's transport colour 654bc2") {
	using namespace KT1::Core::OrderGeom;
	const auto& l = PaletteNew(Fam::Logistics);
	KT1_CHECK(l[0] == 101.0f / 255.0f && l[1] == 75.0f / 255.0f && l[2] == 194.0f / 255.0f);
	const auto f = FerryColour(false);
	KT1_CHECK(f[0] == l[0] && f[1] == l[1] && f[2] == l[2] && f[3] == 0.67f);
}
