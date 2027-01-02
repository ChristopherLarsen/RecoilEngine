/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/Front/Profile.h"
#include "Game/KT1/Core/HudSelect/BandBox.h"
#include "Game/KT1/Core/HudSelect/CarriedMarks.h"
#include "Game/KT1/Core/HudSelect/Select.h"
#include "Game/KT1/Core/HudSelect/SelectionGrid.h"
#include "Game/KT1/Core/HudSelect/UnitLabels.h"
#include "Game/KT1/Core/Input/GuardDrag.h"
#include "Game/KT1/Test/TestIdent.h"
#include <cmath>

using KT1::Test::Is;
using KT1::Test::Race;

using namespace KT1::Core::HudSelect;

KT1_CASE("HUD-SELECT-GROUP-MIX", "Bulkhead groups rank five types by count and stabilize ties by definition") {
	const auto name = [](int id) { return std::to_string(id); };
	GroupMix mix;
	KT1_CHECK(mix.Tip(name).empty() && mix.count == 0);
	mix.Add(9);
	KT1_CHECK(mix.Tip(name) == "1 x 9" && mix.count == 1);
	for (int id: {2, 3, 5, 4, 2, 5}) mix.Add(id);
	KT1_CHECK(mix.Tip(name) == "2 x 2, 2 x 5, 1 x 3, 1 x 4, 1 x 9");
	for (int id: {7, 7, 7}) mix.Add(id);
	KT1_CHECK(mix.count == 10 && mix.Tip(name) == "3 x 7, 2 x 2, 2 x 5, 1 x 3, 1 x 4, ...");
	mix.Add(9);
	KT1_CHECK(mix.count == 11 && mix.Tip(name) == "3 x 7, 2 x 2, 2 x 5, 2 x 9, 1 x 3, ...");
	GroupMix changed;
	for (int id: {3, 4, 2, 5, 5, 9, 2, 7, 7, 7, 9}) changed.Add(id);
	KT1_CHECK(changed.count == mix.count && changed.Tip(name) == mix.Tip(name));
	for (int i = mix.count; i < 999; ++i) mix.Add(3);
	KT1_CHECK(!mix.Wide());
	mix.Add(3);
	KT1_CHECK(mix.Wide());
}

KT1_CASE("HUD-SELECT-GLASS-GROUPS", "make room for all ten groups above the card, hover and order tray") {
	KT1_CHECK(GlassGroupColumns(5, 404) == 1);
	KT1_CHECK(GlassGroupColumns(6, 404) == 2);
	KT1_CHECK(GlassGroupColumns(10, 404) == 2);
	KT1_CHECK(GlassGroupColumns(10, 548) == 2);
	KT1_CHECK(GlassGroupColumns(10, 764) == 1);
	KT1_CHECK(GlassGroupColumns(10, 403) == 4);
	KT1_CHECK(GlassGroupColumns(10, 320) == 4);
	KT1_CHECK(GlassGroupColumns(10, 614) == 1);
	KT1_CHECK(GlassGroupColumns(10, 613) == 2);
}
KT1_CASE("HUD-SELECT-GLASS-GROUPS-MAP", "owner 2026-12-31: the open overview map and the group bar never stand on each other") {
	const GlassBox first{8, 178, 216, 386};                       // the map's place in the sheet
	const auto at = [](size_t n, float edge, std::optional<GlassBox> map, float left, float top, int columns) {
		const auto r = PlaceGlassGroups(n, edge, map);
		return r.left == left && r.top == top && r.columns == columns;
	};
	KT1_CHECK(at(10, 764, std::nullopt, 0, 160, 1));              // closed: as before
	KT1_CHECK(at(3, 764, first, 0, 394, 1));                      // open: under it
	KT1_CHECK(at(10, 764, first, 0, 394, 2));
	KT1_CHECK(at(0, 764, first, 0, 394, 1));                      // the folded bar's arrow too
	KT1_CHECK(at(10, 404, first, 224, 160, 2));                   // the largest interface: no room under it, so beside
	KT1_CHECK(at(10, 764, GlassBox{900, 178, 1108, 386}, 0, 160, 1));   // the player moved it away
	KT1_CHECK(at(2, 764, GlassBox{8, 500, 216, 708}, 0, 160, 1));       // it stands lower than two groups reach
	for (size_t n = 0; n <= 10; ++n) for (float edge = 320; edge <= 900; edge += 7) for (float top = 20; top < 700; top += 31) {
		const GlassBox map{8, top, 216, top + 208};
		const auto r = PlaceGlassGroups(n, edge, map);
		const float right = r.left + (r.columns == 4 ? 212.0f : r.columns == 2 ? 112.0f : 60.0f);
		const float bottom = r.top + 30 + 42 * static_cast<float>(GlassGroupRows(n, r.columns));
		KT1_CHECK(r.left >= map.right || right <= map.left || r.top >= map.bottom || bottom <= map.top);
	}
}

KT1_CASE("HUD-CARRIED-MARKS", "UI20 the marked units of the whole selection go down at one click, carrier by carrier, and the rest stay aboard") {
	using namespace KT1::Core::HudSelect;
	const std::vector<Aboard> list{{1, 10}, {1, 11}, {1, 12}, {2, 20}, {3, 30}};
	CarriedMarks m;
	KT1_CHECK(m.Empty() && m.Orders(list, false).empty());
	for (const int u: {12, 10, 20}) m.Toggle(u);
	auto o = m.Orders(list, false);
	KT1_CHECK_EQ(o.size(), size_t{3});
	KT1_CHECK(o[0].carrier == 1 && o[0].unit == 10 && !o[0].queued);     // a carrier's first replaces its orders
	KT1_CHECK(o[1].carrier == 1 && o[1].unit == 12 && o[1].queued);
	KT1_CHECK(o[2].carrier == 2 && o[2].unit == 20 && !o[2].queued);
	for (const auto& q: m.Orders(list, true)) KT1_CHECK(q.queued);
	m.Toggle(10);                                                         // a second click takes the mark away
	KT1_CHECK(!m.Has(10) && m.Has(12));
	m.Keep({{1, 10}, {1, 12}});                                           // 20 is aboard no more
	KT1_CHECK(!m.Has(20) && m.Orders(list, false).size() == 1);
	m.Toggle(12);
	KT1_CHECK(m.Empty());
}

