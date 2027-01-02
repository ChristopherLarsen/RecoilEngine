/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudQuick/Actions.h"
#include "Game/KT1/Core/HudQuick/Strip.h"
#include "Game/KT1/Core/Input/Pick.h"
#include "Game/KT1/Core/Input/CatExpr.h"
#include "Game/KT1/Test/TestIdent.h"
#include <array>

using KT1::Test::Is;
using KT1::Test::Race;

using namespace KT1::Core::HudQuick;

KT1_CASE("HUD-QUICK-COMMANDER-BUTTON", "Bulkhead shows one button with the next commander's state") {
	KT1_CHECK(CommanderButton(0, false).empty());
	const auto one = CommanderButton(1, true);
	KT1_CHECK(one.find("qb-cmd") != std::string::npos && one.find("busy") == std::string::npos && one.find("qcount") == std::string::npos);
	const auto many = CommanderButton(3, false);
	KT1_CHECK(many.find("qbtn busy many") != std::string::npos && many.find("qcount\">3<") != std::string::npos);
	KT1_CHECK(CommanderButton(3, true) != many);
	KT1_CHECK(Button(KINDS_ONE.back(), {}, false, {}, {}, false, true).find("qbtn fly") != std::string::npos);
}

KT1_CASE("HUD-QUICK-COMMANDER-STEP", "Bulkhead's next commander survives pointer exit, commander death and wrap") {
	ClickState clicks;
	const auto take = [&](std::vector<int> ids, int expected) {
		KT1_CHECK(clicks.NextFocus(ids) == expected);
		const auto action = clicks.Take(ids, Button::Left, false, false, false, 1.0f, 0.35f);
		KT1_CHECK(action && action->focus == expected && !action->all && action->zoom);
		clicks.Leave();
	};
	take({0, 4, 8}, 0);
	take({0, 8}, 8);
	take({0, 4}, 0);
	take({0, 4}, 4);
}

KT1_CASE("HUD-QUICK-CLASS-KEYS", "role selection separates air and factory classes and recognises roster variants") {
	namespace I = KT1::Core::Input;
	I::PickFacts p;
	p.kind.layer = I::Layer::Air;
	p.is = Is("T2-AIR-FIGHTBOMB");
	KT1_CHECK(I::Picked(I::Pick::SurfaceBombers, p));
	p.is = Is("T2-AIR-TORP");
	KT1_CHECK(I::Picked(I::Pick::AirBombers, p) && !I::Picked(I::Pick::SurfaceBombers, p));
	p.is = Is("T2-AIR-DRONE", Race::Human, 2);
	KT1_CHECK(I::Matches(I::ParseCatExpr("AIR STATIONASSISTPOD"), p));
	p.kind.layer = I::Layer::Land;
	p.is = Is("T3-LAND-TANK", Race::Hadean);
	KT1_CHECK(I::Picked(I::Pick::Direct, p));
	p.is = Is("T2-LAND-AMPH", Race::Arachnid);
	KT1_CHECK(I::Matches(I::ParseCatExpr("+excludeengineers LAND OVERLAYDIRECTFIRE"), p));
	p.factory = true;
	p.is = Is("T4-LAND-GIANT");
	KT1_CHECK(I::Picked(I::Pick::MobileFactories, p));
	p.kind.immobile = true;
	p.is = Is("T2-BLD-FAC-NAV");
	KT1_CHECK(!I::Picked(I::Pick::MobileFactories, p) && I::Matches(I::ParseCatExpr("NAVAL FACTORY"), p));
	p.kind.tier = 2;
	p.is = Is("T2-BLD-ENGSTN", Race::Arachnid, 2);
	KT1_CHECK(I::Picked(I::Pick::T2Stations, p));
}

KT1_CASE("HUD-CATEGORY-SLOTS", "eight custom keys resolve to independent profiles and blank slots are inert") {
	namespace I = KT1::Core::Input;
	KT1_CHECK(I::CategoryKey("catselect_1") == "catexpr1" && I::CategoryKey("catselect_8") == "catexpr8");
	KT1_CHECK(I::CategoryKey("catselect_9").empty() && I::CategoryKey("catselect_11").empty());
	KT1_CHECK(!I::ParseCatExpr("").valid && !I::ParseCatExpr("  +add ").valid);
	KT1_CHECK(I::ParseCatExpr("AIR MOBILE +idle -TRANSPORTATION").valid);
	const auto nearest = I::ParseCatExpr("ENGINEER +idle +nearest +zoom");
	KT1_CHECK(nearest.valid && nearest.idle && nearest.nearest && nearest.zoom);
	KT1_CHECK(I::NearestCategory({}, 0, 0).empty());
	const I::Members candidates{{7, 1, 0, {}}, {2, 3, 0, {}}};
	KT1_CHECK(I::NearestCategory(candidates, 0, 0) == I::Units{7});
	KT1_CHECK(I::NearestCategory(candidates, 2, 0) == I::Units{2});
	KT1_CHECK(I::ParseCatExpr("+idle").valid && !I::ParseCatExpr("AIR +UNKNOWN").valid);
}

