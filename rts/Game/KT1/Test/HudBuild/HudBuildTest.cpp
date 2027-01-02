/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudBuild/DevMode.h"
#include "Game/KT1/Core/MatchGuard/Guard.h"
#include "Game/KT1/Core/HudBuild/Menu.h"
#include "Game/KT1/Test/TestIdent.h"
#include "Game/KT1/Core/HudBuild/RepeatSelect.h"

using namespace KT1::Core::HudBuild;
namespace HK = KT1::Core::HudKit;
using KT1::Test::Is;
using KT1::Test::Race;

KT1_CASE("HUD-REPEAT-SELECT", "repeat on the first selection: once for each factory, also in the panel of a loaded match") {
	RepeatSelect panel;
	KT1_CHECK(panel.Starts(7, false, 100) && !panel.Starts(7, false, 110));      // the order is on its way
	KT1_CHECK(!panel.Starts(7, true, 120));
	KT1_CHECK(panel.Starts(7, false, 130));                                      // the factory is gone and a new one has its number
	KT1_CHECK(panel.Starts(8, false, 130) && panel.Starts(8, false, 400));       // an order that never arrived
	RepeatSelect loaded;
	KT1_CHECK(!loaded.Starts(7, true, 500) && loaded.Starts(9, false, 500));     // the mark is in the save, whether repeat is on or off
}

KT1_CASE("HUD-SPAWN-FILTER", "27-012: combine faction, unit type and tech, cycle real armies and list one object per row") {
	using KT1::Core::DevMode::SpawnFilter;
	HK::Def d;
	d.params["eco_code"] = "T2-AIR-ENG-X"; d.ident = Is("T2-LAND-ENG", Race::Arachnid);
	d.canFly = true;
	d.speed = 10;
	SpawnFilter f;
	KT1_CHECK(f.Matches(d));
	f.faction = 2;
	f.type = SpawnFilter::Air;
	f.tier = 2;
	KT1_CHECK(f.Matches(d));
	f.tier = 3;
	KT1_CHECK(!f.Matches(d));
	f.tier = 0;
	f.faction = 1;
	KT1_CHECK(!f.Matches(d));
	f.faction = 0;
	f.type = SpawnFilter::Props;
	KT1_CHECK(!f.Matches(d));
	KT1_CHECK(f.Placeable("tree_02") && !f.Placeable("all") && !f.Placeable("tree 2"));
	KT1_CHECK(f.NextArmy({0, 3}, 0) == 3 && f.NextArmy({0, 3}, 3) == 0);
}

KT1_CASE("HUD-SPAWN-TEMPLATE", "27-012: saved offsets and facing, invalid layouts issue no partial commands") {
	using namespace KT1::Core::DevMode;
	using KT1::Core::MatchGuard::GiveFacing;
	KT1::Core::HudTemplates::Template t;
	t.name = "Factory pair";
	t.parts = {{"factory", 0, 0, 3}, {"storage", -16, 32, 1}};
	HK::Def d;
	const auto find = [&](const std::string& n) { return n == "missing" ? nullptr : &d; };
	KT1_CHECK(Spawnable(t, find));
	const auto list = SpawnLayout(t, 2, 80, 120, 512, 512);
	KT1_CHECK_EQ(list.size(), size_t(2));
	KT1_CHECK_EQ(list.at(0), std::string("give 1 factory 2 @80,0,120:f3"));
	KT1_CHECK_EQ(list.at(1), std::string("give 1 storage 2 @64,0,152:f1"));
	KT1_CHECK(GiveFacing("@64,0,152:f1", 1, 0) == 1 && GiveFacing("@64,0,152", 1, 0) == 0);
	KT1_CHECK(!GiveFacing("@64,0,152:f4", 1, 0) && !GiveFacing("@64,0,152:f2", 3, 0));
	KT1_CHECK(SpawnLayout(t, 2, 8, 120, 512, 512).empty());
	t.prod = true;
	KT1_CHECK(!Spawnable(t, find));
	t.prod = false;
	t.parts.back().name = "missing";
	KT1_CHECK(!Spawnable(t, find));
	t.parts.back().name = "all";
	KT1_CHECK(!Spawnable(t, find) && SpawnLayout(t, 2, 80, 120, 512, 512).empty());
}

KT1_CASE("HUD-MOBILE-PRODUCT", "mobile product positions are per factory and mirror at the map edge") {
	KT1_CHECK(ProductSiteX(120, 512) == 160 && ProductSiteX(500, 512) == 460);
	KT1_CHECK(ProductSiteX(472, 512) == 432);
}