KT1_CASE("HUD-SELECT-QUIET", "a scripted change suppresses only the matching callback and keeps the next new unit audible") {
	SelectionCue cue;
	KT1_CHECK(cue.Changed({0, 1}) == 0);
	cue.Quiet({3, 2});
	KT1_CHECK(!cue.Changed({2, 3}));
	KT1_CHECK(cue.Changed({2, 3, 0}) == 0);
	cue.Quiet({9});
	KT1_CHECK(cue.Changed({8}) == 8 && cue.Changed({9}) == 9);
	KT1_CHECK(!cue.Changed({}));
	KT1_CHECK(!StockSelectSound(true, false) && StockSelectSound(false, false) && StockSelectSound(true, true));   // a box: one sound
}

KT1_CASE("SEL-BAND-BOX-EDGE", "DS-000173: a drag box takes a unit whose box it touches, not only one whose middle it holds") {
	// the eye at the origin looking along +z; the rectangle is x and y in -0.1..0.1 at depth 1, so -10..10 at depth 100
	const BandSolid band({0, 0, 0}, {Vec{-0.1f, 0.1f, 1}, Vec{0.1f, 0.1f, 1}, Vec{0.1f, -0.1f, 1}, Vec{-0.1f, -0.1f, 1}}, {0, 0, 1}, 1000.0f);
	const auto at = [](float x, float y, float z, float half) { return UnitBox{{x, y, z}, {Vec{1, 0, 0}, Vec{0, 1, 0}, Vec{0, 0, 1}}, {half, half, half}}; };
	KT1_CHECK(band.Takes(at(0, 0, 100, 1)));        // inside
	KT1_CHECK(band.Takes(at(0, 0, 100, 50)));       // larger than the rectangle on every side
	for (const float side: {-1.0f, 1.0f}) {
		KT1_CHECK(band.Takes(at(side * 14, 0, 100, 5)));    // the middle is outside, the edge is in
		KT1_CHECK(band.Takes(at(0, side * 14, 100, 5)));
		KT1_CHECK(!band.Takes(at(side * 14, 0, 100, 2)));   // wholly outside
		KT1_CHECK(!band.Takes(at(0, side * 14, 100, 2)));
	}
	KT1_CHECK(!band.Takes(at(0, 0, -100, 5)));      // behind the camera
	KT1_CHECK(!band.Takes(at(0, 0, 1100, 5)));      // beyond its reach
	// a long unit lying across the view reaches the rectangle; the same unit turned along the view does not
	const float half = 20.0f;
	KT1_CHECK(band.Takes({{25, 0, 100}, {Vec{0, 0, -1}, Vec{0, 1, 0}, Vec{1, 0, 0}}, {2, 2, half}}));
	KT1_CHECK(!band.Takes({{25, 0, 100}, {Vec{1, 0, 0}, Vec{0, 1, 0}, Vec{0, 0, 1}}, {2, 2, half}}));
}

KT1_CASE("HUD-SELECT-ARMED-PRESS", "Move issued and disarmed before the selection poll owns the click and long drag") {
	using Phase = BandGesture::Phase;
	for (bool shift: {false, true}) {
		BandGesture gesture;
		// InputFormation::PressArmed handles the ground order before HudSelect::Pointer samples the button.
		const int move = KT1::Core::Input::ArmedPressOrder(10, true, 25, 39415, false);
		KT1_CHECK(move == 10);
		const bool claimed = move != 0;
		const bool stillArmed = shift;
		KT1_CHECK(gesture.Sample(true, claimed, stillArmed) == Phase::Idle);
		KT1_CHECK(gesture.Sample(false, false, stillArmed) == Phase::Idle);   // click
		KT1_CHECK(gesture.Sample(true, claimed, stillArmed) == Phase::Idle);
		KT1_CHECK(BoxLatched(160, 90));   // pilot: enough movement to latch a normal band
		KT1_CHECK(gesture.Sample(true, claimed, false) == Phase::Idle);    // Shift released or right cancel
		KT1_CHECK(gesture.Sample(false, false, false) == Phase::Idle);
		KT1_CHECK(gesture.Sample(true, false, false) == Phase::Begin);
		KT1_CHECK(gesture.Sample(true, false, false) == Phase::Holding);
		KT1_CHECK(gesture.Sample(false, false, false) == Phase::Released);
	}
}

KT1_CASE("HUD-SELECT-ARMED-EDGES", "the claim belongs only to its press even across missed frames or a focus release") {
	using Phase = BandGesture::Phase;
	BandGesture gesture;
	KT1_CHECK(gesture.Sample(true, false, false) == Phase::Begin);
	KT1_CHECK(gesture.Sample(true, true, false) == Phase::Cancelled);   // a new order before the old up was polled
	KT1_CHECK(gesture.Sample(true, true, false) == Phase::Idle);
	KT1_CHECK(gesture.Sample(true, false, false) == Phase::Begin);      // release and new left press between updates
	KT1_CHECK(gesture.Sample(false, false, false) == Phase::Released);
	KT1_CHECK(gesture.Sample(true, true, false) == Phase::Idle);
	KT1_CHECK(gesture.Sample(false, false, false) == Phase::Idle);      // focus loss while the order was held
	KT1_CHECK(gesture.Sample(true, false, false) == Phase::Begin);
	KT1_CHECK(gesture.Sample(false, false, false) == Phase::Released);
}

