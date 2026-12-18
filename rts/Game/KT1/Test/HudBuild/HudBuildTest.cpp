/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudBuild/DevMode.h"
#include "Game/KT1/Core/MatchGuard/Guard.h"
#include "Game/KT1/Core/HudBuild/Menu.h"

using namespace KT1::Core::HudBuild;
namespace HK = KT1::Core::HudKit;

KT1_CASE("HUD-SPAWN-FILTER", "27-012: combine faction, unit type and tech, cycle real armies and list one object per row") {
	using KT1::Core::DevMode::SpawnFilter;
	HK::Def d;
	d.params["eco_code"] = "T2-AIR-ENG-X";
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
	KT1_CHECK(CellRml(c, 1, 1).find("Base...") != std::string::npos);
	c.nameCut = 0;
	KT1_CHECK(CellRml(c, 1, 1).find("Base center") != std::string::npos);
	c.showName = false;
	c.image.clear();
	KT1_CHECK(CellRml(c, 1, 1).find("Base center") != std::string::npos);
}

KT1_CASE("HUD-PORTRAIT-DOMAIN", "first-minute finding 3: a unit picture's backdrop follows flight, factory domain, icon class, then placement") {
	const auto dom = [](std::map<std::string, std::string> params, bool fly = false) {
		HK::Def d;
		d.params = std::move(params);
		d.canFly = fly;
		return HK::PortraitDomain(d);
	};
	KT1_CHECK(dom({{"tech_domain", "land-t1"}}, true) == "air");
	KT1_CHECK(dom({{"tech_domain", "air-t1"}}) == "air" && dom({{"tech_domain", "nav-t2"}}) == "sea" && dom({{"tech_domain", "land-t1"}}) == "land");
	KT1_CHECK(dom({{"icon_key", "land|tank"}}) == "land" && dom({{"icon_key", "ship|frigate"}}) == "sea" && dom({{"icon_key", "sub_t2"}}) == "sea");
	KT1_CHECK(dom({{"icon_key", "hover|tank"}, {"build_on", "land"}}) == "land-sea" && dom({{"icon_key", "amph|guns"}}) == "land-sea");
	KT1_CHECK(dom({{"build_on", "land, water"}}) == "land" && dom({{"build_on", "water_surface"}}) == "sea" && dom({{"build_on", "sea floor"}}) == "sea");
	KT1_CHECK(dom({}) == "open");
	Cell c;
	c.empty = false;
	c.option = true;
	c.label = "Extractor";
	c.image = "<img class=\"bicon pic dom-land\" src=\"x.png\"/>";
	KT1_CHECK(CellRml(c, 1, 1).find("plabel") == std::string::npos);
	c.image = "<div class=\"bicon strat\"></div>";
	KT1_CHECK(CellRml(c, 1, 1).find("plabel") != std::string::npos);
}

