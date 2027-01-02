/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudUnitPanel/Tiles.h"
#include "Game/KT1/Core/HudKit/Strings.h"
#include "Game/KT1/Core/HudOrders/Grid.h"
#include "Game/KT1/Core/Silo/SiloState.h"
#include <map>
#include <set>

using namespace KT1::Core::HudOrders;

namespace {
Cmd Of(int id, int type = 10, std::vector<std::string> params = {}) { return {id, type, false, "name" + std::to_string(id), "", std::move(params)}; }
Input Base() {
	Input in;
	in.customs = Customs({"Alpha"});
	in.mode = [](int) { return Mode{}; };
	in.fire = {"Hold", "Free", "Ground"};
	return in;
}
}

KT1_CASE("HUD-ORDERS-DECK", "two rows preserve every input index, including switches, disabled orders and unknowns") {
	namespace P = KT1::Core::HudUnitPanel;
	for (int n: {0, 1, 7, 14, 15, 16, 17, 23, 25, 29, 40}) {
		std::vector<std::string> actions;
		for (int i = 0; i < n; ++i) actions.push_back(i % 2 ? "toggle_shield" : "move");
		const auto deck = P::ArrangeDeck(actions);
		KT1_CHECK_EQ(deck.size(), actions.size());
		std::set<int> occupied;
		for (int i = 0; i < n; ++i) {
			const auto& tile = deck[i];
			KT1_CHECK(tile.special == (i % 2 != 0));
			KT1_CHECK(tile.left >= 0 && tile.width > 0 && tile.left + tile.width <= 352);
			KT1_CHECK_EQ(tile.GlyphSize(), tile.width < 26 ? tile.width : 26);
			KT1_CHECK((tile.top == 0 || tile.top == 48) && occupied.insert(tile.cell).second);
		}
		if (n > 1) KT1_CHECK(deck[0].left == 0 && deck[1].left + deck[1].width == 352);
	}
	const auto controls = P::ArrangeDeck({"loadunits", "unloadunits", "custom", "manualfire", "toggle_shield", "factory_rally"});
	KT1_CHECK(controls[0].cell == 0 && controls[1].cell == 1 && controls[5].cell == 2);
	KT1_CHECK(controls[2].cell == 13 && controls[3].cell == 12 && controls[4].cell == 11);
}

KT1_CASE("HUD-ORDERS-DECK-MAPPING", "native grid slots and toggle IDs survive layout and remain independently addressable") {
	namespace P = KT1::Core::HudUnitPanel;
	auto in = Base();
	in.cmds = {Of(MOVE), Of(LOAD), Of(UNLOAD), Of(RECLAIM), Of(PATROL), Of(MANUAL_FIRE), Of(55501)};
	in.cmds.back().action = "mod_order";
	in.cmds[2].disabled = true;
	in.toggles = {{"intel", {1.0f, false}}, {"shield", {0.0f, true}}};
	const auto grid = Build(in);
	std::vector<std::string> actions;
	std::map<int, int> identity;
	for (int i = 0; i < grid.Size(); ++i) if (const auto* slot = grid.At(i)) {
		actions.push_back(slot->spec ? slot->spec->action : slot->cmd->action);
		if (slot->cmd) identity[slot->cmd->id] = i;
		KT1_CHECK(grid.rml.find("id=\"ob-" + std::to_string(i + 1) + "\"") != std::string::npos);
	}
	for (const auto& kind: grid.toggleKinds) actions.push_back("toggle_" + kind);
	const auto deck = P::ArrangeDeck(actions);
	KT1_CHECK(deck.size() == actions.size() && grid.toggleKinds.size() == 2 && deck.back().special);
	KT1_CHECK(grid.rml.find("id=\"tg-2\"") != std::string::npos);
	for (const auto& c: in.cmds) {
		KT1_CHECK(identity.contains(c.id));
		const auto* slot = grid.At(identity.at(c.id));
		KT1_CHECK(slot && slot->cmd && slot->cmd->id == c.id && slot->cmd->disabled == c.disabled);
	}
}

KT1_CASE("HUD-ORDERS-SCRIPT-GROUPS", "group shortcuts reach only their runtime switch kinds") {
	int all = 0, counter = 0, intel = 0;
	for (const char* kind: ToggleKindList()) {
		all += InToggleGroup(ToggleGroup::All, kind);
		counter += InToggleGroup(ToggleGroup::CounterIntel, kind);
		intel += InToggleGroup(ToggleGroup::IntelShield, kind);
	}
	KT1_CHECK(all == 9 && counter == 3 && intel == 2);
	KT1_CHECK(InToggleGroup(ToggleGroup::CounterIntel, "cloak") && !InToggleGroup(ToggleGroup::CounterIntel, "shield"));
	KT1_CHECK(InToggleGroup(ToggleGroup::IntelShield, "shield") && !InToggleGroup(ToggleGroup::IntelShield, "stealth"));
}

KT1_CASE("HUD-ORDERS-TOGGLE-LABEL", "key labels apply to ordinary orders and runtime toggle tiles") {
	auto in = Base();
	in.cmds = {Of(MOVE), Of(39560)};
	in.toggles = {{"intel", {1.0f, false}}};
	const auto plain = Build(in);
	KT1_CHECK(plain.rml.find("class=\"tk\"") == std::string::npos);
	KT1_CHECK(plain.rml.find("data-action=\"shielddischarge\"") != std::string::npos);
	in.letter = [](const std::string& action) { return action == "move" ? "C+M" : action == "toggle_intel" ? "S+J" : ""; };
	const auto labeled = Build(in);
	KT1_CHECK(labeled.rml.find(">C+M</div>") != std::string::npos && labeled.rml.find(">S+J</div>") != std::string::npos);
}

