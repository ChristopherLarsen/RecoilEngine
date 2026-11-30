/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/OrderGeom ribbons (D13): orderline_geom's Follow, fan lanes, grouper and slots, and hud_orderribbons' book-keeping and
// ribbon Emit. Expected values from game-build tools/ui/hudstyle/test_orderline_geom.py's fixtures (GEO-03, -04, -09, -10) and
// the Lua run on them (LuaJIT doubles: compared to 0.01 elmo).

#include "../KT1Test.h"

#include <cmath>
#include <map>
#include <vector>

#include "Game/KT1/Core/OrderGeom/RibbonBook.h"
#include "Game/KT1/Core/OrderGeom/RibbonPreview.h"

using namespace KT1::Core::OrderGeom;

namespace {
LuaNumber Powf(LuaNumber a, LuaNumber b) { return std::pow(a, b); }
const Pow PW{Powf};
bool Near(LuaNumber a, LuaNumber b, LuaNumber eps = 0.01f) { return std::fabs(a - b) <= eps; }

// GEO-03's ground: a hill of 80 round (500, 0), a lake below zero for x > 900
LuaNumber Hill(LuaNumber x, LuaNumber z) {
	if (x > 900) return -20;
	const LuaNumber d = std::sqrt((x - 500) * (x - 500) + z * z);
	const LuaNumber h = 80 - d * 0.4f;
	return h > 0 ? h : 0;
}

REntry E(int unit, LuaNumber x, LuaNumber z, LuaNumber tx, LuaNumber tz, int cmd = 10) {
	REntry e;
	e.unit = unit; e.x = x; e.z = z;
	RLeg a; a.id = cmd; a.fam = FamilyOf(cmd); a.x = tx; a.z = tz; a.shape = ShapeOf(cmd);
	RLeg b; b.id = 10; b.fam = Fam::Movement; b.x = tx + 300; b.z = tz; b.shape = ShapeOf(10);
	e.legs = {a, b};
	return e;
}

// a flat world: units with queues; selection by set
class Fake final : public RibbonReader {
public:
	std::map<int, REntry> units;
	std::map<int, bool> sel;
	std::map<int, RFerryFacts> beacons;
	void FerryMarkers(std::vector<int>& out) const override { out.clear(); for (const auto& b : beacons) out.push_back(b.first); }
	bool Ferry(int m, RFerryFacts& out) const override {
		const auto it = beacons.find(m);
		if (it == beacons.end()) return false;
		out = it->second;
		return true;
	}
	LuaNumber Height(LuaNumber, LuaNumber) const override { return 0; }
	bool UnitPos(int u, LuaNumber& x, LuaNumber& z) const override {
		const auto it = units.find(u);
		if (it == units.end()) return false;
		x = it->second.x; z = it->second.z;
		return true;
	}
	bool Stop(int, LuaNumber&, LuaNumber&) const override { return false; }
	bool Radius(int, LuaNumber& r) const override { r = 20; return true; }
	void Footprint(int, LuaNumber& hx, LuaNumber& hz) const override { hx = 16; hz = 16; }
	bool Selected(int u) const override { const auto it = sel.find(u); return it != sel.end() && it->second; }
	bool Entry(int u, int, REntry& out) const override {
		const auto it = units.find(u);
		if (it == units.end()) return false;
		out = it->second;
		out.sel = Selected(u);
		return true;
	}
};
}