KT1_CASE("HUD-SELECT-BOX-ONCE", "a box tells one change, what it keeps: the engine's own box with an engineer in it is never told (faf-re ui/SelectionDragger.cpp:399-419, gamemain.lua:697)") {
	// tanks 1 and 2 are selected, 3 is an engineer: a round is what the host sees each frame, then HudSelect answers the release
	const auto told = [](Units before, bool waits) {
		SelectionCue cue;
		cue.Changed(before);
		int sounds = 0;
		Units selected{1, 2, 3}, last = before;     // the engine's box has taken all three, the button is up
		for (int frame = 0; frame < 3; ++frame) {
			const bool held = frame == 0;
			if (!(waits && SelectionWaits(held, false)) && selected != last) {
				last = selected;
				sounds += cue.Changed(selected).has_value();
			}
			if (frame == 0) selected = {1, 2};      // HudSelect's own box, by rank
		}
		return sounds;
	};
	KT1_CHECK(told({1, 2}, true) == 0 && told({}, true) == 1 && told({1}, true) == 1);
	KT1_CHECK(told({1, 2}, false) == 1);           // as it was: the engineer spoke
	KT1_CHECK(!SelectionWaits(true, true) && !SelectionWaits(false, false));   // a change while the box is dragged, or without one, is told at once
}

KT1_CASE("HUD-SELECT-CUE-ADDED", "audit-ui-sounds-selection: only the first added unit speaks, once per change; a deselect or shrink is silent") {
	SelectionCue cue;
	KT1_CHECK(cue.Changed({4, 5, 6}) == 4);     // a new selection: its first unit only
	KT1_CHECK(!cue.Changed({4, 5, 6}));         // the same selection again: nothing
	KT1_CHECK(!cue.Changed({5}));               // shrinking: nothing
	KT1_CHECK(cue.Changed({5, 7, 8}) == 7);     // growing: the first unit added, not the kept one
	KT1_CHECK(!cue.Changed({}));                // deselect: nothing
}

KT1_CASE("HUD-SELECT-THRESHOLD", "regular, replay and reclaim distances respect UI scale and the replay-only multiplier") {
	const auto regular = DragThreshold(6, 1.5f);
	const auto replay = DragThreshold(10, 1.5f, 2);
	const auto reclaim = DragThreshold(2, 1.5f);
	KT1_CHECK(regular == 9 && replay == 30 && reclaim == 3);
	KT1_CHECK(!Dragged(9, -9, regular) && Dragged(10, 5, regular));
	KT1_CHECK(!Dragged(10, 5, replay) && Dragged(-31, 0, replay));
	KT1_CHECK(Dragged(0, 4, reclaim) && !Dragged(0, 4, DragThreshold(10, 1, 0.5f)));
}

KT1_CASE("HUD-SELECT-BOX-LATCH", "OR11: a box starts past 4 px in a straight line from the press, whatever the click tolerance (faf-re ui/SelectionDragger.cpp:31-37)") {
	KT1_CHECK(BOX_LATCH == 4.0f);
	KT1_CHECK(!BoxLatched(4, 0) && !BoxLatched(0, -4) && !BoxLatched(3, 2) && !BoxLatched(-2, 3));
	KT1_CHECK(BoxLatched(3, 3) && BoxLatched(5, 0) && BoxLatched(0, -4.1f));   // 4.24 px on the diagonal latches; max(|dx|,|dy|) would not
}

KT1_CASE("HUD-SELECT-PICK-NEAREST", "OR11: the unit nearest the cursor inside the +-N px square is picked; the square is the tolerance option at the UI scale (faf-re ui/UiRuntimeTypes.cpp UpdateSelection)") {
	KT1_CHECK(PICK_REGULAR == 10.0f && PICK_REPLAY == 20.0f);
	KT1_CHECK(PickHalf(10, 1) == 10 && PickHalf(10, 1.5f) == 15 && PickHalf(20, 1, 2) == 40 && PickHalf(200, 1) == 80);
	KT1_CHECK(!NearestPick({}, 100, 100));
	KT1_CHECK(NearestPick({{7, 108, 100}, {3, 96, 103}, {9, 100, 109}}, 100, 100) == 3);   // 5 px beats 8 and 9
	KT1_CHECK(NearestPick({{4, 104, 100}, {5, 96, 100}}, 100, 100) == 4);                  // a tie: the first
}

KT1_CASE("HUD-SELECT-FOREIGN-CLICK", "OR12: a plain click on another army's unit empties the selection; Shift or Ctrl keep it (faf-re sim/CWldSession.cpp:10674-10679,10705-10710)") {
	KT1_CHECK(!KeepOnForeignClick(false, false) && KeepOnForeignClick(true, false) && KeepOnForeignClick(false, true) && KeepOnForeignClick(true, true));
}

KT1_CASE("HUD-SELECT-BAND", "a band replaces; a Shift band adds what is missing, else removes") {
	KT1_CHECK(Band({3, 1}, {7}, false) == Units({3, 1}));
	KT1_CHECK(Band({3, 7}, {7}, true) == Units({7, 3}));
	KT1_CHECK(Band({7}, {7, 8}, true) == Units({8}));
	KT1_CHECK(Band({}, {7}, true) == Units({7}) && Band({}, {7}, false).empty());
}