KT1_CASE("HUD-ORDERS-BASIC", "the basic set keeps its places, disabled without its order") {
	auto in = Base();
	in.cmds = {Of(MOVE), Of(FIGHT)};
	in.active = MOVE;
	auto g = Build(in);
	KT1_CHECK(g.slots[0] && !g.slots[0]->cmd && g.slots[1]->cmd && !g.slots[RING1]);   // no mobile unit: no attack-move
	KT1_CHECK(g.rml.find("class=\"obtn armed\" id=\"ob-2\" data-name=\"Move\" data-action=\"move\"") != std::string::npos);
	KT1_CHECK(g.rml.find("id=\"ob-1\" data-name=\"Attack-move\" data-action=\"fight\"><div class=\"tc\"><div class=\"ti ic-fight\" style=\"image-color: #FF5A4D;\">") != std::string::npos);
	in.mobile = true;
	KT1_CHECK(Build(in).slots[0]->cmd.has_value());
}

KT1_CASE("HUD-ORDERS-BLUEPRINT", "17-136: only a unit that both offers and accepts the order supplies the tile") {
	BlueprintOrders orders;
	orders.Offer("move,guard,patrol,stop", [](int id) { return id == GUARD || id == RECLAIM; });
	KT1_CHECK(orders.Supports(GUARD) && !orders.Supports(RECLAIM) && !orders.Supports(PATROL));
	KT1_CHECK(!orders.Supports(MOVE) && orders.Supports(FERRY) && !orders.Supports(FIRE_STATE));   // move: listed, not offered
	orders.Offer("", [](int id) { return id == RECLAIM; });
	KT1_CHECK(orders.Supports(RECLAIM) && !orders.Supports(PATROL));
	orders.Offer("patrol,fire_state", [](int) { return true; });
	KT1_CHECK(orders.Supports(PATROL) && orders.Supports(FIRE_STATE));
}

// bug 22: each structure's tiles against the original's CommandCaps (UEB3101 radar [Pause], UEB1101 power none, UEB1103
// mass extractor [Pause], UEB5101 wall none, UEB4202 shield [Pause, Stop], UEB2101 point defence [Attack, RetaliateToggle,
// Stop], UEB0101 factory [Guard, Move, Patrol, Pause, RetaliateToggle, Stop]), as spc_accepts states them
namespace {
std::vector<int> TilesOf(std::initializer_list<BlueprintOrders::Def> defs) {
	BlueprintOrders orders;
	for (const auto& d: defs) orders.Offer(d, [](int) { return true; });   // the engine offers every order to every unit
	std::vector<int> out;
	for (int id: {MOVE, STOP, ATTACK, PATROL, GUARD, RECLAIM, REPAIR, CAPTURE, FIRE_STATE, PAUSE, REPEAT})
		if (orders.Supports(id)) out.push_back(id);
	if (!orders.AnyCaps()) out.push_back(-1);   // ring 1 not drawn
	return out;
}
using V = std::vector<int>;
}

KT1_CASE("HUD-ORDERS-STRUCTURE-CAPS", "bug 22: a structure offers only its caps; repeat is a factory's, pause a builder's") {
	const BlueprintOrders::Def radar{true, "pause", false, false, false, false}, power{}, wall{false, "", false, false, false, false},
		mex{true, "pause", false, false, false, false}, store{true, "", false, false, false, false};
	const BlueprintOrders::Def shield{true, "pause,stop", false, false, false, false}, pd{true, "attack,fire_state,stop", false, false, false, false};
	const BlueprintOrders::Def factory{true, "guard,move,patrol,pause,fire_state,stop", false, true, true, false};
	for (const auto& d: {radar, power, wall, mex, store}) KT1_CHECK(TilesOf({d}) == V{-1});   // the toggles and upgrade only
	KT1_CHECK(TilesOf({shield}) == V{STOP});
	auto busy = mex;                           // playtest 2026-12-31, bug 4: pause while it upgrades, still without ring 1
	busy.upgrading = true;
	KT1_CHECK(TilesOf({busy}) == (V{PAUSE, -1}));
	busy.list = "";                            // whatever its list says
	KT1_CHECK(TilesOf({busy}) == (V{PAUSE, -1}) && TilesOf({mex, busy}) == (V{PAUSE, -1}));
	auto raised = BlueprintOrders::Def{true, "", false, false, false, false, true};   // said after the unit's own, as the panel does
	KT1_CHECK(TilesOf({factory, raised}) == TilesOf({factory}));                     // an upgrading factory keeps its repeat
	KT1_CHECK(TilesOf({factory, mex, raised}) == (V{MOVE, STOP, PATROL, GUARD, FIRE_STATE, PAUSE}));   // not beside another structure
	KT1_CHECK(TilesOf({pd}) == (V{STOP, ATTACK, FIRE_STATE}));
	KT1_CHECK(TilesOf({factory}) == (V{MOVE, STOP, PATROL, GUARD, FIRE_STATE, PAUSE, REPEAT}));
	KT1_CHECK(TilesOf({radar, pd}) == (V{STOP, ATTACK, FIRE_STATE}));
	// bug 24 audit: a tactical launcher (UEB2108 [Pause, Stop, ...]) keeps pause, no repeat; t4_strike_z (XSB2401, no pause) has none
	const BlueprintOrders::Def tml{true, "pause,fire_state,silo_build,stop,missile_launch", false, false, false, true};
	const BlueprintOrders::Def strike4{true, "strategic_launch,fire_state,silo_build_strategic,stop", false, false, false, true};
	KT1_CHECK(TilesOf({tml}) == (V{STOP, FIRE_STATE, PAUSE}));
	KT1_CHECK(TilesOf({strike4}) == (V{STOP, FIRE_STATE}));   // a mixed selection: the union (faf-re GetUnitCommandData)
	const BlueprintOrders::Def engineer{true, "move,stop,guard,patrol,reclaim,repair,capture,pause", true, false, true, false};
	KT1_CHECK(TilesOf({engineer}) == (V{MOVE, STOP, PATROL, GUARD, RECLAIM, REPAIR, CAPTURE, PAUSE}));   // no repeat
	KT1_CHECK(TilesOf({BlueprintOrders::Def{false, "", true, false, false, false}}) == (V{MOVE, STOP, ATTACK, PATROL, GUARD, RECLAIM, REPAIR, CAPTURE, FIRE_STATE}));   // a development unit
}