KT1_CASE("RIBBON-FOLLOW", "GEO-03: a 1,000-elmo line over the hill and the lake: 7 points, LIFT over flat ground and water, the hilltop, u = length") {
	LuaNumber u = 0;
	const std::vector<FPt> f = Follow({P3{0, 0, 0}, P3{1000, 0, 0}}, Hill, u, 5, RibbonLook{}, PW);
	KT1_CHECK_EQ(f.size(), static_cast<size_t>(7));
	const LuaNumber want[7][3] = {{0, 5, 0}, {285.7143f, 5, 285.7143f}, {309.5238f, 8.8095f, 309.5238f}, {500, 85, 500},
	                              {690.4762f, 8.8095f, 690.4762f}, {714.2857f, 5, 714.2857f}, {1000, 5, 1000}};
	for (size_t i = 0; i < 7 && i < f.size(); ++i) {
		KT1_CHECK(Near(f[i].x, want[i][0]));
		KT1_CHECK(Near(f[i].y, want[i][1]));
		KT1_CHECK(Near(f[i].u, want[i][2]));
	}
	KT1_CHECK(Near(u, 1000));
}

KT1_CASE("RIBBON-FAN", "FanLane: lanes centred in ascending group ids; FanOffset shifts across, linear by length") {
	FanUsers users;
	users[FanCell{0, 0}] = {3, 1, 7};
	KT1_CHECK_EQ(FanLane(users, FanCell{0, 0}, 1), -1.0f);
	KT1_CHECK_EQ(FanLane(users, FanCell{0, 0}, 3), 0.0f);
	KT1_CHECK_EQ(FanLane(users, FanCell{0, 0}, 7), 1.0f);
	KT1_CHECK_EQ(FanLane(users, FanCell{0, 0}, 9), 0.0f);
	KT1_CHECK_EQ(FanLane(users, FanCell{1, 0}, 1), 0.0f);
	const std::vector<P3> o = FanOffset({P3{0, 0, 0}, P3{100, 0, 0}, P3{100, 0, 100}}, 0, 6, PW);
	KT1_CHECK(Near(o[0].x, 0) && Near(o[0].z, 0));
	KT1_CHECK(Near(o[1].x, 97.8787f) && Near(o[1].z, 2.1213f));
	KT1_CHECK(Near(o[2].x, 94) && Near(o[2].z, 100));
	KT1_CHECK(FanCellOf(23.9f, -8.1f, RibbonLook{}) == (FanCell{1, -1}));
}

KT1_CASE("RIBBON-GROUP", "GEO-04/-10: four units with one queue share a group at the mean; a far one alone; leaving refits; the last empties the list") {
	RibbonGrouper g;
	const int a = g.Add(E(1, 0, 0, 1000, 0), PW);
	KT1_CHECK_EQ(g.Add(E(2, 40, 0, 1000, 0), PW), a);
	KT1_CHECK_EQ(g.Add(E(3, 0, 40, 1000, 0), PW), a);
	KT1_CHECK_EQ(g.Add(E(4, 40, 40, 1004, 0), PW), a);
	const int far = g.Add(E(5, 3000, 3000, 1000, 0), PW);
	KT1_CHECK(far != a);
	KT1_CHECK_EQ(g.pool[a].n, 4);
	KT1_CHECK(Near(g.pool[a].x, 20) && Near(g.pool[a].legs[0].x, 1001));
	KT1_CHECK_EQ(g.Add(E(6, 0, 0, 1000, 0, 16), PW) != a, true);          // GEO-05: another order
	KT1_CHECK_EQ(g.Add(E(7, 40, 0, 1040, 0), PW) != a, true);             // another point
	KT1_CHECK_EQ(g.Remove(4, PW), a);
	KT1_CHECK_EQ(g.pool[a].n, 3);
	KT1_CHECK(Near(g.pool[a].x, 13.3333f));
	KT1_CHECK_EQ(g.list.size(), static_cast<size_t>(4));
	for (const int u : {1, 2, 3, 5, 6, 7}) g.Remove(u, PW);
	KT1_CHECK(g.list.empty());
	REntry fac = E(8, 0, 0, 1000, 0);
	fac.factory = true;
	const int f1 = g.Add(fac, PW);
	REntry fac2 = E(9, 0, 0, 1000, 0);
	fac2.factory = true;
	KT1_CHECK(g.Add(fac2, PW) != f1);                                      // a factory is always alone
	g.Release(a);
	g.Release(a);                                                          // twice: listed once
	const size_t pool = g.pool.size();
	KT1_CHECK_EQ(g.Add(E(10, 0, 0, 1000, 0), PW), a);                       // a dead handle is reused, the pool does not grow
	KT1_CHECK(g.Add(E(11, 9000, 9000, 1000, 0), PW) == static_cast<int>(pool) && g.pool[a].n == 1);
}