KT1_CASE("HUD-QUICK-ROSTER", "02-017: category expressions and quick picks read the shipped roster") {
	namespace I = KT1::Core::Input;
	Def d;
	d.immobile = true;
	d.params = {{"eco_code", "T1-MEX-A"}, {"eco_needs_point", "1"}}; d.ident = Is("T1-BLD-MEX");
	auto p = I::DefinitionPicks(d, {});
	KT1_CHECK(I::Matches(I::ParseCatExpr("STRUCTURE MASSEXTRACTION"), p));
	KT1_CHECK(I::Picked(I::Pick::IdleExtractors, p));
	p.upgrading = true;
	KT1_CHECK(!I::Picked(I::Pick::IdleExtractors, p) && I::Picked(I::Pick::UpgradingExtractors, p));
	d.factory = true;
	d.params = {{"eco_code", "T4-FAC-AIR-A"}}; d.ident = Is("T4-BLD-FAC-AIR");
	p = I::DefinitionPicks(d, {});
	KT1_CHECK(I::Matches(I::ParseCatExpr("STRUCTURE FACTORY AIR EXPERIMENTAL"), p));
	KT1_CHECK(!I::Matches(I::ParseCatExpr("LAND FACTORY"), p));
	d.factory = d.immobile = false;
	d.canFly = true;
	d.params = {{"eco_code", "T2-AIR-FB-A"}}; d.ident = Is("T2-AIR-FIGHTBOMB");
	p = I::DefinitionPicks(d, {});
	KT1_CHECK(I::Picked(I::Pick::AirBombers, p) && I::Matches(I::ParseCatExpr("AIR BOMBER"), p));
	d.canFly = false;
	d.params = {{"eco_code", "T3-NAV-SONAR-A"}, {"icon_outline", "ship"}, {"int_sonar", "60"}}; d.ident = Is("T3-NAV-SONAR");
	p = I::DefinitionPicks(d, {});
	KT1_CHECK(I::Picked(I::Pick::NavalSonar, p) && !I::Matches(I::ParseCatExpr("NAVAL -MOBILESONAR"), p));
	d.transportCapacity = 255;
	d.params = {{"eco_code", "T3-NAV-CARR-X"}, {"icon_outline", "carrier"}, {"int_sonar", "30"}, {"spc_carry_storage_slots", "48"}}; d.ident = Is("T3-NAV-CARR", Race::Arachnid);
	p = I::DefinitionPicks(d, {});
	KT1_CHECK(I::Picked(I::Pick::NavalNoSonar, p) && I::Matches(I::ParseCatExpr("NAVAL -MOBILESONAR -TRANSPORTATION"), p));
}