KT1_CASE("HUD-ORDERS-PAUSED", "the pause tile is on and says Resume while one of the units is paused") {
	auto in = Base();
	in.cmds = {Of(PAUSE)};
	in.paused = Mode{0.0f, false};
	KT1_CHECK(Build(in).rml.find("data-name=\"Pause\"") != std::string::npos);
	in.paused = Mode{1.0f, false};
	const auto held = Build(in);
	KT1_CHECK(held.rml.find("data-name=\"Resume\"") != std::string::npos && held.rml.find(" on\"") != std::string::npos);
	in.paused = Mode{1.0f, true};
	KT1_CHECK(Build(in).rml.find("mixmark") != std::string::npos);
}

KT1_CASE("HUD-ORDERS-NO-RING1", "bug 22: a selection that takes no ring-1 order draws no ring 1") {
	auto in = Base();
	in.ring1 = false;
	const auto g = Build(in);
	for (int i = 0; i < RING1; ++i) KT1_CHECK(!g.slots[i]);
	KT1_CHECK(g.rml.find("data-name=\"Move\"") == std::string::npos);
}

KT1_CASE("HUD-ORDERS-TOOLTIPS", "18-118/119: state, toggle and unbound orders expose titles and applicable mouse hints") {
	auto in = Base();
	in.cmds = {Of(TRANSPORT), Of(39406)};
	in.autoDeploy = Mode{0.0f, false};
	in.toggles.push_back({"shield", Mode{1.0f, false}});
	const auto g = Build(in);
	KT1_CHECK(g.rml.find("tipaction=\"toggle_shield\"") != std::string::npos);
	KT1_CHECK(g.rml.find("tipdesc=\"Right-click this button to toggle automatic deployment.") != std::string::npos);
	KT1_CHECK(g.rml.find("tip=\"name39406\"") != std::string::npos);
}
KT1_CASE("HUD-ORDERS-RING2", "abilities, then states, known orders first, the repeat mode tile among the states; skipped orders and interceptor launches leave") {
	auto in = Base();
	in.cmds = {Of(39403), Of(MOVE_STATE, TYPE_MODE, {"1", "a", "b"}), Of(CAPTURE), Of(FIRE_STATE, TYPE_MODE), Of(115, TYPE_MODE), Of(TACTICAL), Of(-12),
		Of(39512, TYPE_MODE, {"1", "Off", "On"})};
	in.mode = [](int id) { return id == FIRE_STATE ? Mode{0.0f, false} : Mode{1.0f, false}; };
	const auto g = Build(in);
	const int ids[] = {CAPTURE, 39403, FIRE_STATE, REPEAT, 39512};   // UI-T7: the repeat order is a mode tile
	for (int i = 0; i < 5; ++i) KT1_CHECK(g.slots[RING1 + i] && g.slots[RING1 + i]->cmd->id == ids[i]);   // the move state has no tile
	KT1_CHECK(!g.slots[RING1 + 5]);
	KT1_CHECK(g.rml.find("data-name=\"Hold\" data-action=\"firestate\"><div class=\"tc\"><div class=\"ti ic-holdfire\"") != std::string::npos);
	KT1_CHECK(g.rml.find("sec-state on\" id=\"ob-12\" data-name=\"Build missiles (auto)\"") != std::string::npos);
}