KT1_CASE("RIBBON-SLOTS", "GEO-09: power-of-two slots, a freed slot reused, a full buffer refuses") {
	RibbonSlots s(64);
	int a1 = 0, c1 = 0, a2 = 0, c2 = 0, a3 = 0, c3 = 0, a4 = 0, c4 = 0;
	KT1_CHECK(s.Alloc(5, a1, c1) && a1 == 0 && c1 == 8);
	KT1_CHECK(s.Alloc(20, a2, c2) && a2 == 8 && c2 == 32);
	s.Free(a1);
	KT1_CHECK(s.Alloc(7, a3, c3) && a3 == 0);
	KT1_CHECK(!s.Alloc(64, a4, c4));
	KT1_CHECK_EQ(s.high, 40);
}

KT1_CASE("RIBBON-EMIT", "one tank, move then fight, flat ground: node, a piece per leg, the move and attack-move decals; the first leg follows the unit") {
	Fake w;
	w.units[1] = E(1, 100, 100, 400, 100);
	w.units[1].legs[0].x = 400; w.units[1].legs[0].z = 100;
	w.units[1].legs[1].id = 16; w.units[1].legs[1].fam = Fam::Hostile; w.units[1].legs[1].shape = ShapeOf(16);
	RibbonBook b(PW);
	KT1_CHECK(b.Frame({1}, false, w));
	KT1_CHECK_EQ(b.instances, 5);
	KT1_CHECK_EQ(b.lines, 2);
	const Instance& node = b.inst[0];
	KT1_CHECK(node[0] == 100 && node[1] == 5 && node[13] == 1 && node[15] == 1 && node[16] == -1 && node[17] == SHAPE_DOT);
	const Instance& p1 = b.inst[1];
	KT1_CHECK(p1[13] == 0 && p1[15] == 1 && p1[16] == 1 && Near(p1[12], 4));   // follow, leg 1, half width ThinHalf(20) = 4
	KT1_CHECK(p1[4] == 400 && Near(p1[7], 300));                                // to the waypoint, u = 300 elmos
	const Instance& m1 = b.inst[2];
	KT1_CHECK(m1[13] == 1 && m1[17] == 120 && Near(m1[12], 8.5f) && m1[4] == 401);  // move decal, heading +x in p1
	KT1_CHECK(b.inst[3][15] == 0 && b.inst[3][16] == 2 && b.inst[4][17] == 122); // fight: not followed, leg 2, attack-move decal
	KT1_CHECK(b.inst[0][19] == -1.0f);                                          // key: slot 0 + 1, not selected
	KT1_CHECK(b.unitOf[3] == 1 && b.slots.high == 8);
	KT1_CHECK_EQ(b.uploads.size(), static_cast<size_t>(1));                     // the slot (nothing to clear yet)
}