KT1_CASE("HUD-SELECT-PRIORITY", "rank ties survive a plain band, Shift adds or removes the full group") {
	enum Unit { Tank, Builder, Scout, Unfinished, Upgrading, Ally, Enemy, Transport };
	const BandRanks ranks;
	const auto select = [&](const Units& list, bool shift = false) {
		return Boxable(list, shift, [&](int u) -> std::optional<int> {
			if (u == Ally || u == Enemy || (!shift && u == Unfinished)) return {};
			if (u == Builder) return ranks.builder;
			if (u == Upgrading) return ranks.structure;
			if (u == Transport) return ranks.transport;
			return u == Scout ? ranks.scout : ranks.combat;
		});
	};
	const Units mixed{Upgrading, Ally, Builder, Tank, Unfinished, Enemy, Scout};
	KT1_CHECK(select(mixed) == Units({Tank, Scout}));
	KT1_CHECK(select({Builder, Transport, Upgrading}) == Units({Transport}));
	KT1_CHECK(select({Upgrading, Builder}) == Units({Builder}));
	KT1_CHECK(select({Upgrading, Unfinished}) == Units({Upgrading}));
	KT1_CHECK(select({Unfinished, Enemy, Ally}).empty());
	const auto shifted = select(mixed, true);
	KT1_CHECK(shifted == Units({Upgrading, Builder, Tank, Unfinished, Scout}));
	KT1_CHECK(Band(shifted, {Tank}, true) == Units({Tank, Upgrading, Builder, Unfinished, Scout}));
	KT1_CHECK(Band(shifted, shifted, true).empty());
}

KT1_CASE("HUD-SELECT-UNFINISHED", "an unfinished unit can be selected only as a factory, or when it takes orders while it is built") {
	KT1_CHECK(UnfinishedSelectable(true, false, false));    // a half-built factory
	KT1_CHECK(UnfinishedSelectable(false, false, true));    // a half-built tier 1 extractor
	KT1_CHECK(!UnfinishedSelectable(false, false, false));  // a half-built tank or mass storage
	KT1_CHECK(!UnfinishedSelectable(true, true, false));    // a drone station: a factory only in our engine
}

KT1_CASE("HUD-SELECT-KINDS", "classify mobile producers, transports, workers and aliases before using engine flags") {
	BandRanks ranks;
	KT1::Core::HudKit::Def d;
	d.speed = 1;
	d.builder = true;
	d.transportCapacity = 10;
	auto& code = d.params["eco_code"];
	code = "T3-NAV-CARR-X";
	d.ident = Is("T3-NAV-CARR", Race::Arachnid);
	KT1_CHECK(ranks.Rank(d) == ranks.combat);
	code = "T1-AIR-TRANS-X";
	d.ident = Is("T1-AIR-TRANS", Race::Arachnid);
	KT1_CHECK(ranks.Rank(d) == ranks.transport);
	code = "T2-ENG-B-A";
	d.ident = Is("T2-LAND-ENG-COMBAT");
	KT1_CHECK(ranks.Rank(d) == ranks.builder);
	code = "T3-LAND-DEPUTY-X";
	d.ident = Is("T3-LAND-DEPUTY", Race::Arachnid);
	KT1_CHECK(ranks.Rank(d) == ranks.combat);
	code = "T4-LAND-MEGA-X";
	d.ident = Is("T4-LAND-GIANT", Race::Arachnid);
	KT1_CHECK(ranks.Rank(d) == ranks.structure);
	code = "T2-AIR-DRONE-A";
	d.ident = Is("T2-AIR-DRONE");
	KT1_CHECK(ranks.Rank(d) == ranks.builder);
	ranks.kinds[code] = ranks.combat;
	KT1_CHECK(ranks.Rank(d) == ranks.combat);
	d.params["parity_code"] = code;
	code.clear();
	KT1_CHECK(ranks.Rank(d) == ranks.combat);
	// V10 General: a deputy's own rank wins over the one its shared code has
	code = "T3-LAND-DEPUTY-A";
	d.ident = Is("T3-LAND-DEPUTY");
	ranks.kinds[code] = ranks.combat;
	d.params["sel_rank"] = "3";
	KT1_CHECK(ranks.Rank(d) == 3);
	d.params["sel_rank"] = "1";
	KT1_CHECK(ranks.Rank(d) == 1);
}

KT1_CASE("HUD-SELECT-NONBOX", "only mixed selections drop low-priority units") {
	const auto scout = [](int u) { return u == 1 || u == 2; };
	KT1_CHECK(NonBox({1, 3, 2, 4}, scout) == Units({3, 4}));
	KT1_CHECK(NonBox({1, 2}, scout) == Units({1, 2}));
	KT1_CHECK(NonBox({3, 4}, scout) == Units({3, 4}));
}

KT1_CASE("HUD-SELECT-CLICK", "plain, Shift, Ctrl, both, and a double click") {
	const auto kind = [](int u) { return u % 2; };
	const Units all{1, 3, 5}, shown{1, 3};
	KT1_CHECK(Click({2}, 1, {}, false, kind, all, shown) == Units({1}));
	KT1_CHECK(Click({2}, 1, {true, false}, false, kind, all, shown) == Units({2, 1}));
	KT1_CHECK(Click({1, 2}, 1, {true, false}, false, kind, all, shown) == Units({2}));
	KT1_CHECK(Click({2}, 1, {false, true}, false, kind, all, shown) == all);
	KT1_CHECK(Click({1, 2, 3}, 1, {true, true}, false, kind, all, shown) == Units({2}));
	KT1_CHECK(Click({2, 3}, 1, {true, true}, false, kind, all, shown) == Units({2, 3, 1, 5}));
	KT1_CHECK(Click({2}, 1, {}, true, kind, all, shown) == shown);
	KT1_CHECK(Click({2, 1}, 1, {true, false}, true, kind, all, shown) == Units({2, 1, 3}));
	KT1_CHECK(Click({2}, 1, {true, false}, true, kind, all, shown) == Units({2, 3}));
}

