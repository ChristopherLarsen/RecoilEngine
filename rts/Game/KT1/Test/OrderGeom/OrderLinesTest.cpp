/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core tests: the order lines widget's own rules (hud_orderlines.lua), ported. Expected values worked from the Lua.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "Game/KT1/Core/OrderGeom/OrderLines.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::OrderGeom;

namespace {
bool Near(double a, double b) { return std::fabs(a - b) <= 1e-9 * std::max(double(1), std::fabs(b)); }
CmdIds Recoil() {   // Recoil's CMD ids
	CmdIds c;
	c.MOVE = 10; c.PATROL = 15; c.FIGHT = 16; c.ATTACK = 20; c.AREA_ATTACK = 21; c.GUARD = 25; c.REPAIR = 40; c.RECLAIM = 90;
	c.RESTORE = 110; c.RESURRECT = 125; c.CAPTURE = 130; c.LOAD_UNITS = 75; c.UNLOAD_UNITS = 80; c.LOAD_ONTO = 76;
	c.UNLOAD_UNIT = 81; c.MANUALFIRE = 105; c.STOP = 0; c.WAIT = 5; c.SELFD = 65;
	return c;
}
bool Point(const std::vector<double>& p, V3& out) {
	if (p.size() >= 3) { out = {p[0], p[1], p[2]}; return true; }
	return false;
}
}

KT1_CASE("OLIN-01", "the widget's families; ferry, teleport, sacrifice, launches and dock by id") {
	auto f = LinesFamily(Recoil());
	KT1_CHECK(f[20] == "hostile" && f[39404] == "hostile" && f[105] == "special" && f[15] == "movement");
	KT1_CHECK(f[81] == "logistics" && f[125] == "construction" && f[39402] == "logistics" && f[39520] == "special");
	KT1_CHECK(f[39511] == "hostile" && f[39500] == "construction" && !f.count(5));
}

KT1_CASE("OLIN-02", "an INSERT acknowledges only the player's order at the queue's end, never the waypoint step") {
	int id = 1; std::vector<double> p = {-1, 10, 0, 5, 6, 7};
	KT1_CHECK(UnwrapInsert(39401, id, p) && id == 10 && p.size() == 3 && p[0] == 5);
	id = 1; p = {0, 10, 0, 5, 6, 7};
	KT1_CHECK(!UnwrapInsert(39401, id, p));
	id = 1; p = {-1, 39401, 0, 5, 6, 7};
	KT1_CHECK(!UnwrapInsert(39401, id, p));
}

KT1_CASE("OLIN-03", "acks: one per place within 0.05 s, none for reclaim or a no-family order; move gets the chevron away from the selection") {
	AckList L(Recoil(), DesignAckValues());
	const std::vector<double> sel = {0, 0};
	KT1_CHECK(L.OnCommand(1, 10, {100, 0, 0}, Point, 0, 5, sel));
	KT1_CHECK(!L.OnCommand(2, 10, {110, 0, 5}, Point, 0, double(5) + double(1) / 100, sel));
	KT1_CHECK(!L.OnCommand(1, 90, {300, 0, 0}, Point, 0, 6, sel));
	KT1_CHECK(!L.OnCommand(1, 5, {400, 0, 0}, Point, 0, 6, sel));
	KT1_CHECK(L.OnCommand(1, -7, {500, 0, 0}, Point, 0, 6, sel));
	const auto& a = L.Acks();
	KT1_CHECK(a.size() == 2 && a[0].hasDir && Near(a[0].dx, 1) && Near(a[0].dz, 0) && a[1].def == 7 && !a[1].hasDir);
}

KT1_CASE("OLIN-04", "a formation leaves one mark; its units' slot moves within 3 s leave none, once each") {
	AckList L(Recoil(), DesignAckValues());
	L.Formation(10, 50, 0, 50, 0, {1, 2}, 0);
	KT1_CHECK(!L.OnCommand(1, 10, {900, 0, 0}, Point, 0, 1, {}));
	KT1_CHECK(L.OnCommand(1, 10, {1900, 0, 0}, Point, 0, 1, {}));   // its one slot order is spent
	KT1_CHECK(L.OnCommand(2, 10, {2900, 0, 0}, Point, 0, 4, {}));   // past the window
	KT1_CHECK_EQ(int(L.Acks().size()), 3);
}

KT1_CASE("OLIN-05", "the frame: the first drawn frame starts the clock; kinds use the mark timeline, builds the model mark's 0.7 s") {
	AckList L(Recoil(), DesignAckValues());
	L.OnCommand(1, 20, {100, 0, 0}, Point, 0, 0, {});
	L.OnCommand(1, -7, {500, 0, 0}, Point, 0, 0, {});
	std::vector<AckDraw> d;
	L.Frame(10, d);                             // late first frame: age 0
	KT1_CHECK(d.size() == 2 && d[1].kind == "attack" && Near(d[1].alpha, 1) && d[0].kind.empty() && d[0].k == 0);
	L.Frame(double(10) + double(6) / 10, d);    // attack lives 0.55: gone; the build mark at 0.6 / 0.7
	KT1_CHECK(d.size() == 1 && d[0].index == 0 && Near(d[0].k, (double(6) / 10) / (double(7) / 10)));
	L.Frame(11, d);
	KT1_CHECK(d.empty() && L.Acks().empty());
}

KT1_CASE("OLIN-06", "mark size: clamped px times the view height over 1440, half size in elmos; nothing under 0.5 px per unit") {
	const AckMark am(DesignAckValues());
	double px = 0, r = 0;
	KT1_CHECK(!MarkSize(am, "move", double(4) / 10, 1, 1440, px, r));
	KT1_CHECK(MarkSize(am, "move", 26, 1, 720, px, r));
	const double want = am.ClampPx(am.SizePx("move", 26)) / 2;
	KT1_CHECK(Near(px, want) && Near(r, want / 26 * 4));
}

KT1_CASE("OLIN-07", "the destination decal: ringed kinds ring, patrol adds the inner ring, unlisted kinds the plain circle") {
	const AckMark am(DesignAckValues());
	const Decal mv = DestinationDecal(am, 10), pa = DestinationDecal(am, 15), at = DestinationDecal(am, 20), no = DestinationDecal(am, 5);
	KT1_CHECK(mv.ring && mv.segs.empty() && !mv.plain);
	KT1_CHECK(pa.ring && pa.inner);
	KT1_CHECK(!at.ring && at.segs.size() == 8);
	KT1_CHECK(no.plain);
}

KT1_CASE("OLIN-08", "ETA text m:ss and rank; the look falls back to classic without the ribbon widget") {
	KT1_CHECK_EQ(EtaText(0), std::string("0:00"));
	KT1_CHECK_EQ(EtaText(double(1259) / 10), std::string("2:05"));
	KT1_CHECK(EtaRank("hovered") < EtaRank("selected") && EtaRank("selected") < EtaRank("normal"));
	KT1_CHECK_EQ(Style("", "", "", true), std::string("ribbon"));
	KT1_CHECK_EQ(Style("", "path", "classic", true), std::string("path"));
	KT1_CHECK_EQ(Style("ribbon", "", "", false), std::string("classic"));
	KT1_CHECK_EQ(Style("classic", "ribbon", "", true), std::string("classic"));
}
