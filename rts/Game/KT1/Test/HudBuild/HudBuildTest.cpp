/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudBuild/DevMode.h"
#include "Game/KT1/Core/HudBuild/Menu.h"

using namespace KT1::Core::HudBuild;
namespace HK = KT1::Core::HudKit;

KT1_CASE("HUD-BUILD-PICK", "the first usable type and its highest tier, kept choices, the commander's start tier and the pages") {
	Usable u{};
	KT1_CHECK(!Pick(u, {}, {}).type);
	u[BUILD][0] = 4;
	u[BUILD][1] = 16;
	u[UPGRADES][0] = 1;
	auto c = Pick(u, {}, {});
	KT1_CHECK(c.type == BUILD && c.tier == 1);
	c = Pick(u, UPGRADES, 2);
	KT1_CHECK(c.type == UPGRADES && c.tier == 0);
	KT1_CHECK(!StartTier(u, BUILD, false, 0) && StartTier(u, BUILD, true, 1) == 1 && StartTier(u, BUILD, true, 2) == 0);
	KT1_CHECK(Largest(u) == 16 && PAGE_SIZE == 20 && TierCount(u, BUILD) == 2);
	u[BUILD][SUPER] = 2;
	u[BUILD][TEMPLATES] = 1;
	u[SELECTION][0] = 1;
	KT1_CHECK(Pick(u, {}, {}).tier == 1 && Pick(u, BUILD, SUPER).tier == SUPER);
	KT1_CHECK(Pick(u, BUILD, TEMPLATES).tier == TEMPLATES);
	KT1_CHECK(Pick(u, SELECTION, {}).type == SELECTION);
	u[BUILD] = {};
	KT1_CHECK(Pick(u, {}, {}).type == SELECTION);
	KT1_CHECK(MenuTab(4.0f) == SUPER);
	KT1_CHECK(Shortcut(1, true) == "A" && Shortcut(2, true) == "C" && Shortcut(20, true) == "U");
	KT1_CHECK(Shortcut(1, false) == "Q" && Shortcut(11, false).empty());
	const auto p = Page(31, 15, 9);
	KT1_CHECK(p.page == 3 && p.pages == 3 && p.first == 31 && p.last == 31);
	KT1_CHECK(Original('3')->tier == 3 && Original('b')->off && Original('a')->item == 1 && Original('c')->item == 2 && !Original('7'));
}
KT1_CASE("HUD-BUILD-QUEUE", "adding behind a run, moving a run and the drag's order") {
	const std::vector<Run> runs{{1, 3}, {2, 2}, {3, 1}};
	const auto add = Add(runs, 1, 5);
	KT1_CHECK(add.drop.at(2) == 2 && add.drop.at(3) == 1 && add.requeue == std::vector<int>({1, 1, 1, 1, 1, 2, 2, 3}));
	const auto move = Reorder(runs, 3, 2);
	KT1_CHECK(move && !move->drop.contains(1) && move->requeue == std::vector<int>({3, 2, 2}));
	KT1_CHECK(!Reorder(runs, 2, 2) && !Reorder(runs, 4, 1));
	KT1_CHECK(DragOrder(3, 1, 3) == std::vector<int>({2, 3, 1}));
	KT1_CHECK(Decrease(false, false) == 1 && Decrease(true, false) == 5 && Decrease(true, true) == 10);
	KT1_CHECK(Decrease(false, true, 4) == 4 && Decrease(true, true, 4) == 10 && Decrease(false, false, 4) == 1);   // BLD-007 v5 fixture step
	KT1_CHECK(StepOf("4") == 4 && StepOf("") == 5 && StepOf("0") == 5 && StepOf("10") == 5 && StepOf("x") == 5 && StepOf("-3") == 5);
}
KT1_CASE("HUD-BUILD-QUEUE-TAGS", "a cell targets its own tail, a build icon only the last matching run") {
	std::vector<TaggedRun> runs;
	AppendBuild(runs, 5, 10);   // WAIT
	AppendBuild(runs, -1, 11);
	AppendBuild(runs, -1, 12);
	AppendBuild(runs, -2, 13);
	AppendBuild(runs, -1, 14);
	KT1_CHECK(runs.size() == 3);
	KT1_CHECK(ClearTags(runs) == std::vector<float>({14, 13, 12, 11}));
	KT1_CHECK(RemoveTags(runs, 1, 1) == std::vector<float>({12}));
	const int step = Decrease(false, true, 4);
	KT1_CHECK(RemoveTags(runs, 1, step) == std::vector<float>({12, 11}));
	KT1_CHECK(RemoveTags(runs, LastRun(runs, 1), step) == std::vector<float>({14}));
	KT1_CHECK(RemoveTags(runs, LastRun(runs, 2), step) == std::vector<float>({13}));
	KT1_CHECK(RemoveTags(runs, LastRun(runs, 3), step).empty() && RemoveTags(runs, 4, step).empty());
	// REQ BLD-007 v5 R9: deleting a separator makes the two runs one, even across a voided order.
	runs.clear();
	AppendBuild(runs, -1, 11);
	AppendBuild(runs, -1, 12);
	AppendBuild(runs, 0, 0);
	AppendBuild(runs, -1, 14);
	KT1_CHECK(runs.size() == 1 && RemoveTags(runs, 1, 2) == std::vector<float>({14, 12}));
}
KT1_CASE("HUD-BUILD-QUEUE-STALE", "a drag or click cannot edit the replacement for a row that has changed") {
	std::vector<TaggedRun> runs{{4, {10}}, {5, {11, 12}}, {4, {13}}};
	const auto first = QueueCell::Production(17, 1, runs[0]);
	const auto second = QueueCell::Production(17, 2, runs[1]);
	const auto last = QueueCell::Production(17, 3, runs[2]);
	KT1_CHECK(first.unit == 17 && first.Matches(runs) && second.Matches(runs) && last.Matches(runs));
	AppendBuild(runs, 5, 14); // temporary WAIT is not a change of build order
	KT1_CHECK(first.Matches(runs) && last.Matches(runs));
	AppendBuild(runs, -4, 15);
	KT1_CHECK(!last.Matches(runs));
	runs[1].tags = {12, 16};
	KT1_CHECK(!second.Matches(runs));
	runs.erase(runs.begin(), runs.begin() + 2);
	runs.front().tags.pop_back();
	KT1_CHECK(!first.Matches(runs) && !second.Matches(runs) && !last.Matches(runs));
}
KT1_CASE("HUD-BUILD-QUEUE-MOVE", "BLD-007 A, B, C and H preserve the active job, counts and merged neighbours") {
	const std::vector<Run> runs{{4, 1}, {1, 3}, {2, 2}, {3, 1}};
	const auto earlier = Reorder(runs, 4, 2);
	KT1_CHECK(earlier && !earlier->drop.contains(4) && earlier->requeue == std::vector<int>({3, 1, 1, 1, 2, 2}));
	const auto later = Reorder(runs, 2, 4);
	KT1_CHECK(later && !later->drop.contains(4) && later->requeue == std::vector<int>({2, 2, 3, 1, 1, 1}));
	const auto click = Add(runs, 2, Decrease(false, true, 4));
	KT1_CHECK(!click.drop.contains(1) && click.requeue == std::vector<int>({1, 1, 1, 1, 2, 2, 3}));
	const auto merged = Reorder({{4, 1}, {1, 5}, {2, 1}}, 2, 3);
	KT1_CHECK(merged && merged->drop.at(1) == 5 && merged->requeue == std::vector<int>({2, 1, 1, 1, 1, 1}));
}
KT1_CASE("HUD-BUILD-CONTROLS", "production buttons ignore extra mouse buttons and mixed selection pause excludes ordinary units") {
	KT1_CHECK(QueueButton(0) && QueueButton(1) && !QueueButton(2) && !QueueButton(-1));
	HK::Def engineer, factory, commander, soldier;
	engineer.builder = true;
	factory.factory = true;
	commander.params["command_unit"] = "1";
	KT1_CHECK(Pausable(engineer) && Pausable(factory) && Pausable(commander) && !Pausable(soldier));
}
KT1_CASE("HUD-BUILD-UPGRADES", "chains, prerequisites, the confirmation and the skipped steps") {
	KT1_CHECK(SlotRemoval(39251) && SlotRemoval(39252) && SlotRemoval(39253));
	KT1_CHECK(!SlotRemoval(39201) && !SlotRemoval(39250) && !SlotRemoval(39254) && !SlotRemoval(39260));
	Upgrades u;
	u.all = {{"Arm", "left", ""}, {"Big arm", "left", "Arm"}, {"Gun", "left", ""}};
	KT1_CHECK(u.Chain("Big arm") == std::vector<std::string>({"Arm", "Big arm"}));
	KT1_CHECK(u.NeedsConfirm("Gun", "Arm") && !u.NeedsConfirm("Arm", "Big arm") && !u.NeedsConfirm("", "Arm"));
	KT1_CHECK(u.Steps("Big arm", "Arm", {}) == std::vector<std::string>({"Big arm"}));
	KT1_CHECK(u.Listed("left") == std::vector<std::string>({"Arm", "Big arm", "Gun"}));
	KT1_CHECK(u.Offered("Big arm", {"Arm", "Big arm"}));
	KT1_CHECK(!u.Offered("Big arm", {"Big arm"}) && !u.Offered("Big arm", {"Arm"}));
	KT1_CHECK(u.Conflict("Gun", {"Arm"}) && u.Conflict("Arm", {"Arm"}));
	KT1_CHECK(!u.Conflict("Big arm", {"Arm"}));
	u.all.push_back({"Radar", "back", ""});
	KT1_CHECK(!u.Conflict("Radar", {"Arm"}));
}
KT1_CASE("HUD-STRIP-TECH", "the selection panel's tech rank: tiers 1-4 from tier, eco_tier or techlevel; none last") {
	HK::Def a, b, c, d;
	a.params = {{"tier", "3"}};
	b.params = {{"eco_tier", "1"}};
	c.params = {{"techlevel", "4"}};
	KT1_CHECK(TechRank(a) == 3 && TechRank(b) == 1 && TechRank(c) == 4 && TechRank(d) == 5);
}
KT1_CASE("HUD-BUILD-CARD", "the class line, the card's numbers and its modes") {
	HK::Def d;
	d.title = "Tank <x>";
	d.params = {{"eco_code", "T2-LAND-ARTY-X"}, {"tier", "2"}, {"int_omni", "30"}};
	d.metalCost = 250;
	d.energyCost = 1000;
	d.buildTime = 100;
	d.health = 99.5f;
	d.sight = 160;
	d.speed = 16;
	KT1_CHECK(HK::ClassLine(d) == "T2 \xC2\xB7 Land \xC2\xB7 Artillery \xC2\xB7 Arachnid" && MenuTier(d) == 1);
	CardContext c;
	c.builder = true;
	c.buildSpeed = 10;
	c.key = "q";
	const auto rml = Card(d, c);
	KT1_CHECK(rml.find("Tank &lt;x&gt;  (T2)  [Q]") != std::string::npos);
	KT1_CHECK(rml.find("Material 250 (25.0/s) \xC2\xB7 Power 1000 (100/s)") != std::string::npos && rml.find("Build time 0:10") != std::string::npos);
	KT1_CHECK(rml.find("Health 99.5") != std::string::npos && rml.find("speed 2.0") != std::string::npos);
	KT1_CHECK(rml.find("Omni: 30") != std::string::npos && rml.find("Vision: 20") != std::string::npos && rml.find("Underwater Vision: 20") != std::string::npos);
	c.mode = "limited";
	KT1_CHECK(Card(d, c).find("Vision") == std::string::npos);
	c.mode = "off";
	KT1_CHECK(Card(d, c).empty());
}
KT1_CASE("HUD-BUILD-DEVMODE", "Dev Mode's faction of a definition, from its code or a command unit's name, and what the tray lists") {
	namespace D = KT1::Core::DevMode;
	const auto def = [](const char* name, std::map<std::string, std::string> params) {
		HK::Def d;
		d.name = name;
		d.params = std::move(params);
		return d;
	};
	KT1_CHECK(D::FactionOf(def("u1", {{"eco_code", "T1-LAND-TANK-X"}})) == 'x' && D::FactionOf(def("u1", {{"eco_code", "T1-ENG-Z"}})) == 'z');
	KT1_CHECK(D::FactionOf(def("u1", {{"eco_code", "T1-ENG-A"}, {"test_only", "1"}})) == 0 && D::FactionOf(def("T1-ENG-A", {{"eco_code", "T1-ENG-A"}})) == 0);
	KT1_CHECK(D::FactionOf(def("arachnid_command", {})) == 'x' && D::FactionOf(def("hum_command", {})) == 'a' && D::FactionOf(def("hum", {})) == 0 && D::FactionOf(def("h1_x", {})) == 0);
	KT1_CHECK(D::Allowed(def("probe", {}), 0) && D::Allowed(def("y_cmd", {}), 'y') && !D::Allowed(def("y_cmd", {}), 'a') && !D::Allowed(def("y_cmd", {}), 0));
	KT1_CHECK(D::TagOf('y').text == "GRY" && D::TagOf(0).text.empty());
}