// A field as a player sees it: units of a few kinds, some out of the picture. Each press goes the way the game's does:
// the pair of clicks, the kind in view, then the new selection.
namespace {
struct Field {
	struct One { int id; int kind; ViewFact fact{true, true, true, false}; };
	std::vector<One> units;
	Units selection;
	ClickPair pair;
	void Press(int u, float now, Mods mods = {}) {
		const auto kind = [this](int v) { for (const auto& o: units) if (o.id == v) return o.kind; return -1; };
		const bool twice = pair.Twice(u, now, 0.5f);
		Units all, shown;
		if (mods.ctrl) for (const auto& o: units) if (o.kind == kind(u) && KindAcrossMap({true, o.fact.selectable, o.fact.carried, 1.0f})) all.push_back(o.id);
		if (twice && !mods.ctrl) {
			shown = {u};
			for (const auto& o: units) {
				ViewFact f = o.fact;
				f.same = o.kind == kind(u);
				if (o.id != u && KindInView(f)) shown.push_back(o.id);
			}
		}
		selection = Click(selection, u, mods, twice, kind, all, shown);
	}
};
constexpr int TANK = 1, GUN = 2, PLANT = 3;
constexpr ViewFact AWAY{true, true, false, false}, UNBUILT{true, false, true, false}, ABOARD{true, true, true, true};
Field Mixed() {   // tanks 1 to 3 in view, 4 out of view, 5 aboard a transport; guns 11, 12; plants 21, 22 and 23, which cannot be selected yet
	return {{{1, TANK}, {2, TANK}, {3, TANK}, {4, TANK, AWAY}, {5, TANK, ABOARD}, {11, GUN}, {12, GUN}, {21, PLANT}, {22, PLANT}, {23, PLANT, UNBUILT}}, {}, {}};
}
constexpr Mods SHIFT{true, false};
}

KT1_CASE("SEL-CLICK-PAIR", "two clicks on one unit in time are a double click; a third, a late or another unit's is a first one") {
	ClickPair p;
	KT1_CHECK(!p.Twice(1, 10.0f, 0.5f));
	KT1_CHECK(p.Twice(1, 10.5f, 0.5f));
	KT1_CHECK(!p.Twice(1, 10.6f, 0.5f));
	KT1_CHECK(!p.Twice(1, 11.2f, 0.5f));
	KT1_CHECK(p.Twice(1, 11.3f, 0.5f));
	KT1_CHECK(!p.Twice(1, 12.0f, 0.5f));
	KT1_CHECK(!p.Twice(2, 12.1f, 0.5f));
	KT1_CHECK(!p.Twice(1, 12.2f, 0.5f));
	p.End();                              // a box or an empty place between two clicks
	KT1_CHECK(!p.Twice(1, 12.3f, 0.5f));
}

KT1_CASE("SEL-CLICK-SINGLE", "a click takes the one unit, out of a mixed group too; two kinds clicked fast stay two single clicks") {
	Field f = Mixed();
	f.Press(1, 0.0f);
	KT1_CHECK(f.selection == Units({1}));
	f.selection = {1, 2, 11, 21};
	f.Press(11, 2.0f);
	KT1_CHECK(f.selection == Units({11}));
	f.Press(1, 2.1f);
	KT1_CHECK(f.selection == Units({1}));
	f.Press(2, 2.2f);                     // another tank, not a double click
	KT1_CHECK(f.selection == Units({2}));
}

KT1_CASE("SEL-CLICK-DOUBLE", "a double click takes the kind in view and drops the rest of a mixed group; the late second click does not") {
	Field f = Mixed();
	f.selection = {11, 21};
	f.Press(1, 0.0f);
	f.Press(1, 0.2f);
	KT1_CHECK(f.selection == Units({1, 2, 3}));
	f.Press(1, 0.3f);                     // the third click of a fast row: one unit again
	KT1_CHECK(f.selection == Units({1}));
	f = Mixed();
	f.Press(1, 0.0f);
	f.Press(1, 0.8f);
	KT1_CHECK(f.selection == Units({1}));
}

KT1_CASE("SEL-CLICK-SHIFT", "Shift adds or removes one unit; with a double click it adds the kind in view to a mixed group") {
	Field f = Mixed();
	f.Press(11, 0.0f);
	f.Press(1, 1.0f, SHIFT);
	KT1_CHECK(f.selection == Units({11, 1}));
	f.Press(1, 1.2f, SHIFT);
	KT1_CHECK(f.selection == Units({11, 1, 2, 3}));
	f.Press(2, 3.0f, SHIFT);
	KT1_CHECK(f.selection == Units({11, 1, 3}));
	f.selection = {1, 11};                // the clicked unit was selected: the first click takes it out, and it stays out
	f.Press(1, 5.0f, SHIFT);
	f.Press(1, 5.2f, SHIFT);
	KT1_CHECK(f.selection == Units({11, 2, 3}));
}

KT1_CASE("SEL-CLICK-BUILDINGS", "a building is clicked like a unit; its double click leaves out one that cannot be selected yet") {
	Field f = Mixed();
	f.Press(21, 0.0f);
	KT1_CHECK(f.selection == Units({21}));
	f.Press(21, 0.2f);
	KT1_CHECK(f.selection == Units({21, 22}));
	f.Press(1, 2.0f);
	f.Press(22, 3.0f, SHIFT);
	KT1_CHECK(f.selection == Units({1, 22}));
	f.Press(22, 3.2f, SHIFT);
	KT1_CHECK(f.selection == Units({1, 22, 21}));
}

KT1_CASE("SEL-CLICK-VIEW", "the kind in view: in any part of the picture, selectable, not aboard a transport") {
	KT1_CHECK(KindInView({true, true, true, false}));
	KT1_CHECK(!KindInView({false, true, true, false}));
	KT1_CHECK(!KindInView(UNBUILT));
	KT1_CHECK(!KindInView(AWAY));
	KT1_CHECK(!KindInView(ABOARD));
}