KT1_CASE("HUD-ORDERS-LAUNCH", "ORD-024: the launch tile shows stored over capacity, the total of several launchers, orange at none") {
	auto in = Base();
	in.cmds = {Of(STRATEGIC)};
	in.launch = LaunchOf({{true, false, 7.0f, STRATEGIC, 8}, {true, true, 3.0f}, {false, false, 2.0f}});
	KT1_CHECK(in.launch && in.launch->count == 7);
	auto g = Build(in);
	KT1_CHECK(g.rml.find("color: #ffffff;\">7/8</div>") != std::string::npos && g.rml.find("Launch \xC2\xB7 7") != std::string::npos);
	// owner, playtest 1257 bug 24: a number for several launchers too (the original's orders.lua:906-931 shows '?')
	in.launch = LaunchOf({{true, false, 2.0f, STRATEGIC, 8}, {true, false, 0.0f, STRATEGIC, 8}, {true, false, 3.0f, STRATEGIC, 8}});
	g = Build(in);
	KT1_CHECK(g.rml.find("color: #ffffff;\">5/24</div>") != std::string::npos && g.rml.find(">?</div>") == std::string::npos);
	in.launch = LaunchOf({{true, false, 0.0f, STRATEGIC, 8}});
	g = Build(in);
	KT1_CHECK(g.rml.find("obtn r2t sec-unit disabled") != std::string::npos);
	KT1_CHECK(g.rml.find("color: #ff8a1e;\">0/8</div>") != std::string::npos);
	KT1_CHECK(!LaunchOf({{false, false, 2.0f}}));
}

KT1_CASE("HUD-ORDERS-DECK-COUNT", "dense launcher counts keep both numbers and the slash without changing the command grid") {
	namespace P = KT1::Core::HudUnitPanel;
	for (int n: {20, 25, 29, 40}) {
		const auto deck = P::ArrangeDeck(std::vector<std::string>(n, "manualfire"));
		for (const auto& tile: deck) {
			const auto full = FitDeckCount("204/204", tile.width);
			KT1_CHECK(full.split && full.text == "204/<br/>204" && full.line == 11);
			KT1_CHECK(full.font > 0 && full.font <= 11 && full.font * 41 <= tile.width * 20);
			if (n == 25) {
				KT1_CHECK(FitDeckCount("24/24", tile.width).text == "24/<br/>24");
				KT1_CHECK(!FitDeckCount("5/24", tile.width).split);
				KT1_CHECK(!FitDeckCount("0/24", tile.width).split);
			}
		}
	}
	const auto count = LaunchCount({204, 204});
	const auto narrow = FitDeckCount(count.text, 25), wide = FitDeckCount(count.text, 48);
	KT1_CHECK(narrow.split && narrow.font == 11);
	KT1_CHECK(!wide.split && wide.font == 12 && wide.line == 12 && wide.text == "204/204");
	KT1_CHECK(FitDeckCount("16000/16000", 25).text == "16000/<br/>16000");
}

KT1_CASE("HUD-ORDERS-STOCK", "mixed selection keeps independent tile counts and a combined build count") {
	auto in = Base();
	in.launch = LaunchOf({{true, false, 2, TACTICAL, 4}, {true, false, 0, STRATEGIC, 3}, {false, true, 1, 0, 1}});
	KT1_CHECK(in.launch && in.launch->Enabled(TACTICAL) && !in.launch->Enabled(STRATEGIC));
	in.cmds = {Of(TACTICAL), Of(STRATEGIC), Of(SILO_BUILD, TYPE_MODE, {"0", "Off", "On"})};
	const auto grid = Build(in);
	for (const auto* label: {"2/4", "0/3", "2/7"}) KT1_CHECK(grid.rml.find(label) != std::string::npos);
}

KT1_CASE("HUD-ORDERS-NEXT", "a click cycles a mode order; mixed goes on") {
	const auto c = Of(39512, TYPE_MODE, {"0", "a", "b", "c"});
	KT1_CHECK(NextState(c, {2.0f, false}) == 0.0f && NextState(c, {0.0f, false}) == 1.0f && NextState(c, {2.0f, true}) == 1.0f);
}

KT1_CASE("HUD-ORDERS-CYCLEFIRE", "op-19: the fire-state key cycles free, hold, ground; mixed or unknown starts at free") {
	KT1_CHECK(NextFire({1.0f, false}) == 0.0f && NextFire({0.0f, false}) == 2.0f && NextFire({2.0f, false}) == 1.0f);
	KT1_CHECK(NextFire({2.0f, true}) == 1.0f && NextFire({}) == 1.0f && NextFire({1.0f, false}, 0) == 0.0f);
	KT1_CHECK(NextFire({1.0f, false}, 2) == 0.0f && NextFire({0.0f, false}, 2) == 1.0f);
}

KT1_CASE("HUD-ORDERS-RIGHTCLICK", "op-23: a right-click flips the auto mode behind the manual-fire, dive and silo-build tiles") {
	KT1_CHECK(RightClickMode(MANUAL_FIRE) == AUTO_SHOT && RightClickMode(DIVE) == AUTO_SURFACE && RightClickMode(SILO_BUILD) == SILO_BUILD);
	KT1_CHECK(RightClickMode(MOVE) == 0 && RightClickMode(FIRE_STATE) == 0);
}