KT1_CASE("RIBBON-PREVIEW", "Smooth: a corner kept, two Chaikin rounds with the ends held; PreviewPoints straight when the route ends far; arrowhead and chevrons") {
	const PreviewLook pl;
	const RibbonLook look;
	const std::vector<P3> s = Smooth({P3{0, 0, 0}, P3{100, 0, 0}, P3{100, 0, 100}}, pl);
	KT1_CHECK_EQ(s.size(), static_cast<size_t>(6));
	KT1_CHECK(s[0].x == 0 && s[1].x == 56.25f && s[1].z == 0 && s[2].x == 81.25f && s[2].z == 6.25f && s[4].x == 100 && s[4].z == 43.75f && s[5].z == 100);
	const std::vector<P3> far{P3{0, 0, 0}, P3{50, 0, 0}, P3{900, 0, 0}};
	KT1_CHECK_EQ(PreviewPoints(0, 0, 100, 0, &far, pl, PW).size(), static_cast<size_t>(2));    // the route ends 800 elmos off
	const std::vector<P3> near{P3{0, 0, 0}, P3{50, 0, 40}, P3{100, 0, 0}};
	const std::vector<P3> routed = PreviewPoints(0, 0, 100, 0, &near, pl, PW);
	KT1_CHECK(routed.size() == 6 && routed[2].x == 43.75f && routed[2].z == 30);              // the node kept (40 > SMOOTH_TOL), then two rounds of cuts
	auto flat = [](LuaNumber, LuaNumber) { return LuaNumber(0); };
	const std::vector<Instance> mv = MovePreview(0, 0, 100, 0, true, nullptr, RibbonColour(Fam::Hostile, false), false, 4, flat, look, pl, PW);
	KT1_CHECK_EQ(mv.size(), static_cast<size_t>(2));
	KT1_CHECK(mv[0][13] == 0 && Near(mv[0][4], 74) && mv[0][12] == 4);                         // the strip stops ARROW_LEN short
	KT1_CHECK(mv[1][13] == 2 && Near(mv[1][0], 74) && mv[1][4] == 100 && mv[1][7] == 26 && mv[1][12] == 12);   // the head: base, tip, three times as wide
	const std::vector<P3> nearRoute{{0, 0, 0}, {50, 0, 40}, {100, 0, 0}};
	const std::vector<P3> shortRoute{{0, 0, 0}, {50, 0, 40}, {100, 0, 300}};
	bool drewRoute = false;
	MovePreview(0, 0, 100, 0, false, &nearRoute, RibbonColour(Fam::Movement, false), false, 4, flat, look, pl, PW, &drewRoute);
	KT1_CHECK(drewRoute);
	MovePreview(0, 0, 100, 0, false, &shortRoute, RibbonColour(Fam::Movement, false), false, 4, flat, look, pl, PW, &drewRoute);
	KT1_CHECK(!drewRoute);    // an available path can still be rejected by PreviewPoints and draw straight
	const std::vector<Instance> fm = FormationPreview({{0, 0, 10}}, 0, 0, 0, 100, 3, flat, look, pl, PW);
	KT1_CHECK_EQ(fm.size(), static_cast<size_t>(4));                                           // two chevron arms, the facing line and its head
	KT1_CHECK(Near(fm[0][0], -6) && Near(fm[0][2], -4.2f) && Near(fm[0][6], 6) && fm[0][4] == 0); // back-left arm to the tip, pointing +z
	KT1_CHECK(fm[3][13] == 2 && Near(fm[3][12], 6.6f) && fm[3][8] == 0.95f);
}

KT1_CASE("RIBBON-PREVIEW-INPUT", "the versioned HUD input preserves no-command while older widgets read the native command") {
	PreviewCommandInput input;
	int reads = 0;
	auto active = [&reads]() { ++reads; return 15; };   // CMD.PATROL
	input.forced = 20;                                 // CMD.ATTACK
	KT1_CHECK(!input.FromWidget());
	KT1_CHECK_EQ(input.Command(false, active), 15);
	KT1_CHECK_EQ(input.Command(true, active), 20);
	KT1_CHECK_EQ(reads, 1);
	input.version = 2;
	KT1_CHECK(input.FromWidget());
	KT1_CHECK_EQ(input.Command(false, active), 0);      // no placement is a valid bridge value
	input.handed = 16;                                // CMD.FIGHT
	KT1_CHECK_EQ(input.Command(true, active), 16);
	KT1_CHECK_EQ(reads, 1);
}