KT1_CASE("HUD-SELECT-GROUPS", "membership of several groups, stealing, deaths and joins") {
	Groups g;
	const auto alive = [](int u) { return u != 9; };
	g.Assign(1, {5, 2, 9}, false);
	g.Assign(2, {5}, false);
	KT1_CHECK(g.Members(1, alive) == Units({2, 5}) && g.Of(5) == Units({1, 2}));
	g.Assign(3, {5}, true);
	KT1_CHECK(g.Of(5) == Units({3}) && g.Members(2, alive).empty());
	KT1_CHECK(g.Forget(5) == Units({3}) && g.Of(5).empty());
	g.Join(7, {1, 4});
	KT1_CHECK(g.Of(7) == Units({1, 4}));
	g.Assign(1, {}, false);
	KT1_CHECK(g.Members(1, alive).empty());
}

KT1_CASE("HUD-SELECT-GROUPS-UPGRADE", "an upgraded structure passes its groups on only when it was selected") {
	Groups g;
	const auto alive = [](int) { return true; };
	g.Assign(1, {5, 6}, false);
	g.Assign(9, {5}, false);
	g.Upgraded(7, g.Forget(5), false);       // not selected: out of both groups
	KT1_CHECK(g.Of(7).empty() && g.Members(1, alive) == Units({6}) && g.Members(9, alive).empty());
	g.Assign(9, {6}, false);
	g.Upgraded(8, g.Forget(6), true);        // selected: into every group of the old one
	KT1_CHECK(g.Of(8) == Units({1, 9}) && g.Members(1, alive) == Units({8}));
	g.Assign(4, {30}, false);
	g.Upgraded(31, g.Forget(30), false, true);   // OR16: a factory's upgrade keeps its groups, selected or not (selection.lua:210-237)
	KT1_CHECK(g.Of(31) == Units({4}) && g.Members(4, alive) == Units({31}));
}

KT1_CASE("HUD-SELECT-GROUPS-FOCUS", "army control union: a group recalled while an ally's army is in view keeps the units of my own") {
	Groups g;
	const auto alive = [](int u) { return u != 9; };
	g.Assign(1, {2, 5, 9}, false);         // mine
	g.Add(1, {12}, false);                 // an ally's
	const auto mine = [](int u) { return u < 10; };
	const auto ally = [](int u) { return u >= 10; };
	KT1_CHECK(g.Members(1, alive, ally) == Units{12});
	KT1_CHECK(g.Members(1, alive, mine) == Units({2, 5}));   // back at my own: only the dead one is gone
	g.Assign(2, {5}, false);
	KT1_CHECK(g.Members(2, alive, ally).empty() && g.Members(2, alive, mine) == Units{5});
}

KT1_CASE("HUD-SELECT-CONTROL", "17-184/191: transfer drops every group and the previous selection only on loss of control") {
	Groups g;
	g.Assign(1, {2, 5}, false);
	g.Assign(2, {5}, false);
	std::optional<Units> previous = Units{5, 2};
	g.Transferred(5, true, previous);
	KT1_CHECK(g.Of(5) == Units({1, 2}) && previous == Units({5, 2}));
	g.Transferred(5, false, previous);
	KT1_CHECK(g.Of(5).empty() && !g.All().contains(2));
	KT1_CHECK(g.Of(2) == Units{1} && previous == Units{2});
}

KT1_CASE("HUD-SELECT-LABELS", "overhead set and control group labels follow multiple memberships in hotkey order") {
	Groups g;
	g.Assign(0, {5}, false);
	g.Assign(2, {5, 6}, false);
	g.Assign(1, {5}, false);
	g.Produced(7, 5, true, true);
	const auto names = g.LabelsByUnit(10);
	KT1_CHECK(names.contains(5) && names.contains(7) && names.contains(6) &&
	          names.at(5) == "1 2 0" && names.at(7) == "1 2 0" && names.at(6) == "2");
	g.Assign(3, {5}, true);
	g.Forget(7);
	const auto changed = g.LabelsByUnit(10);
	KT1_CHECK(changed.contains(5) && changed.at(5) == "3" && !changed.contains(7));
}

KT1_CASE("HUD-SELECT-LABELS-KEPT", "the kept label texts follow every way a group can change") {
	Groups g;
	const auto same = [&g] {
		Groups fresh;
		for (const auto& [n, set]: g.All()) fresh.Add(n, Units(set.begin(), set.end()), false);
		return g.LabelsByUnit(10) == fresh.LabelsByUnit(10);
	};
	g.Assign(1, {5, 6}, false);
	KT1_CHECK(same() && &g.LabelsByUnit(10) == &g.LabelsByUnit(10));
	g.Add(2, {6, 7}, false);
	KT1_CHECK(same());
	g.Join(8, {1, 2});
	KT1_CHECK(same());
	g.Members(1, [](int u) { return u != 5; });
	KT1_CHECK(same() && !g.LabelsByUnit(10).contains(5));
	g.Forget(6);
	KT1_CHECK(same());
	g.Assign(2, {}, false);
	KT1_CHECK(same());
	g.Clear();
	KT1_CHECK(same() && g.LabelsByUnit(10).empty());
}

KT1_CASE("HUD-SELECT-LABEL-ROWS", "names respect visible attachments and large text clears the group numbers") {
	KT1_CHECK(!Labels::Visible(true, false, false, true));   // stored in a carrier
	KT1_CHECK(!Labels::Visible(false, true, true, true));    // hidden transport slot
	KT1_CHECK(!Labels::Visible(false, false, true, false));
	KT1_CHECK(Labels::Visible(false, false, true, true) && Labels::Visible(false, false, false, false));
	KT1_CHECK(Labels::Below(12) == 32 && Labels::Above(12, true) == 50);
	for (const float size: {10.0f, 12.0f, 14.0f, 18.0f}) {
		KT1_CHECK(Labels::Below(size) - Labels::UNDER > (size + Labels::GROUP) / 2);
		KT1_CHECK(Labels::Above(size, true) - Labels::OVER >= (size + Labels::PLAYER) / 2);
		KT1_CHECK(Labels::Above(size, false) == Labels::OVER);
	}
}