KT1_CASE("HUD-ORDERS-AUTODEPLOY", "port 13-093: the transport tile shows the carriers' auto-deploy; a right-click turns all-on off, else on") {
	KT1_CHECK(AutoDeployNext({1.0f, false}) == 0.0f && AutoDeployNext({0.0f, false}) == 1.0f && AutoDeployNext({1.0f, true}) == 1.0f
		&& AutoDeployNext({}) == 1.0f);
	auto in = Base();
	in.cmds = {Of(TRANSPORT)};
	KT1_CHECK(Build(in).rml.find("deploy-") == std::string::npos);   // no carrier selected: no mark
	in.autoDeploy = Mode{1.0f, false};
	KT1_CHECK(Build(in).rml.find("obtn r2t sec-unit deploy-on\"") != std::string::npos);
	in.autoDeploy = Mode{0.0f, true};
	KT1_CHECK(Build(in).rml.find("obtn r2t sec-unit deploy-mixed\"") != std::string::npos);
	in.autoDeploy = Mode{0.0f, false};
	KT1_CHECK(Build(in).rml.find("deploy-") == std::string::npos);
	in.cmds = {Of(MOVE)};
	in.autoDeploy = Mode{1.0f, false};
	KT1_CHECK(Build(in).rml.find("deploy-") == std::string::npos);   // only the transport tile carries it
}

KT1_CASE("HUD-ORDERS-OVERFLOW", "the last mode and transport stay addressable after command changes") {
	auto in = Base();
	in.cmds = {Of(MOVE), Of(-20), Of(0, TYPE_NEXT), Of(0, TYPE_PREV)};
	for (int id = 40000; id < 40030; ++id) in.cmds.push_back(Of(id));
	in.cmds.push_back(Of(TRANSPORT));
	in.cmds.push_back(Of(FIRE_STATE, TYPE_MODE));
	auto g = Build(in);
	KT1_CHECK(g.Size() == RING1 + 32);
	KT1_CHECK(!g.At(-1) && !g.At(g.Size()));
	KT1_CHECK(g.At(g.Size() - 1)->cmd->id == FIRE_STATE);
	KT1_CHECK(g.At(g.Size() - 2)->cmd->id == TRANSPORT);
	in.cmds = {Of(MOVE)};
	g = Build(in);
	KT1_CHECK(!g.At(POSITIONS) && !g.At(RING1) && g.At(1)->cmd->id == MOVE);
}

KT1_CASE("HUD-ORDERS-FIT", "all command and toggle hit boxes fit without overlap across resolutions and UI scales") {
	namespace P = KT1::Core::HudUnitPanel;
	for (int count: {7, 16, 35, 52, 64}) {
		std::vector<std::string> actions{"fight", "move", "attack", "patrol", "stop", "guard", "firestate"};
		actions.resize(count, "toggle_shield");
		const auto slots = P::Arrange(actions);
		KT1_CHECK(P::HasOverflow(slots) == (count > P::CAPACITY));
		for (int i = 0; i < count; ++i) {
			const int cell = slots[i];
			KT1_CHECK(P::Left(cell) >= 0 && P::Left(cell) + 40 <= 308);
			KT1_CHECK(cell < P::CAPACITY ? P::Top(cell) >= 42 && P::Top(cell) + 40 <= 132 : P::Top(cell) + 40 <= 0);
			for (int j = 0; j < i; ++j)
				KT1_CHECK(P::Left(cell) != P::Left(slots[j]) || P::Top(cell) != P::Top(slots[j]));
		}
	}
}

KT1_CASE("HUD-TEXT-LOOKUP", "language, then English, then the key; plurals and arguments") {
	using namespace KT1::Core::HudKit;
	TextTable en, de;
	en["a"].text = "one {x} {2}";
	en["n"].forms = {{"one", "{n} unit"}, {"other", "{n} units"}};
	de["a"].text = "eins {x}";
	en["fallback"].text = "English";
	const Strings s("de", de, en, false);
	KT1_CHECK(s.Plain("a") == "eins {x}" && s.Plain("fallback") == "English" && s.Plain("missing").empty());
	KT1_CHECK(s.T("n", {{"n", "-1"}}) == "-1 unit" && s.T("n", {{"n", "inf"}}) == "inf units");
	KT1_CHECK(s.T("a", {{"x", "y"}}) == "eins y" && s.T("zz") == "zz");
	KT1_CHECK(s.T("n", {{"n", "1"}}) == "1 unit" && s.T("n", {{"n", "3"}}) == "3 units");
	KT1_CHECK(Strings("en", {}, en, true).T("a", {{"x", "y"}}) == "one y {2}");
	KT1_CHECK(PluralCategory("ru", 22) == "few" && PluralCategory("ru", 11) == "many" && PluralCategory("pl", 1) == "one" && PluralCategory("fr", 1.5) == "one");
}

KT1_CASE("HUD-ORDERS-ICONS", "install actions, overflow and capability toggles retain their individual marks") {
	auto in = Base();
	in.customs = Customs({"AURA", "DRONE2", "ENG3", "PULSE", "SHIELD", "TELE"});
	for (const auto& spec: in.customs) {
		KT1_CHECK(!spec.icon.empty());
		in.cmds.push_back(Of(spec.id));
	}
	in.launch = Launch{3};
	in.cmds.push_back(Of(LOAD));
	in.cmds.push_back(Of(UNLOAD));
	in.cmds.push_back(Of(PAUSE));
	in.cmds.push_back(Of(ONOFF));
	for (const char* kind: ToggleKindList()) in.toggles.push_back({kind, {1.0f, false}});
	const auto g = Build(in);
	KT1_CHECK(!g.extra.empty());
	KT1_CHECK(g.toggleKinds.size() == ToggleKindList().size());
	for (const char* kind: ToggleKindList()) KT1_CHECK(g.rml.find(std::string("ic-toggle-") + kind) != std::string::npos);
	KT1_CHECK(g.rml.find("r2t sec-state tgl on") != std::string::npos);
	for (const char* name: {"mod-aura", "mod-drone2", "mod-eng3", "mod-pulse", "mod-shield", "mod-tele", "remove-left", "remove-right",
			"remove-back", "pauseunit", "load", "unload", "tactical", "strategiclaunch"})
		KT1_CHECK(g.rml.find(std::string("ic-") + name + '"') != std::string::npos);
	for (const char* missing: {"ic-other", "ic-command", "ic-mode", "ic-\""}) KT1_CHECK(g.rml.find(missing) == std::string::npos);
	auto live = Of(39201);
	live.action = "cmd_upgrade_eng2";
	KT1_CHECK(Icon(live, std::nullopt) == "mod-eng2");
	live.action = "cmd_upgrade_unlisted";
	KT1_CHECK(Icon(live, std::nullopt) == "upgrade");
	KT1_CHECK(Icon(Of(99999), std::nullopt) == "command");
	KT1_CHECK(Icon(Of(99999, TYPE_MODE), std::nullopt) == "mode");
}