KT1_CASE("DS-000262", "a fighting unit that builds or repairs is picked with the army; engineers, drones and support commanders are not") {
	namespace I = KT1::Core::Input;
	const auto facts = [](const KT1::Core::Ident::Unit& is, const char* outline = "", bool flies = false) {
		Def d;
		d.builder = d.canMove = true;
		d.canFly = flies;
		d.params = {{"icon_outline", outline}};
		d.ident = is;
		return I::DefinitionPicks(d, {true});
	};
	for (auto& is: {Is("T1-LAND-TANK", Race::Arachnid), Is("T3-LAND-ASSAULT", Race::Grey), Is("T4-LAND-GIANT", Race::Arachnid, 3)}) {
		const auto u = facts(is);
		KT1_CHECK(I::Picked(I::Pick::Land, u) && !I::Picked(I::Pick::Engineers, u));
		KT1_CHECK(!I::Matches(I::ParseCatExpr("ENGINEER"), u));
	}
	KT1_CHECK(I::Picked(I::Pick::ExpLand, facts(Is("T4-LAND-GIANT", Race::Arachnid, 3))) && I::Picked(I::Pick::Direct, facts(Is("T1-LAND-TANK", Race::Arachnid))));
	KT1_CHECK(I::Picked(I::Pick::Battleships, facts(Is("T3-NAV-BATT", Race::Hadean), "ship")));
	for (auto& is: {Is("T3-NAV-MSLSUB"), Is("T3-NAV-MSLSUB", Race::Arachnid), Is("T3-NAV-MSLSUB", Race::Grey)}) {
		const auto u = facts(is, "sub");
		KT1_CHECK(I::Picked(I::Pick::Subs, u) && I::Picked(I::Pick::Naval, u) && !I::Picked(I::Pick::Engineers, u));
	}
	for (auto& is: {Is("T1-LAND-ENG"), Is("T2-LAND-ENG-COMBAT"), Is("T3-LAND-DEPUTY", Race::Arachnid), KT1::Core::Ident::Unit{}}) {
		const auto u = facts(is);
		KT1_CHECK(I::Picked(I::Pick::Engineers, u) && !I::Picked(I::Pick::Land, u));
	}
	KT1_CHECK(facts(Is("T2-LAND-ENG-COMBAT")).kind.field);
	KT1_CHECK(I::Picked(I::Pick::Engineers, facts(Is("T3-AIR-DRONE"), "", true)));
	Def commander;
	commander.builder = commander.canMove = true;
	commander.params = {{"command_unit", "1"}};
	const auto chief = I::DefinitionPicks(commander, {true});   // lua.nx2 keyactions.lua:242: the commander among the engineers on screen
	KT1_CHECK(I::Picked(I::Pick::Engineers, chief) && !I::Picked(I::Pick::Land, chief) && !I::Picked(I::Pick::IdleEngineers, chief));
}

KT1_CASE("HUD-QUICK-CREATION", "cycle past removed entries and put a reused ID after older survivors") {
	CreationOrder order;
	for (const int u: {12, 8, 3}) order.Observe(u);
	const int after = order.Rank(8);
	order.Forget(8);
	order.Observe(8);
	order.Observe(3);
	KT1_CHECK(order.Rank(12) < after && after < order.Rank(3) && order.Rank(3) < order.Rank(8));
	Cursor next, wrap;
	for (const int u: {12, 3, 8}) {
		next.Consider(u, order.Rank(u), after);
		wrap.Consider(u, order.Rank(u), order.Rank(8));
	}
	KT1_CHECK(next.Next() == 3 && wrap.Next() == 12);
}

KT1_CASE("HUD-QUICK-PRODUCERS", "mobile production appears with factories, and the orbital uplink never counts as idle") {
	namespace I = KT1::Core::Input;
	Def uplink;
	uplink.name = "t4_fac_air_a";
	uplink.factory = true;
	uplink.params["kt1_orbitbase_child"] = "orbiter";
	KT1_CHECK(uplink.ProductionFactory() && Excluded(uplink));
	Def walker;
	walker.builder = walker.canMove = true;
	walker.speed = 1.0f;
	walker.options = 2;
	KT1_CHECK(Builder(walker) && !walker.ProductionFactory());
	for (const char* enabled: {"1", "true"}) {
		walker.params["spc_unit_builder"] = enabled;
		KT1_CHECK(!Builder(walker) && walker.ProductionFactory() && !Excluded(walker));
		I::PickFacts facts;
		facts.kind = I::KindOf(walker, {true});
		facts.factory = walker.ProductionFactory();
		facts.idle = true;
		KT1_CHECK(I::Picked(I::Pick::Factories, facts) && !I::Picked(I::Pick::IdleEngineers, facts));
	}
	KT1_CHECK(FlyEntries("fac_land", 4).back().key == "land4");
	KT1_CHECK(FlyEntries("builders", 4).back().key == "t4");
}

KT1_CASE("HUD-QUICK-SPECIAL-BUILDERS", "field engineers and support commanders get separate rows and win tier ties") {
	Def field, support;
	field.params["eco_code"] = "T2-ENG-B-A"; field.ident = Is("T2-LAND-ENG-COMBAT");
	support.builder = true;
	support.speed = 1.0f;
	support.params["tier"] = "3";
	support.params["icon_cmd"] = "support";
	KT1_CHECK(Builder(support) && SpecialBuilder(support) == "support");
	KT1_CHECK(SpecialBuilder(field) == "field");
	KT1_CHECK(BuilderPriority(field) > 2 && BuilderPriority(field) < 3 && BuilderPriority(support) > 3);
	const auto rows = FlyEntries("builders", 3, true, true);
	KT1_CHECK(rows.size() == 5 && rows[3].key == "field" && rows[4].key == "support");
}