KT1_CASE("HUD-TEMPLATE-LABEL", "template labels obey visibility and character limits while missing icons keep a text fallback") {
	Cell c;
	c.empty = false;
	c.tpl = true;
	c.image = "<img/>";
	c.label = "Base center";
	c.nameCut = 4;
	KT1_CHECK(CellRml(c, 1, 1).find("Base") == std::string::npos);
	c.showName = true;
	KT1_CHECK(CellRml(c, 1, 1).find("> center<") != std::string::npos);
	c.nameCut = 0;
	KT1_CHECK(CellRml(c, 1, 1).find(">Base ce<") != std::string::npos);
	KT1_CHECK(CutName("Base", 4).empty() && CutName("\xC3\xA9" "bcdefghijkl", 1) == "bcdefghi");
	c.showName = false;
	c.image.clear();
	KT1_CHECK(CellRml(c, 1, 1).find("Base center") != std::string::npos);
}

KT1_CASE("HUD-BUILD-CORNER", "UI20 a unit's picture carries its strategic icon: 16 of 48 wide, twice that with the option, and the tier at its second level") {
	KT1_CHECK(CornerSize(48, 0, false) == 12 && CornerSize(48, 1, false) == 32 && CornerSize(48, 2, false) == 32);
	KT1_CHECK(CornerSize(43, 0, false) == 10 && CornerSize(43, 1, false) == 29 && CornerSize(36, 0, false) == 9 && CornerSize(39, 0, false) == 9);
	KT1_CHECK(CornerSize(43, 0, true) == 15 && CornerSize(36, 0, true) == 13 && CornerSize(39, 0, true) == 13 && CornerSize(43, 1, true) == 29);   // playtest 1291 item 2
	KT1_CHECK_EQ(CornerRml("<i/>", 0, 2), std::string("<div class=\"cico\"><i/></div>"));
	KT1_CHECK_EQ(CornerRml("<i/>", 1, 2), std::string("<div class=\"cico big\"><i/></div>"));
	KT1_CHECK(CornerRml("<i/>", 2, 3).find("T3") != std::string::npos && CornerRml("", 2, 3).empty());
	Cell c;
	c.empty = false;
	c.image = "<img class=\"bicon pic\"/>";
	c.corner = CornerRml("<i/>", 0, 1);
	c.count = 3;
	const auto rml = CellRml(c, 4, 1);   // over the picture, under the count
	KT1_CHECK(rml.find("cico") < rml.find("class=\"count\"") && rml.find("cico") < rml.find("<img"));
	c.corner.clear();
	KT1_CHECK(CellRml(c, 4, 1).find("cico") == std::string::npos);
}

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
	Usable slots{};                                                    // left, right, back
	slots[UPGRADES][0] = slots[UPGRADES][1] = slots[UPGRADES][2] = 2;
	KT1_CHECK(Pick(slots, {}, {}).tier == 2 && StartTier(slots, UPGRADES, true, {}) == 2 && StartTier(slots, UPGRADES, true, 1) == 1);
	slots[UPGRADES][2] = 0;
	KT1_CHECK(Pick(slots, {}, {}).tier == 0);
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
	KT1_CHECK(Decrease(false, false) == 1 && Decrease(true, false) == 5 && Decrease(true, true) == 5);
	KT1_CHECK(Decrease(false, true, 4) == 4 && Decrease(true, true, 4) == 4 && Decrease(false, false, 4) == 1);   // BLD-007 v5 fixture step
	KT1_CHECK(!FineDrop(std::nullopt, 1) && !FineDrop(false, 1) && FineDrop(true, 1) && !FineDrop(true, 2));   // DS-000196: On is on
	KT1_CHECK(StackDrop(12, false, true, true) == 12 && StackDrop(12, true, false, false) == 12);
	KT1_CHECK(StackDrop(12, true, true, false) == 1 && StackDrop(12, true, false, true) == 5);
	KT1_CHECK(StackDrop(12, true, true, true) == 10 && StackDrop(3, true, true, true) == 3);
	KT1_CHECK(!SingleQueue(0) && SingleQueue(1) && !SingleQueue(2));
	using S = std::string_view;
	KT1_CHECK(S(CountClass(0)) == "" && S(CountClass(1)) == "" && S(CountClass(2)) == " n1" && S(CountClass(9)) == " n1");
	KT1_CHECK(S(CountClass(10)) == " n2" && S(CountClass(99)) == " n2" && S(CountClass(100)) == " n3" && S(CountClass(1000)) == " n3");
	KT1_CHECK(StepOf("4") == 4 && StepOf("") == 5 && StepOf("0") == 5 && StepOf("10") == 5 && StepOf("x") == 5 && StepOf("-3") == 5);
}
KT1_CASE("HUD-BUILD-REPLACE", "DS-000224, DS-000225: Alt replace keeps the unit being built and resets every selected factory, also one that does not offer the item") {
	std::vector<TaggedRun> runs;
	AppendBuild(runs, 5, 10);   // WAIT
	AppendBuild(runs, -1, 11);
	AppendBuild(runs, -1, 12);
	AppendBuild(runs, -2, 13);
	KT1_CHECK(ClearTags(runs, true) == std::vector<float>({13, 12}));
	KT1_CHECK(ClearTags(runs, false) == std::vector<float>({13, 12, 11}));   // nothing being built, or the clear button
	std::vector<TaggedRun> last;
	KT1_CHECK(ClearTags(last, true).empty());
	AppendBuild(last, -1, 11);
	KT1_CHECK(ClearTags(last, true).empty() && ClearTags(last).size() == 1);
	// DS-000249: a job still at progress 0 is cancelled, one with progress stays
	KT1_CHECK(!KeepsActive(std::nullopt) && !KeepsActive(0.0f) && KeepsActive(0.25f));
	const std::vector<int> landAirLand = {7, 8, 9};
	const auto land = [](int f) { return f != 8; };
	const auto replace = OptionTargets(landAirLand, true, land);
	KT1_CHECK(replace.reset == landAirLand);
	KT1_CHECK(replace.order == std::vector<int>({7, 9}));
	const auto add = OptionTargets(landAirLand, false, land);
	KT1_CHECK(add.reset.empty() && add.order == replace.order);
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
KT1_CASE("HUD-BUILD-QUEUE-FOLLOW", "a click finds its run after a unit was finished, never another run of the same type") {
	std::vector<TaggedRun> runs{{4, {10}}, {5, {11, 12}}, {4, {13}}};
	const auto first = QueueCell::Production(17, 1, runs[0]);
	const auto second = QueueCell::Production(17, 2, runs[1]);
	const auto last = QueueCell::Production(17, 3, runs[2]);
	KT1_CHECK(first.Locate(runs) == 1 && second.Locate(runs) == 2 && last.Locate(runs) == 3);
	runs.erase(runs.begin());
	runs[0].tags = {12};
	KT1_CHECK(first.Locate(runs) == 0 && second.Locate(runs) == 1 && last.Locate(runs) == 2);
	runs[0].tags = {20, 21};
	KT1_CHECK(second.Locate(runs) == 0 && QueueCell{}.Locate(runs) == 0);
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
KT1_CASE("HUD-BUILD-PAUSE", "17-013: explicit pause and resume are idempotent and toggle unifies a mixed selection") {
	const auto paused = [](int unit) { return unit == 2; };
	const std::vector<int> active{1, 3}, waiting{2}, mixed{1, 2, 3};
	KT1_CHECK(PauseChanges(mixed, PauseMode::Pause, paused) == active);
	KT1_CHECK(PauseChanges(mixed, PauseMode::Resume, paused) == waiting);
	KT1_CHECK(PauseChanges(mixed, PauseMode::Toggle, paused) == waiting);   // DS-000250: any paused, so toggle resumes
	KT1_CHECK(PauseChanges(active, PauseMode::Toggle, paused) == active);
	KT1_CHECK(PauseChanges(waiting, PauseMode::Toggle, paused) == waiting);
	KT1_CHECK(AnyPaused(mixed, paused) && AnyPaused(waiting, paused) && !AnyPaused(active, paused) && !AnyPaused(std::vector<int>{}, paused));
	KT1_CHECK(PauseChanges(waiting, PauseMode::Pause, paused).empty());
	KT1_CHECK(PauseChanges(active, PauseMode::Resume, paused).empty());
	KT1_CHECK(PauseChanges({}, PauseMode::Toggle, paused).empty());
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
KT1_CASE("HUD-BUILD-LOCKED", "an upgrade names what must be installed first, step by step; what is installed or passed is open") {
	Upgrades u;
	u.all = {{"STEALTH", "back", ""}, {"REPAIR", "back", "STEALTH"}, {"CLOAK", "back", "REPAIR"}, {"TELE", "back", ""}};
	KT1_CHECK(u.Locked("STEALTH", "").empty() && u.Locked("TELE", "STEALTH").empty());
	KT1_CHECK(u.Locked("REPAIR", "") == "STEALTH" && u.Locked("CLOAK", "") == "STEALTH" && u.Locked("CLOAK", "TELE") == "STEALTH");
	KT1_CHECK(u.Locked("REPAIR", "STEALTH").empty() && u.Locked("CLOAK", "STEALTH") == "REPAIR");
	KT1_CHECK(u.Locked("CLOAK", "REPAIR").empty() && u.Locked("CLOAK", "CLOAK").empty() && u.Locked("REPAIR", "CLOAK").empty());
}
KT1_CASE("HUD-BUILD-SUITE-QUEUE", "17-222 queued removals reset the correct slot, including installs before that removal") {
	Upgrades set;
	set.all = {{"ENG2", "left", ""}, {"ENG3", "left", "ENG2"}, {"Pod", "back", ""}, {"Repair", "left", ""}};
	const std::vector<std::string> names{"ENG2", "ENG3", "Pod", "Repair"};
	const auto& base = set.all[0];
	const auto& high = set.all[1];
	UpgradeQueue queue;
	KT1_CHECK(!queue.Has(base, "") && queue.Has(high, "ENG3"));
	queue.Observe(39201, set, names);
	queue.Observe(39202, set, names);
	queue.Observe(39203, set, names);
	queue.Observe(39252, set, names); // unrelated right slot
	queue.Observe(-31, set, names);   // construction
	KT1_CHECK(queue.Has(base, "") && queue.Has(high, ""));
	queue.Observe(39251, set, names);
	KT1_CHECK(!queue.Has(base, "ENG2") && !queue.Has(high, "ENG3"));
	KT1_CHECK(queue.pending == std::set<std::string>({"Pod"}));
	queue.Observe(39201, set, names);
	KT1_CHECK(queue.Has(base, "ENG3") && !queue.Has(high, "ENG3"));
	const auto extension = PlanUpgrade(set, high, "ENG3", queue, false, false);
	KT1_CHECK(extension.append && !extension.remove && extension.steps == std::vector<std::string>({"ENG3"}));
	queue.Observe(39251, set, names);
	const auto reinstall = PlanUpgrade(set, high, "ENG3", queue, false, false);
	KT1_CHECK(reinstall.append && !reinstall.remove && reinstall.steps == std::vector<std::string>({"ENG2", "ENG3"}));
	queue.Observe(39204, set, names);
	KT1_CHECK(!queue.Has(high, "ENG3") && set.Conflict("ENG3", queue.pending));
}
KT1_CASE("HUD-BUILD-REPLACEMENT", "17-009 and 17-225 order prerequisites in each branch and recheck the slot on confirmation") {
	Upgrades set;
	set.all = {{"Root", "left", ""}, {"A", "left", "Root"}, {"B", "left", "Root"}, {"Other", "left", ""}};
	KT1_CHECK(set.Listed("left") == std::vector<std::string>({"Root", "A", "B", "Other"}));
	const auto& target = set.all[2];
	const auto replace = PlanUpgrade(set, target, "Other", {}, false, false);
	KT1_CHECK(replace.remove && !replace.append && !replace.Authorized("") && replace.Authorized("Other"));
	KT1_CHECK(replace.steps == std::vector<std::string>({"Root", "B"}));
	const auto changed = PlanUpgrade(set, target, "A", {}, true, false);
	KT1_CHECK(changed.append && changed.remove && !changed.Authorized("Other"));
	const auto extend = PlanUpgrade(set, target, "Root", {}, false, false);
	KT1_CHECK(!extend.remove && extend.Authorized("") && extend.steps == std::vector<std::string>({"B"}));
	const auto toggle = PlanUpgrade(set, target, "B", {}, false, true);
	KT1_CHECK(toggle.remove && toggle.steps.empty());
	const auto keep = PlanUpgrade(set, target, "B", {}, false, false);
	KT1_CHECK(!keep.remove && keep.steps.empty());
	UpgradeQueue queued;
	queued.pending.insert("Root");
	const auto append = PlanUpgrade(set, target, "", queued, false, false);
	KT1_CHECK(append.append && append.steps == std::vector<std::string>({"B"}));
	queued.pending.insert("A");
	const auto conflict = PlanUpgrade(set, target, "", queued, false, false);
	KT1_CHECK(!conflict.remove && conflict.steps.empty());
}
KT1_CASE("HUD-BUILD-CHAINS", "17-017 and 17-227 a later target is reachable only on its own chain") {
	HK::Def extractor, mid, high, radar, sensor;
	extractor.params["eco_upgrade_to"] = "mid";
	mid.params["eco_upgrade_to"] = "high";
	radar.params["eco_upgrade_to"] = "sensor";
	const std::map<std::string, const HK::Def*> defs{{"mid", &mid}, {"high", &high}, {"sensor", &sensor}};
	const auto named = [&](const std::string& key) { return defs.contains(key) ? defs.at(key) : nullptr; };
	KT1_CHECK(UpgradeChain(extractor, named) == std::vector<const HK::Def*>({&mid, &high}));
	KT1_CHECK(UpgradeChain(mid, named) == std::vector<const HK::Def*>({&high}));
	KT1_CHECK(UpgradeChain(radar, named) == std::vector<const HK::Def*>({&sensor}));
	HK::Def support3, support2, factory3;   // PARITY: the T3 support factory upgrade stays in the queue
	support3.params["eco_code"] = "T3-SFAC-LAND-X"; support3.ident = Is("T3-BLD-ANNEX-LAND", Race::Arachnid);
	support2.params["eco_code"] = "T2-SFAC-LAND-X"; support2.ident = Is("T2-BLD-ANNEX-LAND", Race::Arachnid);
	factory3.params["eco_code"] = "T3-FAC-LAND-X"; factory3.ident = Is("T3-BLD-FAC-LAND", Race::Arachnid);
	KT1_CHECK(UpgradeLocked(&support3) && !UpgradeLocked(&support2) && !UpgradeLocked(&factory3) && !UpgradeLocked(nullptr));
	KT1_CHECK(UpgradeChain(sensor, named).empty());
	high.params["eco_upgrade_to"] = "mid";
	KT1_CHECK(UpgradeChain(extractor, named).size() == 2 && UpgradeChain(mid, named).size() == 1);
	sensor.params["eco_upgrade_to"] = "missing";
	KT1_CHECK(UpgradeChain(sensor, named).empty());
}
KT1_CASE("HUD-BUILD-CHAIN-RESTRICTED", "CM-10 an upgrade the match took out is not offered, nor what lies behind it") {
	HK::Def source, mid, high, support;
	source.params["eco_upgrade_to"] = "mid";
	mid.params["eco_upgrade_to"] = "high";
	const std::map<std::string, const HK::Def*> defs{{"mid", &mid}, {"high", &high}, {"support", &support}};
	const auto named = [&](const std::string& key) { return defs.contains(key) ? defs.at(key) : nullptr; };
	const auto without = [&](const HK::Def& out) { return UpgradeChain(source, named, [&out](const HK::Def& d) { return &d == &out; }); };
	KT1_CHECK(without(source) == std::vector<const HK::Def*>({&mid, &high}));   // nothing of the chain is out
	KT1_CHECK(without(high) == std::vector<const HK::Def*>({&mid}));
	KT1_CHECK(without(mid).empty());
	source.params["eco_support_to"] = "support";
	KT1_CHECK(without(support) == std::vector<const HK::Def*>({&mid, &high}));
	KT1_CHECK(without(mid) == std::vector<const HK::Def*>({&support}));
}
KT1_CASE("HUD-BUILD-ORDER", "CM-05, CM-06 structures group by role, strategic before intel, then ascending sort priority") {
	HK::Def mex, pgen, arty, radar, plain;
	for (auto* d: {&mex, &pgen, &arty, &radar, &plain}) d->immobile = true;
	mex.id = 2; mex.params["ui_role"] = "economy"; mex.params["sort_priority"] = "60";
	pgen.id = 1; pgen.params["ui_role"] = "economy"; pgen.params["sort_priority"] = "70";
	arty.id = 3; arty.params["ui_role"] = "strategic";
	radar.id = 4; radar.params["ui_role"] = "intel";
	plain.id = 0; plain.params["ui_role"] = "economy";
	KT1_CHECK(Before(mex, pgen, false));
	KT1_CHECK(!Before(pgen, mex, false));
	KT1_CHECK(Before(pgen, plain, false));
	KT1_CHECK(Before(plain, arty, false));
	KT1_CHECK(Before(arty, radar, false));
}

KT1_CASE("HUD-BUILD-SPLIT", "only factory selections shift the next factory down a tab, with no underflow; engineers stay under their own tier") {
	HK::Def d;
	d.params["tier"] = "3";
	KT1_CHECK(OptionTab(d, true) == T3 && OptionTab(d, false) == T3);
	d.builder = true;
	d.speed = 1.0f;
	KT1_CHECK(OptionTab(d, true) == T3 && OptionTab(d, false) == T3);
	d.factory = true;                       // a carrier builds too
	KT1_CHECK(OptionTab(d, true) == T3);
	d.speed = 0.0f;
	d.builder = false;
	d.factory = true;
	KT1_CHECK(OptionTab(d, true) == T2 && OptionTab(d, false) == T3);
	KT1_CHECK(UpgradeTab(d, true, true) == T2 && UpgradeTab(d, false, true) == T3);
	KT1_CHECK(UpgradeTab(d, false, false) == T1);
	d.params["tier"] = "1";
	KT1_CHECK(OptionTab(d, true) == T1);
}
KT1_CASE("HUD-BUILD-LOCKED-TIER", "owner 2027-01-01: a factory offers its next tier only, so the tabs over its own stay locked; other chains are whole") {
	HK::Def one, two, three;
	one.params["tier"] = "1"; two.params["tier"] = "2"; three.params["tier"] = "3";
	for (auto* d: {&one, &two, &three}) d->factory = true;
	KT1_CHECK(StepOffered(one, two) && !StepOffered(one, three) && StepOffered(two, three));
	KT1_CHECK(UpgradeTab(two, true, true) == T1 && UpgradeTab(three, true, true) == T2);   // the upgrade is on the open tab
	one.factory = false;                     // an extractor
	KT1_CHECK(StepOffered(one, three));
}
KT1_CASE("HUD-BUILD-RESTRICTIONS", "17-014 hide restrictions and tier dependencies by default but keep cap refusals visible") {
	KT1_CHECK(HiddenOption(true, "Restricted in this game", false));
	KT1_CHECK(HiddenOption(true, "Needs a tier 2 factory", false));
	KT1_CHECK(!HiddenOption(true, "Needs a tier 3 factory", true));
	KT1_CHECK(!HiddenOption(true, "Restricted in this game", true));
	KT1_CHECK(!HiddenOption(true, "Unit cap reached", false));
	KT1_CHECK(!HiddenOption(false, "Restricted in this game", false));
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
	d.params = {{"eco_code", "T2-LAND-ARTY-X"}, {"tier", "2"}, {"int_omni", "30"}}; d.ident = Is("T2-LAND-ARTY", Race::Arachnid);
	d.metalCost = 250;
	d.energyCost = 1000;
	d.buildTime = 100;
	d.health = 99.5f;
	d.sight = 160;
	d.speed = 16;
	KT1_CHECK(HK::ClassLine(d) == "T2 \xC2\xB7 Land \xC2\xB7 Artillery \xC2\xB7 Arachnid" && MenuTier(d) == 1);
	HK::Def sub, commander;                 // the code says T2, the definition tier 1; a command unit has no class line
	sub.params = {{"eco_code", "T2-NAV-SUB-A"}, {"tier", "1"}}; sub.ident = Is("T2-NAV-SUB");
	KT1_CHECK(HK::ClassLine(sub) == "T1 \xC2\xB7 Naval \xC2\xB7 Human" && MenuTier(sub) == 0);
	sub.params = {{"eco_code", "T2-NAV-SUB-A"}}; sub.ident = Is("T2-NAV-SUB");
	KT1_CHECK(HK::ClassOf(sub).tier == 2);
	commander.params = {{"tier", "1"}}; commander.ident = Is("T0-LAND-CMD");
	KT1_CHECK(!HK::ClassOf(commander).tier && HK::ClassLine(commander).empty());
	CardContext c;
	c.builder = true;
	c.buildSpeed = 10;
	c.key = "q";
	const auto rml = Card(d, c);
	KT1_CHECK(rml.find("Tank &lt;x&gt;  (T2)  [Q]") != std::string::npos);
	KT1_CHECK(rml.find("Material 250 (25.0/s) \xC2\xB7 Power 1,000 (100/s)") != std::string::npos && rml.find("Build time 00:10") != std::string::npos);
	KT1_CHECK(rml.find("Health 99.5") != std::string::npos && rml.find("speed 2.0") != std::string::npos);
	KT1_CHECK(rml.find("deep sensor - radius 30") != std::string::npos && rml.find("Vision: 20") != std::string::npos && rml.find("Underwater Vision: 20") != std::string::npos);
	KT1_CHECK(rml.find("Yellow mark") == std::string::npos);
	c.some = c.of = 2;
	KT1_CHECK(Card(d, c).find("Yellow mark") == std::string::npos);   // all of them can: no mark, no line
	c.some = 1;
	KT1_CHECK(Card(d, c).find("Yellow mark: only 1 of the 2 selected kinds of builder can build this") != std::string::npos);
	KT1_CHECK(rml.find("callsign") == std::string::npos);
	c.name = "Class-6 Render";              // owner 2027-01-01: its own name, and the call sign on the next line
	c.callSign = HK::CallSignLine("", "call sign");
	KT1_CHECK(Card(d, c).starts_with("<div class=\"dc-name\">Class-6 Render  (T2)  [Q]</div><div class=\"callsign none\">call sign</div>"));
	KT1_CHECK(HK::CallSignLine("Kraken & Co", "call sign") == "<div class=\"callsign\">Kraken &amp; Co</div>");
	c.mode = "limited";
	KT1_CHECK(Card(d, c).find("Vision") == std::string::npos);
	c.mode = "off";
	KT1_CHECK(Card(d, c).empty());
}
KT1_CASE("HUD-BUILD-CARD-DETAIL", "18-144: authored text and builder-only values, no zero-duration estimates or unavailable abilities") {
	HK::Def d;
	d.tooltip = "fallback";
	d.buildTime = 2;
	d.health = 200;
	d.reclaimSpeed = 2;
	CardContext c;
	c.description = "Build <test> & repair";
	c.builder = true;
	c.buildSpeed = 20;
	const auto full = Card(d, c);
	KT1_CHECK(full.find("Build &lt;test&gt; &amp; repair") != std::string::npos && full.find("fallback") == std::string::npos);
	KT1_CHECK(full.find("Build time 00:01") != std::string::npos && full.find("Health 200") != std::string::npos);
	d.weapons.emplace_back().title = "Sample";
	KT1_CHECK(Card(d, c).find("dc-weapon") != std::string::npos);
	c.armament = false;
	const auto brief = Card(d, c);
	KT1_CHECK(brief.find("dc-weapon") == std::string::npos && brief.find("Health 200") != std::string::npos);
	c.buildSpeed = 0;
	KT1_CHECK(Card(d, c).find("Build time") == std::string::npos && Card(d, c).find("0.0/s") == std::string::npos);
	c.builder = false;
	c.description.clear();
	KT1_CHECK(Card(d, c).find("fallback") != std::string::npos && Card(d, c).find("Health ") != std::string::npos);
	c.mode = "limited";
	KT1_CHECK(Card(d, c).find("fallback") == std::string::npos && Card(d, c).find("dc-ability") == std::string::npos);
}
KT1_CASE("HUD-BUILD-CARD-PRODUCTION", "first-minute 11: the card shows separate production, upkeep, adjacency and upgrade lines (Percent rounds half up)") {
	KT1_CHECK(Percent(0.0625f) == "6.3%" && Percent(0.5f) == "50%" && Percent(0.0125f) == "1.3%");
	HK::Def d;
	d.title = "Generator";
	d.buildTime = 125;
	d.metalCost = 75;
	d.energyCost = 750;
	d.params["eco_production_energy"] = "20";
	d.params["adj_upkeep_energy"] = "0.0625,0.03125,0.0208,0.01563,0.0125";
	d.params["eco_upgrade_to"] = "t2";
	CardContext c;
	c.builder = true;
	c.buildSpeed = 10;
	c.upgradeTitle = "Big Generator";
	const auto rml = Card(d, c);
	KT1_CHECK(rml.find("Build time 00:12") != std::string::npos);   // audit-unit-rollover: whole seconds, rounded down
	KT1_CHECK(rml.find("Produces Power +20.0/s") != std::string::npos);
	KT1_CHECK(rml.find("Neighbours: power upkeep -6.3% - 1.3%") != std::string::npos);
	KT1_CHECK(rml.find("Upgrades to Big Generator") != std::string::npos);
	KT1_CHECK(rml.find("Hazard") == std::string::npos && rml.find("Upkeep") == std::string::npos);
}
KT1_CASE("HUD-BUILD-UPGRADE-CARD", "18-145: absolute range and build rate, added damage, reload multiplier and removal mode") {
	UpgradeEffects effects;
	effects.Change("gun damage", 125);
	effects.Targets(36, 52);
	effects.Buff("rate_of_fire", 0, 0.5f);
	KT1_CHECK(effects.text == "gun damage +125, gun range 36.0, build rate 52.0, reload time x0.5");
	Upgrade u{"Example", "left", "Prior", "suite", effects.text, 520, 200, 1200, 90, 52};
	const auto full = UpgradeCard(u, false, u.rate, "full");
	KT1_CHECK(full.find("Time 00:10") != std::string::npos && full.find("Shield 90.0") != std::string::npos);
	KT1_CHECK(full.find("Needs Prior") != std::string::npos && full.find(effects.text) != std::string::npos);
	KT1_CHECK(UpgradeCard(u, false, 52, "limited").find(effects.text) == std::string::npos);
	KT1_CHECK(UpgradeCard(u, false, 52, "off").empty());
	const auto removal = UpgradeCard(u, true, 52, "full");
	KT1_CHECK(removal.find("Removes") != std::string::npos && removal.find("Time") == std::string::npos && removal.find("Material") == std::string::npos);
}
KT1_CASE("HUD-BUILD-DEVMODE", "the cheat picker's faction of a definition, its race, and its tag") {
	namespace D = KT1::Core::DevMode;
	HK::Def d;
	KT1_CHECK(D::FactionOf(d) == 0);
	d.ident = Is("T1-LAND-TANK", Race::Arachnid);
	KT1_CHECK(D::FactionOf(d) == 'x');
	d.ident = Is("T0-LAND-CMD", Race::Hadean);
	KT1_CHECK(D::FactionOf(d) == 'z');
	d.ident.race = Race::None;
	KT1_CHECK(D::FactionOf(d) == 0);
	d.ident.race = Race::Human;
	KT1_CHECK(D::FactionOf(d) == 'a');
	d.params["test_only"] = "1";
	KT1_CHECK(D::FactionOf(d) == 0);
	KT1_CHECK(D::TagOf('y').text == "GRY" && D::TagOf(0).text.empty());
}
KT1_CASE("HUD-ROLLOVER-TIME", "audit-unit-rollover: build time rounds down to whole seconds, never under 1 s, as mm:ss; the per-second cost uses the clamped time") {
	KT1_CHECK(MinutesSeconds(0.1f) == "00:01" && MinutesSeconds(119.9f) == "01:59" && MinutesSeconds(600.0f) == "10:00");
	HK::Def d;
	d.buildTime = 2;
	d.metalCost = 50;
	d.energyCost = 80;
	CardContext c;
	c.builder = true;
	c.buildSpeed = 20;
	const auto rml = Card(d, c);
	KT1_CHECK(rml.find("Material 50.0 (50.0/s) \xC2\xB7 Power 80.0 (80.0/s)") != std::string::npos && rml.find("Build time 00:01") != std::string::npos);
}

#include "Game/KT1/Core/HudBuild/BuilderQueue.h"
#include "Game/KT1/Test/TestIdent.h"

using KT1::Test::Is;
using KT1::Test::Race;

KT1_CASE("HUD-BUILDER-QUEUE", "first-minute 1/2: the job under construction counts once; next before construction, current during it") {
	const std::vector<QueuedBuild> four{{5, 100, 100}, {5, 200, 100}, {5, 300, 100}, {7, 400, 100}};
	auto q = OrderBuilds(four, std::nullopt);
	KT1_CHECK(q.building == 0 && q.waiting == 4 && q.Total() == 4);
	KT1_CHECK(q.Primary() != nullptr && q.Primary()->state == TargetState::Next && q.Primary()->x == 100);
	q = OrderBuilds(four, Construction{5, 104, 96});
	KT1_CHECK(q.building == 1 && q.waiting == 3 && q.Total() == 4);
	KT1_CHECK(q.Primary()->state == TargetState::Current && q.targets[1].x == 200 && q.targets[1].state == TargetState::Waiting);
	const std::vector<QueuedBuild> three(four.begin() + 1, four.end());
	q = OrderBuilds(three, Construction{5, 200, 100});
	KT1_CHECK(q.building == 1 && q.waiting == 2 && q.Total() == 3);
	q = OrderBuilds({}, Construction{9, 0, 0});   // repair or assist: no order behind it
	KT1_CHECK(q.building == 1 && q.waiting == 0);
	q = OrderBuilds(three, Construction{9, 50, 50});   // assisting elsewhere: the queue still waits
	KT1_CHECK(q.building == 1 && q.waiting == 3);
	KT1_CHECK(OrderBuilds({}, std::nullopt).Primary() == nullptr);
}

KT1_CASE("HUD-MENU-LAND-FIRST", "first-minute 7: the land factory leads the construction structures; the rest keep their order") {
	auto make = [](int id, const char* kind) { HK::Def d; d.id = id; d.ident = Is(kind); d.params["ui_role"] = "construction"; return d; };
	const auto air = make(1, "T1-BLD-FAC-AIR"), land = make(9, "T1-BLD-FAC-LAND"), naval = make(5, "T1-BLD-FAC-NAV"), other = make(2, "T1-BLD-PGEN");
	KT1_CHECK(Before(land, air, false) && Before(land, naval, false) && Before(land, other, false));
	KT1_CHECK(Before(air, naval, false) && Before(naval, other, false));
	KT1_CHECK(!Before(air, land, false));
}

KT1_CASE("HUD-BUILD-ONE-KIND", "OR14: build mode's item keys refuse no selection or units of more than one type (lua.nx2:lua/ui/game/buildmode.lua:49-69)") {
	KT1_CHECK(!OneKind(std::vector<int>{}) && OneKind(std::vector<int>{7}) && OneKind(std::vector<int>{7, 7, 7}));
	KT1_CHECK(!OneKind(std::vector<int>{7, 7, 8}) && !OneKind(std::vector<int>{8, 7}));
}

KT1_CASE("HUD-BUILD-ORIGINAL-LETTERS", "OR14: each item keeps its own letter from the original's table; the rest take the free letters in place order; a divider none (lua.nx2:lua/ui/game/buildmodedata.lua)") {
	// a land factory L, an unlettered unit, a divider, power P, a second L, an extractor E
	const auto got = OriginalLetters({'L', 0, NO_LETTER, 'P', 'L', 'E'});
	KT1_CHECK(got.size() == 6 && got[0] == 'l' && got[2] == 0 && got[3] == 'p' && got[5] == 'e');
	KT1_CHECK(got[1] == 'a' && got[4] == 'c');                        // free letters, skipping those held
	const auto many = OriginalLetters({'A', 0, 0});
	KT1_CHECK(many[0] == 'a' && many[1] == 'c' && many[2] == 'd');
	const auto full = OriginalLetters(std::vector<char>(30, 0));       // U is the upgrade key (buildmode.lua:88-95), B leaves: neither is handed out
	KT1_CHECK(full[23] == 'z' && full[24] == 0 && std::find(full.begin(), full.end(), 'u') == full.end() && std::find(full.begin(), full.end(), 'b') == full.end());
	KT1_CHECK(OriginalLetters({'B', 'U'})[0] == 'a' && OriginalLetters({'B', 'U'})[1] == 'u');   // B leaves; U is kept as a letter
}

KT1_CASE("HUD-BUILD-ALT-UNBUILT", "Alt on a factory still being built keeps its queue: the upgrade would be refused") {
	using KT1::Core::HudBuild::AltUpgradeRefusal;
	KT1_CHECK(AltUpgradeRefusal(false, 0.0f) != nullptr);
	KT1_CHECK(AltUpgradeRefusal(false, 0.999f) != nullptr);
	KT1_CHECK(AltUpgradeRefusal(false, std::nullopt) != nullptr);
	KT1_CHECK(AltUpgradeRefusal(false, 1.0f) == nullptr);
	KT1_CHECK(AltUpgradeRefusal(true, 0.5f) == nullptr);
	KT1_CHECK(AltUpgradeRefusal(true, std::nullopt) == nullptr);
}