KT1_CASE("HUD-SELECT-NAME-CLEAR", "a commander's name grows with the screen and never covers a build time") {
	KT1_CHECK(Labels::NameSize(1, 1) == 14 && Labels::NameCentre(1, 14) == Labels::OVER);   // 1080 lines: as before
	KT1_CHECK(Labels::NameSize(1, 0.67f) == 14);                                           // never smaller than before
	const float tall = Labels::NameSize(1, 2.67f), y = Labels::NameCentre(1, tall);
	KT1_CHECK(tall > 37 && std::abs(y - tall / 2 - (Labels::OVER - Labels::PLAYER / 2)) < 0.01f);
	const std::vector<Labels::Area> times = {{-50, 75, 50, 135}, {-50, 10, 50, 70}, {200, 10, 300, 70}};
	const float up = Labels::ClearOf(times, 0, y, 90, tall);
	KT1_CHECK(up - tall / 2 > 135);                                      // past the first time it meets, and the one above that
	KT1_CHECK(Labels::ClearOf(times, 125, y, 90, tall) == y);            // beside both: stays
	KT1_CHECK(Labels::ClearOf({}, 0, y, 90, tall) == y);
}

KT1_CASE("HUD-SELECT-GROUP-PANEL", "OR16: the bar reads Shift before the button, as the original (lua.nx2:lua/ui/game/controlgroups.lua:131-142)") {
	KT1_CHECK(BarAction(0, {}) == "recall" && BarAction(0, {false, true}) == "recall");
	KT1_CHECK(BarAction(0, {true, false}) == "add" && BarAction(1, {true, false}) == "add");
	KT1_CHECK(BarAction(0, {true, true}) == "factories" && BarAction(1, {true, true}) == "factories");
	KT1_CHECK(BarAction(1, {}) == "append" && BarAction(1, {false, true}) == "append");
}

KT1_CASE("HUD-SELECT-EXPAND-WALLS", "OR16: Ctrl+Z keeps the selection and adds own units of its kinds, never a wall (faf-re CCommandLuaFunctionRegistrations.cpp:590-627)") {
	const auto kind = [](int u) { return u / 10; };             // 1x: tanks, 2x: walls
	const auto wall = [](int u) { return u / 10 == 2; };
	KT1_CHECK(Expanded({11}, {11, 12, 13, 21, 22, 31}, kind, wall) == Units({11, 12, 13}));
	KT1_CHECK(Expanded({21, 11}, {11, 12, 21, 22}, kind, wall) == Units({21, 11, 12}));   // a selected wall stays, no other joins
	KT1_CHECK(Expanded({}, {11, 12}, kind, wall).empty());
}

KT1_CASE("HUD-SELECT-DS213-PREVIOUS", "DS-000213: a recall and a factory recall keep the previous selection, add and combine do not") {
	KT1_CHECK(KeepsPrevious("recall") && KeepsPrevious("factories") && KeepsPrevious(""));
	KT1_CHECK(!KeepsPrevious("add") && !KeepsPrevious("combine"));
}

KT1_CASE("HUD-SELECT-GROUP-FACTORIES", "a drone station stays with ordinary units on recall, a tier-4 factory stays last on the bar") {
	enum Unit { Tank, Station, Plant, Uplink };
	KT1::Core::HudKit::Def defs[4];
	for (const int u: {Station, Plant, Uplink}) defs[u].immobile = defs[u].factory = true;
	defs[Station].params["spc_drones"] = "2";
	defs[Uplink].params["tier"] = "4";
	const auto kind = [&](int u) { return &defs[u]; };
	const Units mixed{Tank, Plant, Uplink, Station};
	KT1_CHECK(RecallUnits(mixed, "factories", kind) == Units({Plant, Uplink}));
	KT1_CHECK(RecallUnits(mixed, "recall", kind) == Units({Tank, Station}));
	KT1_CHECK(RecallUnits({Plant, Uplink}, "recall", kind) == Units({Plant, Uplink}));
	KT1_CHECK(RecallUnits({Station}, "factories", kind).empty());
	KT1_CHECK(RecallUnits(mixed, "add", kind) == mixed);       // DS-000070: Shift and combine take the factories too
	KT1_CHECK(RecallUnits(mixed, "combine", kind) == mixed);
	KT1_CHECK(RecallUnits({Plant}, "add", kind) == Units({Plant}));
	KT1_CHECK(FaceScore(defs[Station]) > FaceScore(defs[Plant]));
	KT1_CHECK(FaceScore(defs[Tank]) > FaceScore(defs[Uplink]));
}

KT1_CASE("HUD-SELECT-GROUP-STEAL-PROFILE", "group stealing survives a profile round trip and affects both set and append") {
	using KT1::Core::Front::Profile;
	using KT1::Core::Front::Value;
	Profile profile;
	KT1_CHECK(profile.data.At("groupsteal").IsNil());
	for (const bool steal: {true, false}) {
		profile.data.Set("groupsteal", Value(steal));
		const auto loaded = Profile::Read(profile.Write());
		const auto option = loaded.data.At("groupsteal");
		KT1_CHECK(!loaded.keep && option == Value(steal));
		Groups groups;
		groups.Assign(1, {5, 6, 7}, false);
		groups.Assign(2, {5}, option.b);
		groups.Add(2, {6}, option.b);
		const auto alive = [](int) { return true; };
		KT1_CHECK(groups.Members(1, alive) == (steal ? Units{7} : Units{5, 6, 7}));
		KT1_CHECK(groups.Members(2, alive) == Units({5, 6}));
	}
}