KT1_CASE("HUD-QUICK-COMMANDER-SHIELD", "the commander bar tracks a granted shield including its down state") {
	Def commander;
	commander.params["shd_by_upgrade"] = "1";
	commander.params["shd_max_health"] = "400";
	KT1_CHECK(ShieldBar(commander, false, 200.0f, false).empty());
	KT1_CHECK(ShieldBar(commander, true, std::nullopt, false).empty());
	KT1_CHECK(ShieldBar(commander, true, 200.0f, true).find("width: 50%") != std::string::npos);
	KT1_CHECK(ShieldBar(commander, true, 200.0f, false).find("width: 0%") != std::string::npos);
}

KT1_CASE("HUD-QUICK-ROW", "independent flyout cursors cycle, jump and recognise one double click at a time") {
	ClickState a, b;
	const std::vector<int> units{0, 4};
	const auto first = a.Take(units, Button::Left, true, false, false, 1.0f, 0.35f);
	const auto second = a.Take(units, Button::Left, true, false, false, 1.1f, 0.35f);
	const auto third = a.Take(units, Button::Left, true, false, false, 1.2f, 0.35f);
	const auto right = b.Take(units, Button::Right, true, false, false, 1.2f, 0.35f);
	KT1_CHECK(first && first->focus == 0 && !first->all && !first->zoom);
	KT1_CHECK(second && second->focus == 4 && second->all);
	KT1_CHECK(third && third->focus == 0 && !third->all);
	KT1_CHECK(right && right->focus == 0 && right->zoom && !right->all);
}

KT1_CASE("HUD-QUICK-GESTURES", "the published and alternate profiles retain separate wrap and gesture policies") {
	const std::array units{11, 31, 48};
	Cursor next, wrap;
	for (const auto unit: units) {
		next.Consider(unit, unit, 11);
		wrap.Consider(unit, unit, 48);
	}
	KT1_CHECK(next.First() && *next.First() == 11 && next.Next() == 31 && wrap.Next() == 11);
	const auto right = Click(next, Button::Right, true, true, false, false);
	KT1_CHECK(right && right->focus == 31 && right->all && right->zoom && right->advance && !right->screen);
	KT1_CHECK(!Click(next, Button::Middle, true, false, false, false));
	const auto middle = Click(next, Button::Middle, true, false, false, true);
	KT1_CHECK(middle && middle->screen && middle->all && !middle->zoom && middle->advance);
	const auto ours = Click(next, Button::Left, false, false, true, false);
	KT1_CHECK(ours && ours->focus == 11 && ours->all && ours->zoom && !ours->advance);
}

KT1_CASE("HUD-QUICK-RANK", "equal ranks retain earlier candidates and normal factory tiers take priority") {
	RankedChoice choice;
	choice.Consider(10, FacePriority(4, "land", true, true));
	choice.Consider(11, FacePriority(1, "air", false, true));
	choice.Consider(12, FacePriority(1, "land", false, true));
	choice.Consider(13, FacePriority(1, "land", false, true));
	KT1_CHECK(choice.best && *choice.best == 12);
	RankedChoice nearest;
	nearest.Consider(5, -40.0f);
	nearest.Consider(8, -24.0f);
	nearest.Consider(3, -24.0f);
	KT1_CHECK(nearest.best && *nearest.best == 8);
}

KT1_CASE("HUD-QUICK-FACTORY-CYCLE", "OR6c: idle factories go by tier from 3 to 1, within a tier land, air, naval; another selection starts anew") {
	KT1_CHECK(FactoryTurn(3, "land") < FactoryTurn(3, "air") && FactoryTurn(3, "air") < FactoryTurn(3, "naval"));   // PARITY:misckeyactions.lua:269-317
	KT1_CHECK(FactoryTurn(3, "naval") < FactoryTurn(2, "land") && FactoryTurn(2, "naval") < FactoryTurn(1, "land"));
	KT1_CHECK(FactoryTurn(1, "naval") < FactoryTurn(4, "land"));
	const std::vector<int> list = {30, 20, 10};
	KT1_CHECK(NextFactory(list, {}, 0) == 0 && NextFactory(list, {30}, 0) == 1 && NextFactory(list, {20}, 1) == 2);
	KT1_CHECK(NextFactory(list, {10}, 2) == 0 && NextFactory(list, {20, 5}, 1) == 0 && NextFactory(list, {5}, 1) == 0);
	KT1_CHECK(NextFactory({30}, {20}, 1) == 0);         // the list got shorter
}