KT1_CASE("HUD-ORDERS-UPGRADE-NAMES", "an install tile reads the upgrade's name from the texts, its id without one; the action keeps the id") {
	KT1::Core::HudKit::TextTable en, de;
	en["hud.upgrade.he_ordnance"].text = "High-Explosive Ordnance";
	en["hud.upgrade.shield"].text = "Personal Shield";
	de["hud.upgrade.shield"].text = "Schild";
	const KT1::Core::HudKit::Strings texts("de", de, en, true);
	const TextOf text = [&](const std::string& key) { return texts.Plain(key); };
	std::map<std::string, std::string> labels;
	for (const auto& spec: Customs({"HE_ORDNANCE", "NEW_ONE", "SHIELD"}, text)) labels[spec.action] = spec.label;
	KT1_CHECK(labels["cmd_upgrade_he_ordnance"] == "Install High-Explosive Ordnance");
	KT1_CHECK(labels["cmd_upgrade_shield"] == "Install Schild" && labels["cmd_upgrade_new_one"] == "Install NEW_ONE");
	KT1_CHECK(UpgradeNames("SHIELD, NEW_ONE,, HE_ORDNANCE", text) == "Schild, NEW_ONE, High-Explosive Ordnance");
	KT1_CHECK(UpgradeNames("", text).empty() && UpgradeName("SHIELD") == "SHIELD");
}

KT1_CASE("HUD-ORDERS-TOGGLE-PRESS", "OR3b: units that differ go on together, a weapon or special mode back to the first; alike they flip") {
	KT1_CHECK(TogglePress("shield", true, true) && TogglePress("intel", true, true));
	KT1_CHECK(!TogglePress("weapon", true, true) && !TogglePress("special", true, true));
	KT1_CHECK(TogglePress("weapon", false, true) && !TogglePress("weapon", true, false) && !TogglePress("shield", true, false));
}

KT1_CASE("HUD-ORDERS-MIXED", "only participating modes contribute and a disabled tile has no mixed indicator") {
	Mode mode;
	mode.Observe(0.0f);
	mode.Observe(std::nullopt);
	mode.Observe(0.0f);
	KT1_CHECK(!mode.mixed && mode.value == 0.0f);
	mode.Observe(2.0f);
	mode.Observe(0.0f);
	KT1_CHECK(mode.mixed);
	auto in = Base();
	in.mode = [mode](int) { return mode; };
	in.cmds = {Of(FIRE_STATE, TYPE_MODE)};
	KT1_CHECK(Build(in).rml.find("sec-state mixed") != std::string::npos);
	in.cmds[0].disabled = true;
	const auto disabled = Build(in).rml;
	KT1_CHECK(disabled.find("sec-state disabled") != std::string::npos);
	KT1_CHECK(disabled.find("mixed") == std::string::npos);
}

KT1_CASE("HUD-ORDERS-QUESTION-MARK", "op-12: a button whose units differ carries a question mark, no other button does") {
	const auto marks = [](const Input& in) {
		const auto rml = Build(in).rml;
		int n = 0;
		for (size_t at = rml.find(">?</div>"); at != std::string::npos; at = rml.find(">?</div>", at + 1)) ++n;
		return n;
	};
	auto in = Base();
	in.cmds = {Of(MOVE), Of(FIRE_STATE, TYPE_MODE), Of(TRANSPORT)};
	in.toggles = {{"shield", Mode{1.0f, false}}, {"intel", Mode{0.0f, false}}};
	in.autoDeploy = Mode{0.0f, false};
	KT1_CHECK_EQ(marks(in), 0);
	in.toggles[0].mode.mixed = true;
	KT1_CHECK_EQ(marks(in), 1);
	in.autoDeploy->mixed = true;
	KT1_CHECK_EQ(marks(in), 2);
	in.mode = [](int) { return Mode{0.0f, true}; };
	KT1_CHECK_EQ(marks(in), 3);
	in.cmds[1].disabled = in.cmds[2].disabled = true;
	KT1_CHECK_EQ(marks(in), 1);
}

KT1_CASE("HUD-ORDERS-DOCK-LEFT", "SF1, UI9: a left click on Dock gives the order at once; orders that need a target still ask for one") {
	KT1_CHECK(GivenAtOnce(Of(DOCK)) && GivenAtOnce(Of(STOP, TYPE_ICON)));
	KT1_CHECK(!GivenAtOnce(Of(MOVE)) && !GivenAtOnce(Of(TRANSPORT)) && !GivenAtOnce(Of(FIRE_STATE, TYPE_MODE)));
}

