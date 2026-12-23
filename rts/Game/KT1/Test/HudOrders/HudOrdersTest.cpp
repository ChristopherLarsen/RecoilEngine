/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudUnitPanel/Tiles.h"
#include "Game/KT1/Core/HudKit/Strings.h"
#include "Game/KT1/Core/HudOrders/Grid.h"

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
	KT1_CHECK(orders.Supports(MOVE) && orders.Supports(FERRY) && orders.Supports(FIRE_STATE));
	orders.Offer("", [](int id) { return id == RECLAIM; });
	KT1_CHECK(orders.Supports(RECLAIM) && !orders.Supports(PATROL));
	orders.Offer("patrol,fire_state", [](int) { return true; });
	KT1_CHECK(orders.Supports(PATROL) && orders.Supports(FIRE_STATE));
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
	KT1_CHECK(g.rml.find("sec-state on\" id=\"ob-12\" data-name=\"On\"") != std::string::npos);
}

KT1_CASE("HUD-ORDERS-LAUNCH", "the launch tile shows its missiles as pips and is off without one") {
	auto in = Base();
	in.cmds = {Of(STRATEGIC)};
	in.launch = LaunchOf({{true, false, 7.0f}, {true, true, 3.0f}, {false, false, 2.0f}});
	KT1_CHECK(in.launch && in.launch->count == 7);
	auto g = Build(in);
	size_t pips = 0;
	for (size_t at = 0; (at = g.rml.find("<span", at)) != std::string::npos; ++at) ++pips;
	KT1_CHECK(pips == PIP_CAP && g.rml.find("Launch \xC2\xB7 7") != std::string::npos);
	in.launch = Launch{};
	KT1_CHECK(Build(in).rml.find("obtn r2t sec-unit disabled") != std::string::npos);
	KT1_CHECK(!LaunchOf({{false, false, 2.0f}}));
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