KT1_CASE("HUD-SELECT-FACTORY", "only own production with inheritance enabled joins all factory groups") {
	Groups groups;
	groups.Assign(0, {1, 2}, false);
	groups.Assign(5, {1}, false);
	groups.Produced(3, 1, true, false);
	groups.Produced(4, 1, false, true);
	groups.Produced(5, 1, true, true);
	groups.Produced(6, 7, true, true);
	KT1_CHECK(groups.Of(3).empty() && groups.Of(4).empty() && groups.Of(6).empty());
	KT1_CHECK(groups.Of(5) == Units({0, 5}) && groups.Of(1) == groups.Of(5));
}

KT1_CASE("HUD-SELECT-KIND-CARRIED", "DS-000129: Ctrl+click takes carried units of the kind, not unfinished or unselectable ones") {
	KT1_CHECK(KindAcrossMap({true, true, false, 1.0f}) && KindAcrossMap({true, true, true, 1.0f}));
	KT1_CHECK(!KindAcrossMap({true, true, true, 0.5f}) && !KindAcrossMap({true, false, false, 1.0f}));
	KT1_CHECK(!KindAcrossMap({false, true, false, 1.0f}));
}

KT1_CASE("HUD-SELECT-RECALL-TAPS", "the configured window is in milliseconds and a jump consumes the pair") {
	RecallTaps taps;
	KT1_CHECK(!taps.Tap(1, 0.0f, 100));
	KT1_CHECK(!taps.Tap(1, 0.25f, 100));
	KT1_CHECK(taps.Tap(1, 0.75f, 500));
	KT1_CHECK(!taps.Tap(1, 0.8f, 1000));
	KT1_CHECK(!taps.Tap(0, 1.0f, 1000));
	KT1_CHECK(taps.Tap(0, 1.75f, 1000));
}

KT1_CASE("HUD-SELECT-RECALL-PREVIOUS", "DS-000069: going back to the previous selection ends the pair, the next press is a first one") {
	RecallTaps taps;
	KT1_CHECK(!taps.Tap(1, 0.0f, 500));
	taps.Clear();
	KT1_CHECK(!taps.Tap(1, 0.2f, 500));
	KT1_CHECK(taps.Tap(1, 0.4f, 500));
}

KT1_CASE("HUD-SELECT-FACE", "command unit, experimental, tier, factory") {
	KT1::Core::HudKit::Def c, x, t, f;
	c.params["command_unit"] = "1";
	x.ident = Is("T4-LAND-GIANT");
	t.params["tier"] = "3";
	f.factory = true;
	KT1_CHECK(FaceScore(c) > FaceScore(x) && FaceScore(x) > FaceScore(t) && FaceScore(t) > FaceScore(f));
}

KT1_CASE("HUD-SELECT-GRID", "selection strip tiles order by class bucket, then lowest tech, then size; counts only above one") {
	namespace G = KT1::Core::HudSelect::Grid;
	G::Kind land{true}, air{}, wall{}, eng{true};
	air.air = true; wall.structure = true; eng.construction = true;
	G::Kind factory = wall; factory.construction = true;
	KT1_CHECK(G::BucketOf({}) == G::OTHER && G::BucketOf(land) == G::LAND && G::BucketOf(air) == G::AIR);
	KT1_CHECK(G::BucketOf(wall) == G::STRUCTURE && G::BucketOf(eng) == G::CONSTRUCTION && G::BucketOf(factory) == G::CONSTRUCTION);
	KT1_CHECK(G::Order(G::LAND, 3, 1, 9, 0) < G::Order(G::AIR, 1, 9, 1, 0));
	KT1_CHECK(G::Order(G::LAND, 1, 1, 9, 0) < G::Order(G::LAND, 2, 9, 1, 0));
	KT1_CHECK(G::Order(G::LAND, 1, 5, 9, 0) < G::Order(G::LAND, 1, 2, 1, 0));
	KT1_CHECK(G::Order(G::LAND, 1, 2, 4, 0) < G::Order(G::LAND, 1, 2, 4, 1));
	KT1_CHECK(G::Order(G::CONSTRUCTION, 4, 1, 1, 0) < G::Order(G::LOW_FUEL, 1, 1, 1, 0));
	KT1_CHECK(!G::ShowCount(0) && !G::ShowCount(1) && G::ShowCount(2));
}

KT1_CASE("HUD-SELECT-START-CAMERA", "audit-match-start: the camera goes to the commander once, one second into the match") {
	KT1_CHECK(!StartCameraDue(1, 30.0f, false) && !StartCameraDue(29, 30.0f, false));
	KT1_CHECK(StartCameraDue(30, 30.0f, false) && StartCameraDue(45, 30.0f, false));
	KT1_CHECK(!StartCameraDue(30, 30.0f, true) && !StartCameraDue(900, 30.0f, true));
}

KT1_CASE("HUDSELECT-UNBUILT-LOW", "OR6a: an unfinished Fatboy, Atlantis or Tempest ranks behind the engineers building it") {
	BandRanks ranks;
	KT1::Core::HudKit::Def carrier;
	carrier.params["eco_code"] = "T4-NAV-MEGA-A"; carrier.ident = Is("T4-NAV-GIANT");
	KT1_CHECK_EQ(ranks.Rank(carrier, 0.5f), 6);
	KT1_CHECK_EQ(ranks.Rank(carrier, 1.0f), ranks.Rank(carrier));
}

KT1_CASE("HUD-SELECT-COMMANDER-LOOK", "OR13: only the unbound _cg commander actions look on a second press within one second (lua.nx2:lua/keymap/misckeyactions.lua:187-203)") {
	KT1_CHECK(COMMANDER_LOOK == 1.0f);
	KT1_CHECK(CommanderLooks(true, 0.2f) && CommanderLooks(true, 0.9f) && CommanderLooks(true, 1.0f));
	KT1_CHECK(!CommanderLooks(true, 1.2f) && !CommanderLooks(false, 0.2f) && !CommanderLooks(true, -1.0f));
}