KT1_CASE("HUD-ORDERS-TRANSPORT-RIGHT", "op-25: a right-click on the transport tile loads the selected units, or flips a selected carrier's deployment") {
	KT1_CHECK(TransportRightClick(false) == TransportClick::Load && TransportRightClick(true) == TransportClick::Deploy);
	auto in = Base();
	in.cmds = {Of(TRANSPORT)};
	KT1_CHECK(Build(in).rml.find("load the selected units into the selected transports") != std::string::npos);
	in.autoDeploy = Mode{0.0f, false};
	KT1_CHECK(Build(in).rml.find("load the selected units") == std::string::npos);
}

KT1_CASE("HUD-ORDERS-DRONE-PLACE", "op-06: the drone button keeps the original's place, and gives way when that place is taken") {
	using namespace KT1::Core::HudUnitPanel;
	KT1_CHECK_EQ(Preferred("drone_assist"), 9);
	KT1_CHECK(Arrange({"other", "drone_assist", "reclaim"}) == std::vector<int>({7, 9, 11}));
	KT1_CHECK(Arrange({"ferry", "drone_assist"}) == std::vector<int>({9, 7}));
}

KT1_CASE("HUD-ORDERS-ICON-MODES", "selection modes, mixed state and monochrome scheme") {
	auto in = Base();
	in.accents = false;
	for (int id: {FIRE_STATE, DIVE, 135, 145}) in.cmds.push_back(Of(id, TYPE_MODE));
	for (int n = 0; n < 4; ++n) {
		in.mode = [n](int) { return Mode{static_cast<float>(n), false}; };
		const auto rml = Build(in).rml;
		KT1_CHECK(rml.find("image-color") == std::string::npos);
		KT1_CHECK(rml.find("ic-autorepair" + std::to_string(n)) != std::string::npos);
		if (n < 3) {
			const char* fire[] = {"ic-holdfire", "ic-firestate", "ic-groundfire"};
			KT1_CHECK(rml.find(fire[n]) != std::string::npos);
		}
		if (n < 2) {
			KT1_CHECK(rml.find(n ? "ic-land" : "ic-idle") != std::string::npos);
			KT1_CHECK(rml.find(n ? "ic-dive" : "ic-surface") != std::string::npos);
		}
	}
	in.mode = [](int) { return Mode{0.0f, true}; };
	const auto rml = Build(in).rml;
	KT1_CHECK(rml.find("sec-state mixed") != std::string::npos);
	KT1_CHECK(rml.find("ic-holdfire") == std::string::npos);
}

KT1_CASE("HUD-ORDERS-NO-MOVE-STATE", "audit-order-panel: the original has no movement stance, so a move-state order gives no tile") {
	auto in = Base();
	in.cmds = {Of(MOVE_STATE, TYPE_MODE, {"1", "Hold", "Roam"})};
	const auto g = Build(in);
	KT1_CHECK(!g.slots[RING1] && g.extra.empty());
	KT1_CHECK(g.rml.find("movestate") == std::string::npos && g.rml.find("Roam") == std::string::npos);
}

namespace {
bool Has(const std::string& text, const std::string& piece) { return text.find(piece) != std::string::npos; }
const Lit* LitOf(const Grid& g, const std::string& id) {
	for (const auto& l: g.lit)
		if (l.id == id) return &l;
	return nullptr;
}
std::string IdOf(const Grid& g, int order) {
	for (int i = 0; i < g.Size(); ++i)
		if (g.At(i) && g.At(i)->cmd && g.At(i)->cmd->id == order) return "ob-" + std::to_string(i + 1);
	return {};
}
}

KT1_CASE("HUD-ORDERS-GLOW", "ORD-008, 022: a hover glow pulses up to its peak and back; a ready tile starts bright and wide; an auto one is slow") {
	KT1_CHECK(Wave(0.0f, 2.0f) == 0.0f && Wave(1.0f, 2.0f) == 1.0f && Wave(0.5f, 2.0f) == 0.5f && Wave(2.5f, 2.0f) == 0.5f);
	KT1_CHECK(Wave(-1.0f, 2.0f) == 0.0f && Wave(1.0f, 0.0f) == 0.0f);
	KT1_CHECK(GlowOf({}).alpha == 0.0f);
	KT1_CHECK(GlowOf({0.0f}).alpha == 0.0f && std::fabs(GlowOf({HOVER_PEAK / HOVER_RATE}).alpha - HOVER_PEAK) < 1e-4f);
	const auto lit = GlowOf({-1.0f, 0.0f});
	KT1_CHECK(lit.alpha == READY_PEAK && lit.scale == 1.0f + READY_GROW && !lit.automatic);
	const auto low = GlowOf({-1.0f, 0.5f});
	KT1_CHECK(low.alpha < 1e-4f && low.scale < 1.001f);
	KT1_CHECK(RingSize(0, lit) > RingSize(0, low) && RingSize(2, low) == GLOW_RINGS[2]);
	const auto building = GlowOf({-1.0f, -1.0f, AUTO_PEAK / AUTO_RATE});
	KT1_CHECK(std::fabs(building.alpha - AUTO_PEAK) < 1e-4f && building.automatic && building.scale == 1.0f);
	KT1_CHECK(RingColour({}) == "#a8dcff00" && RingColour({1.0f, 1.0f, false}) == "#a8dcff80" && RingColour(building) != RingColour(lit));
}

