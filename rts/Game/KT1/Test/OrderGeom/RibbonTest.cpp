/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/OrderGeom ribbons (D13): orderline_geom's Follow, fan lanes, grouper and slots, and hud_orderribbons' book-keeping and
// ribbon Emit. Expected values from game-build tools/ui/hudstyle/test_orderline_geom.py's fixtures (GEO-03, -04, -09, -10) and
// the Lua run on them (LuaJIT doubles: compared to 0.01 elmo).

#include "../KT1Test.h"

#include <algorithm>
#include <chrono>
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
	std::map<int, RibbonPath> plans;
	std::map<int, P3> stops;
	mutable RibbonBook::WorkClock::time_point workNow{};
	std::chrono::microseconds entryCost{}, pathCost{};
	mutable int entryReads = 0, pathReads = 0, terrainReads = 0;
	bool blocked = false, steersDirectly = false;
	bool GoalBlocked(int, const P3&) const override { ++terrainReads; return blocked; }
	void EstimatedPath(int unit, RibbonPath& path) const override {
		++pathReads;
		workNow += pathCost;
		if (steersDirectly) return;  // the host omits the estimate while steering directly
		const auto it = plans.find(unit);
		if (it != plans.end()) path = it->second;
	}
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
	bool Stop(int u, LuaNumber& x, LuaNumber& z) const override {
		const auto it = stops.find(u);
		if (it == stops.end()) return false;
		x = it->second.x; z = it->second.z;
		return true;
	}
	bool Radius(int, LuaNumber& r) const override { r = 20; return true; }
	void Footprint(int, LuaNumber& hx, LuaNumber& hz) const override { hx = 16; hz = 16; }
	bool Selected(int u) const override { const auto it = sel.find(u); return it != sel.end() && it->second; }
	bool Entry(int u, int, REntry& out) const override {
		++entryReads;
		workNow += entryCost;
		const auto it = units.find(u);
		if (it == units.end()) return false;
		out = it->second;
		out.sel = Selected(u);
		return true;
	}
};

// Distinct queues and leaders keep each fake unit in its own slot (fixture design).
std::vector<int> FixtureUnits(Fake& w, int count) {
	std::vector<int> units;
	for (int u = 1; u <= count; ++u) {
		const LuaNumber x = u * 256;
		w.units[u] = E(u, x, 0, x + 100, 0);
		units.push_back(u);
	}
	return units;
}

bool FirstMarkerAt(const RibbonBook& b, LuaNumber x, LuaNumber z) {
	const auto end = b.inst.begin() + b.slots.high;
	const auto marker = std::find_if(b.inst.begin(), end, [](const Instance& instance) {
		return instance[13] == 1 && instance[16] == 1;
	});
	return marker != end && Near((*marker)[0], x) && Near((*marker)[2], z);
}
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
	KT1_CHECK_EQ(g.Add(E(12, 60, 60, 1100, 60), PW), a);                     // a formation offset: one chain
	g.Remove(12, PW);
	KT1_CHECK_EQ(g.Add(E(6, 0, 0, 1000, 0, 16), PW) != a, true);          // GEO-05: another order
	KT1_CHECK_EQ(g.Add(E(7, 40, 0, 1400, 0), PW) != a, true);             // another point (beyond formR)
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
	KT1_CHECK_EQ(b.instances, 4);                                               // UI-153 v11 R23: no start node at the unit
	KT1_CHECK_EQ(b.lines, 2);
	const Instance& p1 = b.inst[0];
	KT1_CHECK(p1[13] == 0 && p1[15] == 1 && p1[16] == 1 && Near(p1[12], 4));   // follow, leg 1, half width ThinHalf(20) = 4
	KT1_CHECK(p1[4] == 400 && Near(p1[7], 300));                                // to the waypoint, u = 300 elmos
	KT1_CHECK(p1[17] == SHAPE_MOVE_LINE);                                       // UI-153 v10 R18: a move leg's piece is marked
	const Instance& m1 = b.inst[1];
	KT1_CHECK(m1[13] == 1 && m1[17] == 120 && Near(m1[12], 8.5f) && m1[4] == 401);  // move decal, heading +x in p1
	KT1_CHECK(b.inst[2][15] == 0 && b.inst[2][16] == 2 && b.inst[3][17] == 122); // fight: not followed, leg 2, attack-move decal
	KT1_CHECK(b.inst[0][19] == -1.0f);                                          // key: slot 0 + 1, not selected
	KT1_CHECK(b.unitOf[2] == 1);
	KT1_CHECK_EQ(b.slots.high, 8);
	KT1_CHECK_EQ(b.uploads.size(), static_cast<size_t>(1));                     // the slot (nothing to clear yet)
}