KT1_CASE("HUD-QUICK-PLACEMENT", "an occupied band cannot move the fixed pin up and can shed lower buttons") {
	const auto open = Place(720.0f, 1.0f, 0.0f, 720.0f, 5);
	const auto occupied = Place(720.0f, 1.0f, 320.0f, 470.0f, 5);
	KT1_CHECK(open.top == 238.0f && open.fit == 9.0f);
	KT1_CHECK(occupied.top == 328.0f && occupied.fit == 2.0f);
	const auto moved = FreeBand(720, 1, 720, 5, {{430, 720}, {0, 82}, {385, 520}});
	KT1_CHECK(moved.top >= 90 && moved.top + 52 <= 377 && moved.fit >= 1);
	const auto high = FreeBand(720, 1, 720, 5, {{150, 720}});
	KT1_CHECK(high.top == 90 && high.fit == 1);
	KT1_CHECK(FreeBand(720, 1, 720, 5, {{0, 400}, {420, 720}}).fit == 0);
	KT1_CHECK(FreeBand(1440, 2, 1440, 5, {{0, 640}, {940, 1440}}).fit == 2);
}

KT1_CASE("HUD-QUICK-STRIP", "the kinds, a unit's domain and tier, the flyout and the badge") {
	Def nav;
	nav.factory = true;
	KT1_CHECK(Relevant(nav));
	Def station = nav;
	station.builder = true;
	station.params["spc_drones"] = "2";
	KT1_CHECK(!station.ProductionFactory() && !Relevant(station));
	nav.params["eco_code"] = "T2-FAC-NAV-A"; nav.ident = Is("T2-BLD-FAC-NAV");
	KT1_CHECK(Domain(nav, nullptr) == "naval" && Tier(nav) == 2.0f);
	Def land, ship;
	ship.params["eco_mode"] = "submarine";
	KT1_CHECK(Domain(land, nullptr) == "land" && Domain(land, &ship) == "naval");
	ship.canFly = true;
	KT1_CHECK(Domain(land, &ship) == "air");
	land.params["tier"] = "S";
	land.ident = Is("T3-LAND-TANK");
	KT1_CHECK(Tier(land) == 3.0f);            // a tier that is no number falls to the code
	Def gate;
	gate.ident = Is("T3-BLD-GATE");
	KT1_CHECK(Excluded(gate) && !Excluded(land));
	KT1_CHECK(FlyEntries("builders").size() == 3 && FlyEntries("factories").size() == 9);
	const auto air = FlyEntries("fac_air");
	KT1_CHECK(air.size() == 3 && air[1].key == "air2" && air[1].label == "Air 2");
	KT1_CHECK(Count(99) == "99" && Count(100) == "99+");
	KT1_CHECK(KindTip(KINDS_ONE[1], 4, false).title == "Idle engineers: 4");
	KT1_CHECK(HealthBar(0.299f, false).find("critical") != std::string::npos);
}

KT1_CASE("HUD-QUICK-IDLE-FOCUS", "OR13: the nearest-idle key selects, then moves the camera, then frames, in turn; another selection starts again (faf-re sim/IdleUnitSelector.cpp:129-173)") {
	using Look = IdleFocus::Look;
	IdleFocus f;
	KT1_CHECK(f.Press(7) == Look::None);
	f.Selected({7});
	KT1_CHECK(f.Press(7) == Look::Move && f.Press(7) == Look::Frame && f.Press(7) == Look::Move);
	f.Selected({9});
	KT1_CHECK(f.Press(7) == Look::None);
	f.Selected({7});
	KT1_CHECK(f.Press(8) == Look::Move);             // another engineer is nearest: the camera goes there at once
	f.Selected({8});
	KT1_CHECK(f.Press(8) == Look::None);
	f.Selected({8, 9});
	KT1_CHECK(f.Press(8) == Look::None);
	const auto box = FrameOf(1000.0f, 2000.0f, 0.0f, 0.0f);
	KT1_CHECK(box.x0 == 1000.0f && box.z1 == 2000.0f);   // the engine's camera adds its own margin
}
KT1_CASE("HUD-QUICK-FRAME", "OR13: an idle key frames the unit's box widened by cam_EntityBoxExpand, 20 map units each side (faf-re render/camera/CameraImpl.cpp:2560-2627)") {
	KT1_CHECK(FRAME_EXPAND == 160.0f);
	const auto box = FrameOf(1000.0f, 2000.0f);
	KT1_CHECK(box.x0 == 840.0f && box.x1 == 1160.0f && box.z0 == 1840.0f && box.z1 == 2160.0f);
	const auto big = FrameOf(0.0f, 0.0f, 40.0f);
	KT1_CHECK(big.x1 == 200.0f && big.z0 == -200.0f && FrameOf(0.0f, 0.0f, -5.0f).x1 == 160.0f);
}