KT1_CASE("HUD-ORDERS-OVERCHARGE", "ORD-021 to 023: the special shot pulses only while it can be given, and carries its auto mark either way") {
	auto in = Base();
	in.cmds = {Of(MANUAL_FIRE)};
	in.autoShot = Mode{0.0f, false};
	auto g = Build(in);
	const auto id = IdOf(g, MANUAL_FIRE);
	KT1_CHECK(LitOf(g, id) && LitOf(g, id)->ready && !Has(g.rml, "acast") && Has(g.rml, "og-" + id + "-0"));
	in.autoShot = Mode{1.0f, false};
	KT1_CHECK(Has(Build(in).rml, "acast"));
	in.cmds[0].disabled = true;   // short of energy, or the gun paused or reloading: the rule greys it
	g = Build(in);
	KT1_CHECK(!LitOf(g, id) && Has(g.rml, "acast") && Has(g.rml, "sec-unit disabled"));
	in.autoShot = Mode{1.0f, true};
	KT1_CHECK(!Has(Build(in).rml, "acast"));
	in.cmds[0].disabled = false;
	in.autoShot.reset();   // another unit's manual weapon: no overcharge pulse
	KT1_CHECK(!LitOf(Build(in), id)->ready);
}

KT1_CASE("HUD-ORDERS-AUTO-TILES", "ORD-025, 026: the build and dive tiles mark and pulse while their auto mode is on") {
	auto in = Base();
	in.cmds = {Of(SILO_BUILD, TYPE_MODE, {"0", "Off", "On"}), Of(DIVE, TYPE_MODE)};
	auto g = Build(in);
	KT1_CHECK(!Has(g.rml, "acast") && !LitOf(g, IdOf(g, SILO_BUILD))->autoOn && !LitOf(g, IdOf(g, DIVE))->autoOn);
	in.mode = [](int id) { return Mode{id == SILO_BUILD ? 1.0f : 0.0f, false}; };
	in.autoSurface = Mode{1.0f, false};
	g = Build(in);
	KT1_CHECK(Has(g.rml, "acast") && LitOf(g, IdOf(g, SILO_BUILD))->autoOn && LitOf(g, IdOf(g, DIVE))->autoOn);
	KT1_CHECK(SILO_QUEUE_ONE == KT1::Core::Silo::BUILD_QUEUE_ONE);
}

KT1_CASE("HUD-ORDERS-FIRE-POPUP", "ORD-019: the popup lists return fire, hold ground, hold fire (faf-re luaH_mainposition on orders.lua retaliateStateInfo)") {
	const char* names[] = {"hold", "free", "ground"};
	std::string order;
	for (const int i: FIRE_POPUP) order += std::string(names[i]) + " ";
	KT1_CHECK_EQ(order, std::string("free ground hold "));
}

KT1_CASE("HUD-ORDERS-DRONES", "ORD-034: a tile for each of a lone station's two drones, one for several; selected drones lead to their stations") {
	namespace P = KT1::Core::HudUnitPanel;
	auto tiles = DroneTiles({{5, {11, 12}, 1.0f}}, false);
	KT1_CHECK(tiles.size() == 2 && tiles[0].select == std::vector<int>{11} && tiles[1].select == std::vector<int>{12});
	KT1_CHECK(tiles[1].stations == std::vector<int>{5} && IsOn(tiles[0].mode));
	KT1_CHECK(DroneTiles({{5, {11}, 1.0f}}, false).size() == 1 && DroneTiles({{5, {}, 1.0f}}, false).empty() && DroneTiles({}, true).empty());
	tiles = DroneTiles({{5, {11, 12}, 1.0f}, {6, {13}, 0.0f}}, false);
	KT1_CHECK(tiles.size() == 1 && tiles[0].select == (std::vector<int>{11, 12, 13}) && tiles[0].stations == (std::vector<int>{5, 6}));
	KT1_CHECK(tiles[0].mode.mixed && AutoDeployNext(tiles[0].mode) == 1.0f);
	tiles = DroneTiles({{5, {}, 0.0f}}, true);
	KT1_CHECK(tiles.size() == 1 && tiles[0].select == std::vector<int>{5} && AutoDeployNext(tiles[0].mode) == 1.0f);

	auto in = Base();
	in.drones = DroneTiles({{5, {11, 12}, 1.0f}}, false);
	auto g = Build(in);
	KT1_CHECK(g.slots[RING1] && g.slots[RING1]->drone == 0 && g.slots[RING1 + 1] && g.slots[RING1 + 1]->drone == 1);
	KT1_CHECK(Has(g.rml, "data-action=\"drone_assist_2\"") && Has(g.rml, "tipaction=\"drone_assist\"") && Has(g.rml, "acast"));
	KT1_CHECK(P::Preferred("drone_assist") == 9 && P::Preferred("drone_assist_2") == 10);
	in.drones = DroneTiles({{5, {11}, 1.0f}, {6, {13}, 0.0f}}, false);
	g = Build(in);
	KT1_CHECK(Has(g.rml, "sec-unit mixed") && Has(g.rml, ">?</div>") && !Has(g.rml, "acast"));
}