KT1_CASE("HUD-PORTRAIT-DOMAIN-PAIR", "a unit that moves in two domains gets a pair backdrop from its movement data") {
	const auto dom = [](int moveClass, float maxDepth, bool fly = false, bool floats = false, std::map<std::string, std::string> params = {}) {
		HK::Def d;
		d.canMove = moveClass >= 0 || fly;
		d.moveClass = moveClass;
		d.maxWaterDepth = maxDepth;
		d.canFly = fly;
		d.floats = floats;
		d.params = std::move(params);
		return HK::PortraitDomain(d);
	};
	KT1_CHECK(dom(2, 0) == "land-sea");                                   // hover
	KT1_CHECK(dom(0, 200) == "land-sea" && dom(1, 10000) == "land-sea");  // amphibious tank / sea-floor walker
	KT1_CHECK(dom(0, -2) == "land" && dom(0, 22) == "land");              // land classes stop at the shore
	KT1_CHECK(dom(3, 0) == "sea" && dom(3, 0, false, false, {{"icon_key", "land|tank"}}) == "sea");   // movement beats the icon
	KT1_CHECK(dom(-1, 0, true) == "air" && dom(-1, 0, true, true) == "sea-air" && dom(0, 0, true) == "land-air");
	KT1_CHECK(dom(-1, 0, false, false, {{"build_on", "land"}}) == "land" && dom(-1, 0) == "open");   // structures: placement
	Cell c;
	c.empty = false;
	c.option = true;
	c.label = "Amphibious tank";
	c.image = "<img class=\"bicon pic dom-land-sea\" src=\"x.png\"/>";
	KT1_CHECK(CellRml(c, 1, 1).find("plabel") == std::string::npos);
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
	KT1_CHECK(StackDrop(12, false, true, true) == 12 && StackDrop(12, true, false, false) == 12);
	KT1_CHECK(StackDrop(12, true, true, false) == 1 && StackDrop(12, true, false, true) == 5);
	KT1_CHECK(StackDrop(12, true, true, true) == 10 && StackDrop(3, true, true, true) == 3);
	KT1_CHECK(!SingleQueue(0) && SingleQueue(1) && !SingleQueue(2));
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
KT1_CASE("HUD-BUILD-PAUSE", "17-013: explicit pause and resume are idempotent and toggle unifies a mixed selection") {
	const auto paused = [](int unit) { return unit == 2; };
	const std::vector<int> active{1, 3}, waiting{2}, mixed{1, 2, 3};
	KT1_CHECK(PauseChanges(mixed, PauseMode::Pause, paused) == active);
	KT1_CHECK(PauseChanges(mixed, PauseMode::Resume, paused) == waiting);
	KT1_CHECK(PauseChanges(mixed, PauseMode::Toggle, paused) == active);
	KT1_CHECK(PauseChanges(waiting, PauseMode::Toggle, paused) == waiting);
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
	KT1_CHECK(UpgradeChain(sensor, named).empty());
	high.params["eco_upgrade_to"] = "mid";
	KT1_CHECK(UpgradeChain(extractor, named).size() == 2 && UpgradeChain(mid, named).size() == 1);
	sensor.params["eco_upgrade_to"] = "missing";
	KT1_CHECK(UpgradeChain(sensor, named).empty());
}
KT1_CASE("HUD-BUILD-SPLIT", "17-221 only factory selections shift builder and factory tabs, with no underflow") {
	HK::Def d;
	d.params["tier"] = "3";
	KT1_CHECK(OptionTab(d, true) == T3 && OptionTab(d, false) == T3);
	d.builder = true;
	KT1_CHECK(OptionTab(d, true) == T2 && OptionTab(d, false) == T3);
	d.builder = false;
	d.factory = true;
	KT1_CHECK(OptionTab(d, true) == T2 && OptionTab(d, false) == T3);
	KT1_CHECK(UpgradeTab(d, true, true) == T2 && UpgradeTab(d, false, true) == T3);
	KT1_CHECK(UpgradeTab(d, false, false) == T1);
	d.params["tier"] = "1";
	KT1_CHECK(OptionTab(d, true) == T1);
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
	KT1_CHECK(full.find("Build time 0:01") != std::string::npos && full.find("Health 200") != std::string::npos);
	KT1_CHECK(Abilities(d) == "reclaims");
	d.weapons.emplace_back().name = "Sample";
	KT1_CHECK(Card(d, c).find("dc-weapon") != std::string::npos);
	c.armament = false;
	const auto brief = Card(d, c);
	KT1_CHECK(brief.find("dc-weapon") == std::string::npos && brief.find("Health 200") != std::string::npos);
	c.buildSpeed = 0;
	KT1_CHECK(Card(d, c).find("Build time") == std::string::npos && Card(d, c).find("0.0/s") == std::string::npos);
	c.builder = false;
	c.description.clear();
	KT1_CHECK(Card(d, c).find("fallback") != std::string::npos && Card(d, c).find("Health ") == std::string::npos);
	c.mode = "limited";
	KT1_CHECK(Card(d, c).find("fallback") == std::string::npos && Card(d, c).find("Abilities") == std::string::npos);
}
KT1_CASE("HUD-BUILD-UPGRADE-CARD", "18-145: absolute range and build rate, added damage, reload multiplier and removal mode") {
	UpgradeEffects effects;
	effects.Change("gun damage", 125);
	effects.Targets(36, 52);
	effects.Buff("rate_of_fire", 0, 0.5f);
	KT1_CHECK(effects.text == "gun damage +125, gun range 36.0, build rate 52.0, reload time x0.5");
	Upgrade u{"Example", "left", "Prior", "suite", effects.text, 520, 200, 1200, 90, 52};
	const auto full = UpgradeCard(u, false, u.rate, "full");
	KT1_CHECK(full.find("Time 0:10") != std::string::npos && full.find("Shield 90.0") != std::string::npos);
	KT1_CHECK(full.find("Needs Prior") != std::string::npos && full.find(effects.text) != std::string::npos);
	KT1_CHECK(UpgradeCard(u, false, 52, "limited").find(effects.text) == std::string::npos);
	KT1_CHECK(UpgradeCard(u, false, 52, "off").empty());
	const auto removal = UpgradeCard(u, true, 52, "full");
	KT1_CHECK(removal.find("Removes") != std::string::npos && removal.find("Time") == std::string::npos && removal.find("Material") == std::string::npos);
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