KT1_CASE("RIBBON-FERRY", "ORD-007 R5: a shown transport's route from its beacon, ferry style with a ring at each end; re-keyed on selection; moved on a scan; dropped with its beacon") {
	Fake w;
	RFerryFacts f;
	f.hasEnds = true; f.ex = 500; f.ez = 0; f.hasT = true; f.t = 5; f.hasPos = true; f.sx = 100; f.sz = 0;
	w.beacons[9] = f;
	REntry carrier = E(5, 0, 0, 0, 0);
	w.units[5] = carrier;                                                        // a shown transport with a queue
	RibbonBook b(PW);
	b.Frame({5}, false, w);
	KT1_CHECK_EQ(b.ferryCount, 1);
	const int at = b.ferries[9].first;
	KT1_CHECK(at >= 0 && b.ferries[9].nInst == 3);                               // one piece on flat ground, two rings
	const Instance& piece = b.inst[at];
	KT1_CHECK(piece[0] == 100 && piece[4] == 500 && piece[13] == 0 && piece[18] == 1 && Near(piece[12], 4) && Near(piece[11], 0.67f));
	KT1_CHECK(Near(piece[8], 0.6f) && Near(piece[9], 0.1f) && piece[15] == 0);  // the new hues' ferry colour, not following a unit
	const Instance& ring = b.inst[at + 2];
	KT1_CHECK(ring[0] == 500 && ring[13] == 1 && ring[17] == 123 && ring[12] == 16 && ring[11] == 1);
	KT1_CHECK(piece[19] == -static_cast<float>(at + 1) && b.unitOf[at] == -1);  // normal key, no unit data
	w.sel[5] = true;
	b.SelectionChanged();
	b.Frame({5}, false, w);
	KT1_CHECK(b.inst[at][19] == static_cast<float>(at + 1));                     // the transport selected: the route keyed selected
	w.beacons[9].ex = 600;
	b.Event(5, false);                                                           // the transport's queue changed: read again, then a scan
	b.Frame({5}, false, w);
	b.Frame({5}, false, w);
	KT1_CHECK(b.inst[b.ferries[9].first][4] == 600);
	w.beacons.erase(9);
	b.Event(9, true);
	b.Frame({5}, false, w);
	KT1_CHECK(b.ferryCount == 0 && b.ferries.empty());
}

KT1_CASE("RIBBON-BOOK", "shared line from the centre, wider; selection re-keys; a destroyed member re-reads; the sync beat rebuilds shared lines") {
	Fake w;
	w.units[1] = E(1, 0, 0, 1000, 0);
	w.units[2] = E(2, 40, 0, 1000, 0);
	RibbonBook b(PW);
	b.Frame({1, 2}, false, w);
	KT1_CHECK_EQ(b.groups, 1);
	KT1_CHECK(b.inst[0][0] == 20 && b.inst[0][15] == 0);                        // the node at the centre, not riding a unit
	KT1_CHECK(Near(b.inst[1][12], 4 * std::sqrt(2.0f)) && b.inst[1][15] == 1);  // sqrt(2) wider; the first leg is eaten by its leader
	b.uploads.clear();
	w.sel[2] = true;
	b.SelectionChanged();
	b.Frame({1, 2}, false, w);
	KT1_CHECK(b.inst[0][19] == 1.0f && b.reslots == 2);                        // selected: key +1, same slot
	w.units.erase(2);
	b.Event(2, true);
	b.Frame({1, 2}, false, w);                                                   // the key (count, first, last) is unchanged
	KT1_CHECK(b.reslots == 2 && b.groups == 1);                                  // re-read, rebuilt next frame
	b.Frame({1, 2}, false, w);
	KT1_CHECK(b.reslots == 3 && b.inst[0][0] == 0 && b.inst[0][15] == 1);       // one unit left: its own line, riding it
	b.Step(30);
	b.Frame({1, 2}, false, w);
	KT1_CHECK_EQ(b.reslots, 3);                                                  // a single unit's line is not on the beat
	b.Frame({}, false, w);
	KT1_CHECK(b.groups == 0 && b.slots.high == 0 && b.instances == 0);          // nothing shown: regrouped empty
}