KT1_CASE("RIBBON-PREVIEW", "the move preview: the deepest finished unit; simplify by distance to the segment and a curve with short tangents; straight line and arrowhead. The queued path leg keeps Smooth") {
	const PreviewLook pl;
	const RibbonLook look;
	const std::vector<P3> s = Smooth({P3{0, 0, 0}, P3{100, 0, 0}, P3{100, 0, 100}}, pl);
	KT1_CHECK_EQ(s.size(), static_cast<size_t>(6));
	KT1_CHECK(s[0].x == 0 && s[1].x == 56.25f && s[1].z == 0 && s[2].x == 81.25f && s[2].z == 6.25f && s[4].x == 100 && s[4].z == 43.75f && s[5].z == 100);

	// the subject: the deepest one Info accepts (PARITY: faf-re CUIWorldView.cpp PickPathPreviewSubject)
	const float depth[] = {0, 10, 30, 20, 40};
	auto info = [&depth](int id, float& d) { d = depth[id]; return id != 4; };   // 4: under construction
	KT1_CHECK_EQ(PreviewSubject({1, 2, 3, 4}, info), 2);
	KT1_CHECK_EQ(PreviewSubject({4}, info), -1);

	// within 16 elmos of the segment: dropped; past it: kept (SimplifyPathSpan)
	KT1_CHECK_EQ(CurvePreview({P3{0, 0, 0}, P3{100, 0, 15}, P3{200, 0, 0}}, pl).size(), static_cast<size_t>(2));
	const std::vector<P3> c = CurvePreview({P3{0, 0, 0}, P3{100, 0, 100}, P3{200, 0, 0}}, pl);
	KT1_CHECK_EQ(c.size(), static_cast<size_t>(17));                              // two segments of eight samples
	KT1_CHECK(c[0].x == 0 && c[8].x == 100 && c[8].z == 100 && c[16].x == 200 && c[16].z == 0);
	KT1_CHECK(c[4].x > 45 && c[4].x < 55 && c[4].z > 40 && c[4].z < 60);           // short tangents: close to the straight segment

	auto flat = [](LuaNumber, LuaNumber) { return LuaNumber(0); };
	const std::vector<Instance> mv = MovePreview({P3{0, 0, 0}, P3{100, 0, 0}}, RibbonColour(Fam::Hostile, false), false, 4, flat, look, pl, PW);
	KT1_CHECK_EQ(mv.size(), static_cast<size_t>(2));
	KT1_CHECK(mv[0][13] == 0 && Near(mv[0][4], 74) && mv[0][12] == 4);                         // the strip stops arrowLen short
	KT1_CHECK(mv[1][13] == 2 && Near(mv[1][0], 74) && mv[1][4] == 100 && mv[1][7] == 26 && mv[1][12] == 12);   // the head: base, tip, three times as wide
	KT1_CHECK(MovePreview({P3{0, 0, 0}}, RibbonColour(Fam::Movement, false), false, 4, flat, look, pl, PW).empty());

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
	KT1_CHECK(Near(piece[8], 101.0f / 255.0f) && Near(piece[9], 75.0f / 255.0f) && Near(piece[10], 194.0f / 255.0f));   // the original's transport colour 654bc2 (b76b85235c)
	KT1_CHECK(piece[15] == 0);                                                  // not following a unit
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
	w.beacons[9].via = {P3{300, 0, 200}};                                        // MO11: the line goes through the route's points, a ring at each
	b.Step(0);                                                                   // a waiting ferry's units have no event: the beat finds the edit
	b.Frame({5}, false, w);
	b.Frame({5}, false, w);
	const int line = b.ferries[9].first;
	KT1_CHECK(b.ferries[9].nInst == 5);                                          // two pieces, three rings
	KT1_CHECK(b.inst[line][0] == 100 && b.inst[line][4] == 300 && b.inst[line + 1][4] == 600);
	KT1_CHECK(b.inst[line + 4][0] == 300 && b.inst[line + 4][13] == 1);
	w.beacons[9].single = true;                                                  // MO11: the beacon alone is left: its ring, no line
	b.Step(0);
	b.Frame({5}, false, w);
	b.Frame({5}, false, w);
	const int alone = b.ferries[9].first;
	KT1_CHECK(b.ferries[9].nInst == 1 && b.inst[alone][0] == 100 && b.inst[alone][13] == 1);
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
	KT1_CHECK(b.inst[0][0] == 20 && b.inst[0][15] == 1);                        // the line starts at the centre (no start node); the first leg is eaten by its leader
	KT1_CHECK(Near(b.inst[0][12], 4 * std::sqrt(2.0f)));                        // sqrt(2) wider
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

KT1_CASE("RIBBON-JOIN", "a unit born or lost reads only its own line again; a large change builds all anew") {
	Fake w;
	RibbonBook b(PW);
	auto units = FixtureUnits(w, 12);
	for (int i = 0; i < 12; ++i) b.Frame(units, false, w);
	const int regroups = b.regroups, groups = b.groups, reads = w.entryReads;
	KT1_CHECK(regroups == 1 && groups == 12);
	const int lost = units.back();
	units.pop_back();
	w.units.erase(lost);
	b.Frame(units, false, w);
	KT1_CHECK(b.regroups == regroups && b.groups == groups - 1);   // the others stay on the screen
	KT1_CHECK(b.GroupKeyOf(units.front()) != 0 && b.GroupKeyOf(lost) == 0 && w.entryReads - reads <= 1);
	units.push_back(900);
	w.units[900] = E(900, 5000, 5000, 6000, 6000);
	for (int i = 0; i < 2; ++i) b.Frame(units, false, w);
	KT1_CHECK(b.regroups == regroups && b.groups == groups && b.GroupKeyOf(900) != 0);
	units.resize(units.size() / 2);
	b.Frame(units, false, w);
	KT1_CHECK_EQ(b.regroups, regroups + 1);
}

// The scene of UI-150 v3: p (1) selected with two queued moves, q (2) not selected with one. Ribbons::Draw hands the book the army's
// units while the queue-modifier key is held and none while it is not; the key itself is read in a match (ui150_check=1).
namespace {
Fake KeyScene() {
	Fake w;
	w.units[1] = E(1, 0, 0, 1000, 0);
	w.units[2] = E(2, 0, 4000, 1000, 4000);
	w.units[2].legs.pop_back();
	w.sel[1] = true;
	return w;
}
bool NothingDrawn(const RibbonBook& b) { return b.lines == 0 && b.instances == 0 && b.groups == 0 && b.slots.high == 0; }
}
KT1_CASE("UI-150-A", "UI-150 v3 R1: key not held: no line or marker, for the selected unit or the other") {
	const Fake w = KeyScene();
	RibbonBook b(PW);
	b.Frame({}, false, w);
	KT1_CHECK(NothingDrawn(b));
}
KT1_CASE("UI-150-B", "UI-150 v3 R2: key held: lines and markers of both, the selected unit's at the selected intensity, the other's at the normal one") {
	const Fake w = KeyScene();
	RibbonBook b(PW);
	KT1_CHECK(b.Frame({1, 2}, false, w));
	KT1_CHECK_EQ(b.lines, 3);
	KT1_CHECK_EQ(b.instances, 6);                              // a line piece and a marker for each leg
	KT1_CHECK(b.GroupKeyOf(1) > 0 && b.GroupKeyOf(2) < 0);     // the sign picks the shader's intensity: selected, normal
}
KT1_CASE("UI-150-C", "UI-150 v3 R2: key released: all lines and markers are gone on the next frame") {
	const Fake w = KeyScene();
	RibbonBook b(PW);
	b.Frame({1, 2}, false, w);
	KT1_CHECK(!NothingDrawn(b));
	b.Frame({}, false, w);
	KT1_CHECK(NothingDrawn(b));
}

KT1_CASE("RIBBON-WORK-UPLOAD", "real slot upload time spends the frame's credit; a long idle carries only two frames of credit") {
	Fake w;
	RibbonBook b(PW);
	const auto units = FixtureUnits(w, 12);
	int uploads = 0;
	auto now = [&] { return w.workNow; };
	auto flush = [&] {
		if (b.uploads.empty()) return;
		++uploads;
		w.workNow += std::chrono::microseconds{110};   // mock upload cost
		b.uploads.clear();
	};
	for (int i = 0; i < 5; ++i) b.Frame({}, false, w, false, now, flush);
	b.Frame(units, false, w, false, now, flush);
	// 320 us of credit buys the first three 110 us uploads, then stops. The path-caching reads inside those slots
	// run, but the round-robin poll cannot start without credit.
	KT1_CHECK_EQ(uploads, 3);
	KT1_CHECK_EQ(b.reslots, 3);
	KT1_CHECK_EQ(w.pathReads, 3);
	KT1_CHECK(b.HasPendingWork());
}

KT1_CASE("RIBBON-WORK-CAPS", "available credit preserves the four-slot and eight-reread caps with slots first") {
	Fake w;
	RibbonBook b(PW);
	const auto units = FixtureUnits(w, 12);
	auto now = [&] { return w.workNow; };
	auto flush = [&] { b.uploads.clear(); };
	b.Frame(units, false, w, false, now, flush);
	KT1_CHECK_EQ(b.reslots, 4);
	KT1_CHECK_EQ(w.pathReads, 4);
	for (const int u : units) b.Event(u, false);
	const int before = w.entryReads;
	b.Frame(units, false, w, false, now, flush);
	KT1_CHECK_EQ(b.reslots, 8);
	KT1_CHECK_EQ(w.entryReads - before, 8);
	KT1_CHECK(b.HasPendingWork());
}

KT1_CASE("RIBBON-WORK-REREAD", "an expensive reread spends shared credit before later reads and the path poll") {
	Fake w;
	RibbonBook b(PW);
	const auto units = FixtureUnits(w, 12);
	auto now = [&] { return w.workNow; };
	auto flush = [&] { b.uploads.clear(); };
	for (int i = 0; i < 12; ++i) b.Frame(units, false, w, false, now, flush);
	KT1_CHECK(!b.HasPendingWork());
	b.Event(1, false);
	b.Event(2, false);
	const int paths = w.pathReads;
	const int before = w.entryReads;
	w.entryCost = std::chrono::microseconds{400};   // mock reread cost
	b.Frame(units, false, w, false, now, flush);
	KT1_CHECK_EQ(w.entryReads - before, 1);
	KT1_CHECK_EQ(w.pathReads, paths);
	KT1_CHECK(b.HasPendingWork());
}

KT1_CASE("RIBBON-WORK-DEBT", "path polling needs positive credit and repays at most two frames of debt") {
	Fake w;
	RibbonBook b(PW);
	const auto units = FixtureUnits(w, 1);
	auto now = [&] { return w.workNow; };
	auto flush = [&] { b.uploads.clear(); };
	b.Frame(units, false, w, false, now, flush);
	b.Frame(units, false, w, false, now, flush);
	KT1_CHECK(!b.HasPendingWork());
	w.pathCost = std::chrono::microseconds{1000};   // mock path walk cost
	const int preDebt = w.pathReads;
	b.Frame(units, false, w, false, now, flush);
	KT1_CHECK_EQ(w.pathReads - preDebt, 1);
	w.pathCost = std::chrono::microseconds{};
	b.Frame(units, false, w, false, now, flush);
	b.Frame(units, false, w, false, now, flush);
	KT1_CHECK_EQ(w.pathReads - preDebt, 1);
	b.Frame(units, false, w, false, now, flush);
	KT1_CHECK_EQ(w.pathReads - preDebt, 2);
}

KT1_CASE("RIBBON-QUEUED-POINTS", "PTH-003: drop a short path's appended unreachable goal and start from the node nearest the unit") {
	const RibbonPath path{{{0, 0, 0}, {40, 0, 25}, {100, 0, 50}, {200, 0, 0}}, 4};
	const P3 from{45, 0, 24}, goal{200, 0, 0};
	KT1_CHECK_EQ(NearestPathNode(path, from.x, from.z, PW), size_t{2});
	KT1_CHECK(ShortByGap(path, goal, PW));
	const auto shortPoints = QueuedLegPoints(from, goal, &path, true, PreviewLook{}, PW);
	KT1_CHECK_EQ(shortPoints.size(), size_t{2});
	KT1_CHECK(shortPoints.back().x == 100 && shortPoints.back().z == 50);
	const auto normal = QueuedLegPoints(from, goal, &path, false, PreviewLook{}, PW);
	KT1_CHECK_EQ(normal.size(), size_t{3});
	KT1_CHECK(normal.back().x == 200 && normal.back().z == 0);
	const auto oldPath = QueuedLegPoints(from, {500, 0, 300}, &path, false, PreviewLook{}, PW);
	KT1_CHECK_EQ(oldPath.size(), size_t{2});
	RibbonPath coarse = path;
	coarse.fineCount = 2;
	KT1_CHECK(!ShortByGap(coarse, goal, PW));
}

KT1_CASE("RIBBON-QUEUED-JOINT", "round a mixed-order corner through its waypoint and leave an exact reversal finite") {
	std::vector<P3> a{{0, 0, 0}, {100, 0, 0}}, b{{100, 0, 0}, {100, 0, 100}};
	RoundQueuedJoint(a, b);
	KT1_CHECK_EQ(a.size(), size_t{10});
	KT1_CHECK_EQ(b.size(), size_t{10});
	KT1_CHECK(Near(a[1].x, 55) && a.back().x == 100 && a.back().z == 0);
	KT1_CHECK(b.front().x == 100 && b.front().z == 0 && Near(b[b.size() - 2].z, 45));
	a = {{0, 0, 0}, {100, 0, 0}}; b = {{100, 0, 0}, {0, 0, 0}};
	RoundQueuedJoint(a, b);
	KT1_CHECK(a.size() == 2 && b.size() == 2 && a.back().x == b.front().x);
}

KT1_CASE("RIBBON-QUEUED-CACHE", "four planned path reads per draw, round robin, and rebuild only on a new route or two nodes passed") {
	RibbonPathCache cache;
	int reads = 0;
	size_t near = 1;
	std::vector<int> seen, dirty;
	auto read = [&](int u, RibbonPath& path) {
		++reads;
		seen.push_back(u);
		path.points = {{0, 0, 0}, {10, 0, 0}, {20, 0, 0}, {30, 0, 0}};
		return near;
	};
	auto changed = [&](int u) { dirty.push_back(u); };
	KT1_CHECK(cache.Get(1, read) != nullptr);
	KT1_CHECK(cache.Get(1, read) != nullptr && reads == 1);
	cache.Frame({1, 2, 3, 4, 5}, read, changed);
	KT1_CHECK_EQ(reads, 4);
	KT1_CHECK((seen == std::vector<int>{1, 1, 2, 3}));
	KT1_CHECK((dirty == std::vector<int>{2, 3}));
	dirty.clear();
	near = 2;
	cache.Frame({1, 2, 3, 4, 5}, read, changed);
	KT1_CHECK_EQ(reads, 8);
	KT1_CHECK((dirty == std::vector<int>{4, 5}));
	dirty.clear();
	near = 3;
	cache.Frame({1, 2, 3, 4, 5}, read, changed);
	KT1_CHECK((dirty == std::vector<int>{3, 1}));
	cache.Forget(1);
	KT1_CHECK(cache.Get(1, read) != nullptr && reads == 13);
}

KT1_CASE("RIBBON-QUEUED-BOOK", "the same queue draws a planned first leg in Path style and straight connectors in Ribbon style") {
	Fake w;
	w.units[1] = E(1, 0, 0, 200, 0);
	w.plans[1] = RibbonPath{{{0, 0, 0}, {80, 0, 80}, {200, 0, 0}}, 1};
	RibbonBook b(PW);
	KT1_CHECK(b.Frame({1}, false, w));
	KT1_CHECK_EQ(b.pathLegs, 0);
	const int direct = b.instances;
	KT1_CHECK(b.Frame({1}, false, w, true));
	KT1_CHECK(b.pathLegs == 1 && b.instances > direct);
	KT1_CHECK(b.Frame({1}, false, w));
	KT1_CHECK(b.pathLegs == 0 && b.instances == direct);
}

KT1_CASE("RIBBON-QUEUED-STOP", "both looks end at the reachable point, follow the Lua path signature, and prefer a published stop") {
	Fake w;
	w.units[1] = E(1, 0, 0, 200, 0);
	w.plans[1] = RibbonPath{{{0, 0, 0}, {50, 0, 40}, {100, 0, 50}, {200, 0, 0}}, 4};
	RibbonBook b(PW);
	KT1_CHECK(b.Frame({1}, false, w) && FirstMarkerAt(b, 100, 50));
	b.hoverEvery = 1;
	b.Hover(-1, true, 100, 50, 1, 1);
	KT1_CHECK(b.HoverKey() != 0 && b.HoverLeg() == 1);
	b.Hover(-1, true, 200, 0, 1, 1);
	KT1_CHECK(b.HoverKey() == 0 && b.HoverLeg() == 0);
	KT1_CHECK_EQ(b.pathLegs, 0);
	KT1_CHECK(b.Frame({1}, false, w, true) && FirstMarkerAt(b, 100, 50));
	KT1_CHECK_EQ(b.pathLegs, 1);

	w.plans[1].fineCount = 1;
	b.Frame({1}, false, w, true);  // the poll updates cached facts, but the Lua signature is unchanged
	KT1_CHECK(b.Frame({1}, false, w, true) && FirstMarkerAt(b, 100, 50));
	b.ForceRegroup();
	KT1_CHECK(b.Frame({1}, false, w, true) && FirstMarkerAt(b, 200, 0));

	w.blocked = true;
	b.ForceRegroup();
	KT1_CHECK(b.Frame({1}, false, w, true) && FirstMarkerAt(b, 100, 50));

	w.stops[1] = {193, 0, 0};
	b.ForceRegroup();
	KT1_CHECK(b.Frame({1}, false, w, true) && FirstMarkerAt(b, 193, 0));
	KT1_CHECK(b.Frame({1}, false, w) && FirstMarkerAt(b, 193, 0));
}

KT1_CASE("RIBBON-HOVER", "UI-153-F: hover the third marker in a four-command selection, then the unit, then neither") {
	Fake w;
	auto& e = w.units[0];
	e = E(0, 0, 0, 100, 0);
	e.legs.clear();
	for (const int cmd : {10, 20, 15, 90}) {
		RLeg leg;
		leg.id = cmd;
		leg.fam = FamilyOf(cmd);
		leg.x = 100 * static_cast<int>(e.legs.size() + 1);
		leg.shape = ShapeOf(cmd);
		e.legs.push_back(leg);
	}
	w.sel[0] = true;
	RibbonBook b(PW);
	b.hoverEvery = 1;
	KT1_CHECK(b.Frame({0}, false, w));
	const int key = b.GroupKeyOf(0);
	KT1_CHECK(key > 0);
	b.Hover(-1, true, 300, 0, 1, 1);
	KT1_CHECK(b.HoverKey() == key && b.HoverLeg() == 3);
	// half the marker is one map unit, 8 elmos (CWldSession.cpp:4125-4146), whatever the screen's height
	b.Hover(-1, true, 300, 7, 1, 1);
	KT1_CHECK(b.HoverKey() == key && b.HoverLeg() == 3);
	b.Hover(-1, true, 300, 9, 1, 1);
	KT1_CHECK(b.HoverKey() == 0 && b.HoverLeg() == 0);
	b.Hover(0, false, 0, 0, 1, 1);
	KT1_CHECK(b.HoverKey() == key && b.HoverLeg() == 0);
	b.Hover(-1, false, 0, 0, 1, 1);
	KT1_CHECK(b.HoverKey() == 0 && b.HoverLeg() == 0);
}

KT1_CASE("RIBBON-MARK-SIZE", "UI26: half a marker is one map unit on the ground between its pixel limits (faf-re CWldSession.cpp:4125-4146)") {
	KT1_CHECK(MarkHalf(0.2f) == 8 && MarkHalf(1.0f) == 8);   // 40 px, 8 px
	KT1_CHECK(MarkHalf(2.0f) == 14 && MarkHalf(5.0f) == 35); // 7 px
	KT1_CHECK(MarkHalf(0.05f) == 5);                         // 100 px
}

KT1_CASE("RIBBON-MARK-LIMITS", "a marker's half size stays within 7 and 100 pixels, seen by what the pointer finds") {
	Fake w;
	auto& e = w.units[0];
	e = E(0, 0, 0, 100, 0);
	w.sel[0] = true;
	RibbonBook b(PW);
	b.hoverEvery = 1;
	KT1_CHECK(b.Frame({0}, false, w));
	KT1_CHECK(b.markPxLo == 7 && b.markPxHi == 100);
	// far out (40 elmos a pixel) a map unit is 0.2 px: held at 7 px, 280 elmos
	b.Hover(-1, true, 100, 270, 40, 1);
	KT1_CHECK(b.HoverKey() != 0);
	b.Hover(-1, true, 100, 290, 40, 1);
	KT1_CHECK(b.HoverKey() == 0);
	// close in (0.01 elmos a pixel) a map unit is 800 px: held at 100 px, 1 elmo
	b.Hover(-1, true, 100, 0.9f, 0.01f, 1);
	KT1_CHECK(b.HoverKey() != 0);
	b.Hover(-1, true, 100, 1.1f, 0.01f, 1);
	KT1_CHECK(b.HoverKey() == 0);
}

KT1_CASE("RIBBON-ROSTER", "a change inside a fixed-size army drops the departing unit's path and hover slot") {
	Fake w;
	FixtureUnits(w, 4);
	RibbonBook b(PW);
	b.hoverEvery = 1;
	KT1_CHECK(b.Frame({1, 2, 4}, false, w));
	b.Hover(2, false, 0, 0, 1, 1);
	KT1_CHECK(b.HoverKey() != 0);
	const auto revision = b.waypointRevision;
	KT1_CHECK(b.Frame({1, 3, 4}, false, w));
	KT1_CHECK(b.waypointRevision != revision);
	KT1_CHECK(b.GroupKeyOf(2) == 0 && b.GroupKeyOf(3) != 0);
	KT1_CHECK(b.HoverKey() == 0 && b.HoverLeg() == 0);
}

KT1_CASE("RIBBON-QUEUED-RESUME", "returning to the same widget keeps its path cache; a widget restart rereads it") {
	Fake w;
	w.units[1] = E(1, 0, 0, 200, 0);
	w.plans[1] = RibbonPath{{{0, 0, 0}, {100, 0, 50}, {200, 0, 0}}, 3};
	RibbonBook b(PW);
	b.WatchFirstLeg(1, 10, 40);  // fixture sim step and draw ID
	KT1_CHECK(b.Frame({1}, false, w) && FirstMarkerAt(b, 100, 50));
	KT1_CHECK(b.FirstLegTrace() && b.FirstLegTrace()->draw == 40 && b.FirstLegTrace()->path.sampleDraw == 40);
	w.plans[1] = RibbonPath{{{0, 0, 0}, {100, 0, 80}, {160, 0, 60}, {200, 0, 0}}, 4};
	b.ForceRegroup();  // that draw emits the previous cached path; the subsequent poll sees the changed point count
	b.WatchFirstLeg(1, 11, 41);
	KT1_CHECK(b.Frame({1}, false, w) && FirstMarkerAt(b, 100, 50));
	KT1_CHECK(b.FirstLegTrace() && b.FirstLegTrace()->draw == 41 && b.FirstLegTrace()->path.sampleDraw == 40);
	b.WatchFirstLeg(1, 11, 42);
	KT1_CHECK(b.Frame({1}, false, w) && FirstMarkerAt(b, 160, 60));
	KT1_CHECK(b.FirstLegTrace() && b.FirstLegTrace()->draw == 42 && b.FirstLegTrace()->path.sampleDraw == 41);

	w.plans[1] = RibbonPath{{{0, 0, 0}, {65, 0, 75}, {200, 0, 0}}, 3};
	b.Reset();         // the first draw of a new widget reads current path facts before emitting
	KT1_CHECK(b.Frame({1}, false, w) && FirstMarkerAt(b, 65, 75));
	b.WatchFirstLeg(-1, 11, 43);
	KT1_CHECK(!b.FirstLegTrace());
	b.WatchFirstLeg(1, 11, 44);
	b.ForceRegroup();
	KT1_CHECK(b.Frame({1}, false, w) && FirstMarkerAt(b, 65, 75));
	KT1_CHECK(b.FirstLegTrace() && b.FirstLegTrace()->draw == 44 && b.FirstLegTrace()->path.sampleDraw == 0);
}

KT1_CASE("RIBBON-QUEUED-EMPTY-ESTIMATE", "a present empty estimate still tests terrain in both renderer looks") {
	for (const bool pathLook : {false, true}) {
		Fake w;
		w.units[1] = E(1, 0, 0, 200, 0);
		w.plans[1].present = true;
		w.blocked = true;
		RibbonBook b(PW);
		KT1_CHECK(b.Frame({1}, false, w, pathLook) && FirstMarkerAt(b, 0, 0));
		KT1_CHECK_EQ(w.terrainReads, 1);
		KT1_CHECK_EQ(b.pathLegs, 0);

		w.blocked = false;
		b.ForceRegroup();
		KT1_CHECK(b.Frame({1}, false, w, pathLook) && FirstMarkerAt(b, 200, 0));
		KT1_CHECK_EQ(w.terrainReads, 2);
	}
}

KT1_CASE("RIBBON-QUEUED-ABSENT-ESTIMATE", "nil and direct-steer paths skip terrain; nil and empty keep the Lua signature") {
	Fake w;
	w.units[1] = E(1, 0, 0, 200, 0);
	w.blocked = true;
	RibbonBook b(PW);
	KT1_CHECK(b.Frame({1}, false, w) && FirstMarkerAt(b, 200, 0));
	KT1_CHECK_EQ(w.terrainReads, 0);

	w.plans[1].present = true;
	KT1_CHECK(b.Frame({1}, false, w) && FirstMarkerAt(b, 200, 0));
	KT1_CHECK_EQ(b.PendingSlots(), size_t{0});  // nil and empty both have Lua's empty signature
	b.ForceRegroup();
	KT1_CHECK(b.Frame({1}, false, w) && FirstMarkerAt(b, 0, 0));
	KT1_CHECK_EQ(w.terrainReads, 1);

	// A nonzero estimate may exist underneath direct steering, but it is not a route to use.
	w.plans[1] = RibbonPath{{{0, 0, 0}, {100, 0, 50}, {200, 0, 0}}, 3};
	w.steersDirectly = true;
	b.Frame({1}, false, w);  // the poll replaces the cached present-empty result with no estimate
	b.ForceRegroup();
	KT1_CHECK(b.Frame({1}, false, w) && FirstMarkerAt(b, 200, 0));
	KT1_CHECK_EQ(w.terrainReads, 1);
}

KT1_CASE("RIBBON-QUEUED-EMPTY-BUDGET", "an unbudgeted path is absent until a real empty estimate may be read") {
	Fake w;
	const auto units = FixtureUnits(w, 5);  // one more group than the four-read draw budget
	w.blocked = true;
	for (const int unit : units) w.plans[unit].present = true;
	const int last = units.back();
	RibbonBook b(PW);
	b.emitPerFrame = static_cast<int>(units.size());  // let the last slot emit before its estimate can be queried
	b.WatchFirstLeg(last, 10, 40);
	KT1_CHECK(b.Frame(units, false, w));
	KT1_CHECK_EQ(w.pathReads, 4);
	KT1_CHECK_EQ(w.terrainReads, 4);
	KT1_CHECK(b.FirstLegTrace() && !b.FirstLegTrace()->path.HasEstimate()
		&& b.FirstLegTrace()->routeEnd.x == w.units[last].legs.front().x);

	b.Frame(units, false, w);  // poll the first four cached units
	b.Frame(units, false, w);  // the round robin reaches the last unit and queues its slot
	KT1_CHECK_EQ(b.PendingSlots(), size_t{1});
	b.Frame(units, false, w);
	KT1_CHECK_EQ(w.terrainReads, 5);
	KT1_CHECK(b.FirstLegTrace() && b.FirstLegTrace()->path.HasEstimate() && b.FirstLegTrace()->path.points.empty()
		&& b.FirstLegTrace()->routeEnd.x == w.units[last].x);
}

KT1_CASE("RIBBON-REPLAY-WORK", "recorded debits reproduce transient scheduler debt, FIFO identities and a queued command change") {
	using Work = RibbonBook::Work;
	using Clock = RibbonBook::WorkClock;
	using namespace std::chrono_literals;
	Fake timedReader;
	const auto units = FixtureUnits(timedReader, 5);
	Fake replayReader = timedReader;
	RibbonBook timed(PW), replay(PW);
	struct Expected { Work kind; int key; Clock::duration cost; };

	timed.Frame(units, false, timedReader, false, [&] { return timedReader.workNow; },
		[&] { timedReader.workNow += 200us; });
	replay.FrameMeasured(units, false, replayReader, false, [&](Work kind, const auto& perform) {
		const int key = perform();
		if (kind == Work::Slot) {
			KT1_CHECK_EQ(key, 1);
			return Clock::duration(200us);
		}
		KT1_CHECK(kind == Work::Paths && key == 0);
		return Clock::duration::zero();
	}, [] {});
	KT1_CHECK_EQ(replay.PendingSlots(), size_t{4});
	KT1_CHECK_EQ(timed.PendingSlots(), replay.PendingSlots());
	KT1_CHECK_EQ(timed.slots.high, replay.slots.high);

	timed.Event(1, false);
	replay.Event(1, false);
	// The previous draw left 40us debt. One 150us rebuild spends the next draw's 120us.
	const std::vector<Expected> tape{{Work::Slot, 2, 150us}, {Work::Paths, 0, 0us}};
	size_t cursor = 0;
	timed.Frame(units, false, timedReader, false, [&] { return timedReader.workNow; },
		[&] { timedReader.workNow += 150us; });
	replay.FrameMeasured(units, false, replayReader, false, [&](Work kind, const auto& perform) {
		const int key = perform();
		KT1_CHECK(cursor < tape.size());
		if (cursor >= tape.size()) return Clock::duration::zero();
		const auto& item = tape[cursor++];
		KT1_CHECK(item.kind == kind && item.key == key);
		return item.cost;
	}, [] {});
	KT1_CHECK_EQ(cursor, tape.size());
	KT1_CHECK_EQ(replay.DirtyReads(), size_t{1});
	KT1_CHECK_EQ(timed.DirtyReads(), replay.DirtyReads());
	KT1_CHECK_EQ(timed.PendingSlots(), replay.PendingSlots());
	KT1_CHECK_EQ(timed.slots.high, replay.slots.high);
}

namespace {
int MarkersAtLeg(const RibbonBook& b, int leg) {
	int n = 0;
	for (int i = 0; i < b.slots.high; ++i) if (b.inst[i][13] == 1 && b.inst[i][16] == leg && b.inst[i][12] != 0) ++n;
	return n;
}
}

KT1_CASE("RIBBON-SHARED-LEGS", "owner 2026-12-19: far groups with one queue draw each line to the first waypoint, the shared leg after it once; it passes on when its drawer leaves") {
	Fake w;
	w.units[1] = E(1, 0, 0, 1000, 0);
	w.units[2] = E(2, 2000, 0, 1000, 0);
	RibbonBook b(PW);
	for (int i = 0; i < 4; ++i) b.Frame({1, 2}, false, w);
	KT1_CHECK_EQ(b.groups, 2);
	KT1_CHECK_EQ(MarkersAtLeg(b, 1), 2);                                         // each group's own waypoint mark... at the shared point
	KT1_CHECK_EQ(MarkersAtLeg(b, 2), 1);                                         // the shared leg's end drawn once
	w.units.erase(1);
	b.Event(1, true);
	for (int i = 0; i < 4; ++i) b.Frame({1, 2}, false, w);
	KT1_CHECK_EQ(MarkersAtLeg(b, 2), 1);                                         // the other group draws it now
}

KT1_CASE("RIBBON-SHARED-2000", "2,000 spread units with one three-point queue: one first leg each, the later legs once") {
	Fake w;
	std::vector<int> units;
	for (int u = 1; u <= 2000; ++u) {
		REntry e = E(u, (u % 50) * 200.0f, (u / 50) * 200.0f, 5000, 5000);
		RLeg c = e.legs.back(); c.z += 300; e.legs.push_back(c);
		w.units[u] = e;
		units.push_back(u);
	}
	RibbonBook b(PW);
	for (int i = 0; i < 2000 && (i == 0 || b.HasPendingWork()); ++i) b.Frame(units, false, w);
	KT1_CHECK_EQ(MarkersAtLeg(b, 2), 1);
	KT1_CHECK_EQ(MarkersAtLeg(b, 3), 1);
}


KT1_CASE("RIBBON-QUEUE-TAIL", "bug-queue-lines: units part way along one queued path (its tail left) make one group; the path is the longest queue's") {
	const LuaNumber pts[4][2] = {{1000, 1000}, {1400, 1200}, {1300, 1650}, {1700, 1550}};
	const int ids[4] = {10, 16, 10, 15};   // move, attack-move, move, patrol
	const auto entry = [&](int unit, LuaNumber x, LuaNumber z, int passed, LuaNumber jitter) {
		REntry e;
		e.unit = unit; e.x = x; e.z = z;
		for (int i = passed; i < 4; ++i) {
			RLeg l; l.id = ids[i]; l.fam = Fam::Movement; l.x = pts[i][0] + jitter; l.z = pts[i][1] - jitter;
			e.legs.push_back(l);
		}
		return e;
	};
	RibbonGrouper g;
	const int first = g.Add(entry(0, 900, 1000, 0, 0), PW);
	for (int u = 1; u < 40; ++u) {
		const int passed = u % 4;   // 0..3 waypoints already reached
		const LuaNumber x = passed == 0 ? 900 + (u % 5) * 20 : pts[passed - 1][0] + 30, z = passed == 0 ? 1000 : pts[passed - 1][1];
		KT1_CHECK_EQ(g.Add(entry(u, x, z, passed, static_cast<LuaNumber>(u % 3)), PW), first);
	}
	KT1_CHECK_EQ(g.list.size(), static_cast<size_t>(1));
	const RGroup& gr = g.pool[first];
	KT1_CHECK_EQ(gr.legs.size(), static_cast<size_t>(4));
	KT1_CHECK(std::fabs(gr.legs[0].x - 1000) < 3 && std::fabs(gr.legs[3].x - 1700) < 3);
	KT1_CHECK_EQ(g.entries.at(3).skip, 3);                  // one point left: the path's last leg
	KT1_CHECK_EQ(g.entries.at(0).skip, 0);
	KT1_CHECK(gr.x < 1000);                                   // the head's centre: only members still at the start
	// a unit whose remaining queue ends elsewhere stays apart, as does one whose tail orders differ
	REntry other = entry(90, 1300, 1650, 3, 0);
	other.legs[0].x = 2600;
	KT1_CHECK(g.Add(other, PW) != first);
	REntry kind = entry(91, 1300, 1650, 2, 0);
	kind.legs[0].id = 16;
	KT1_CHECK(g.Add(kind, PW) != first);
}

KT1_CASE("RIBBON-QUEUE-LOOP", "bug-queue-lines (L20361): a formation queue closing in a patrol loop is one group for the units walking to the loop and those on it, at either turn") {
	// move, attack-move, move, then the patrol loop A -> B -> back to A, every leg at its formation centre
	const LuaNumber pts[5][2] = {{1000, 1000}, {1400, 1200}, {1300, 1650}, {1700, 1550}, {1700, 1000}};
	const int ids[5] = {10, 16, 10, 15, 15};
	const auto leg = [&](int i) { RLeg l; l.id = ids[i]; l.fam = Fam::Movement; l.x = pts[i][0]; l.z = pts[i][1]; l.centred = true; return l; };
	const auto closeLoop = [&](REntry& e) { RLeg c; KT1_CHECK(PatrolClosing(e.legs, c)); e.legs.push_back(c); };
	const auto walking = [&](int unit, int passed) {   // still on the way: the queue from its next point on
		REntry e;
		e.unit = unit; e.x = passed == 0 ? 900 : pts[passed - 1][0] + 20; e.z = passed == 0 ? 1000 : pts[passed - 1][1];
		for (int i = passed; i < 5; ++i) e.legs.push_back(leg(i));
		closeLoop(e);
		return e;
	};
	const auto patrolling = [&](int unit, bool toB) {   // on the loop: the patrol point it walks to first
		REntry e;
		e.unit = unit; e.x = 1700; e.z = toB ? 1300 : 1200;
		e.legs.push_back(leg(toB ? 4 : 3));
		e.legs.push_back(leg(toB ? 3 : 4));
		closeLoop(e);
		return e;
	};
	RibbonGrouper g;
	const int first = g.Add(walking(0, 0), PW);
	for (int u = 1; u < 30; ++u) {
		const int stage = u % 5;   // 0..2: walking; 3: on the loop to A; 4: on the loop to B
		KT1_CHECK_EQ(g.Add(stage < 3 ? walking(u, stage) : patrolling(u, stage == 4), PW), first);
	}
	// the loop's members join a group a patrolling unit started, too
	RibbonGrouper h;
	const int loopFirst = h.Add(patrolling(0, true), PW);
	KT1_CHECK_EQ(h.Add(walking(1, 1), PW), loopFirst);
	KT1_CHECK_EQ(h.Add(patrolling(2, false), PW), loopFirst);
	KT1_CHECK_EQ(h.list.size(), static_cast<size_t>(1));
	KT1_CHECK_EQ(h.pool[loopFirst].legs.size(), static_cast<size_t>(5));   // the walking member's queue is the longest
	KT1_CHECK_EQ(g.list.size(), static_cast<size_t>(1));
	const auto& gl = g.pool[first].legs;   // the longest queue's legs, the loop in its order
	KT1_CHECK_EQ(gl.size(), static_cast<size_t>(6));
	KT1_CHECK(gl[3].x == 1700 && gl[3].z == 1550 && gl[4].x == 1700 && gl[4].z == 1000 && gl[5].closing && gl[5].z == 1550);
	KT1_CHECK_EQ(g.entries.at(0).skip, 0);
	KT1_CHECK_EQ(g.entries.at(2).skip, 2);   // walking, two points passed
	KT1_CHECK_EQ(g.entries.at(3).skip, 3);   // on the loop, walking to A
	KT1_CHECK_EQ(g.entries.at(4).skip, 4);   // on the loop, walking to B
	// a loop through another point, or a different leg before the loop, stays apart
	REntry other = patrolling(90, false);
	other.legs[1].z = 400;
	other.legs.back().z = other.legs[0].z;
	KT1_CHECK(g.Add(other, PW) != first);
	REntry head = walking(91, 2);
	head.legs[0].x = 2600;
	KT1_CHECK(g.Add(head, PW) != first);
}

KT1_CASE("RIBBON-PATROL-NEXT", "bug-queue-lines: a patrolling unit's queue is turned so that the point it walks to (the queue's back) comes first") {
	const auto legs = [](std::initializer_list<int> ids) {
		std::vector<RLeg> v;
		LuaNumber x = 0;
		for (const int id : ids) { RLeg l; l.id = id; l.x = x; x = x + 100; v.push_back(l); }
		return v;
	};
	std::vector<RLeg> loop = legs({15, 15, 15});
	PatrolNext(loop);
	KT1_CHECK(loop[0].x == 200 && loop[1].x == 0 && loop[2].x == 100);
	std::vector<RLeg> headed = legs({10, 15, 15});
	PatrolNext(headed);
	KT1_CHECK(headed[0].x == 0 && headed[1].x == 200 && headed[2].x == 100);
	std::vector<RLeg> one = legs({10, 15});
	PatrolNext(one);
	KT1_CHECK(one[0].x == 0 && one[1].x == 100);
	std::vector<RLeg> none = legs({15, 10});
	PatrolNext(none);
	KT1_CHECK(none[0].x == 0 && none[1].x == 100);
}

KT1_CASE("RIBBON-GROUP-GROWS", "a group that grows one unit at a time has the figures of one fitted whole, to the last bit, with a new longest member and with a loop") {
	constexpr int MOVE = 10, PATROL = 15;
	const auto entry = [&](int unit, int passed, bool loop) {
		REntry e;
		e.unit = unit; e.x = 900 + unit * 7.3; e.z = 1000 + (unit % 7) * 11.1;
		for (int i = passed; i < 5; ++i) {
			RLeg l; l.id = loop ? PATROL : MOVE; l.fam = Fam::Movement; l.centred = loop;
			l.x = 1000 + i * 310.7 + (unit % 3) * 0.7; l.y = unit * 0.1; l.z = 1200 + (i % 2) * 433.3 - (unit % 5) * 0.3;
			e.legs.push_back(l);
		}
		if (loop) { RLeg l = e.legs.front(); l.closing = true; e.legs.push_back(l); }
		return e;
	};
	for (const bool loop : {false, true}) {
		RibbonGrouper g;
		for (int u = 0; u < 60; ++u) {
			const int h = g.Add(entry(u, loop ? 0 : (u < 9 ? 3 : u % 4), loop), PW);   // 9 and 12 are longer than all before them
			g.Settle(PW);
			RGroup whole = g.pool[h];
			g.Fit(whole, PW);
			const RGroup& grown = g.pool[h];
			bool same = grown.n == whole.n && grown.x == whole.x && grown.z == whole.z && grown.leader == whole.leader && grown.legs.size() == whole.legs.size();
			for (size_t i = 0; same && i < whole.legs.size(); ++i)
				same = grown.legs[i].x == whole.legs[i].x && grown.legs[i].y == whole.legs[i].y && grown.legs[i].z == whole.legs[i].z;
			KT1_CHECK(same);
		}
		KT1_CHECK_EQ(g.list.size(), static_cast<size_t>(1));
	}
}
