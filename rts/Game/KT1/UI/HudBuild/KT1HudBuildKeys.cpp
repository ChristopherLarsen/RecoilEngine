/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U07: the build panel's keys and the widget's events.

#include "KT1HudBuild.h"
#include <algorithm>

#include "lib/lua/include/LuaInclude.h"

namespace KT1 {

namespace B = Core::HudBuild;
namespace M = HudMatch;
namespace U = HudUnits;
using Core::HudKit::Fmt;
using HudKit::Class;

bool HudBuild::Live(bool blocked) const {
	return (keys == Keys::Items || keys == Keys::Tiers) && shown && !hidden && !blocked && !M::Selection().empty();
}
void HudBuild::MarkKeys() {
	const bool live = Live(textOrModal);
	if (live != liveShown) {
		liveShown = live;
		Class("hud", "gridkeys", live);
	}
	const bool on = keys != Keys::Off;
	if (on == keysShown) return;
	keysShown = on;
	Class("hud", "bkeys", on);
	if (deck == Deck::Builder) dirty = true;      // the submenu follows the mode
}
bool HudBuild::BuildKeys() {
	if (hidden || M::Selection().empty() || !shown || !OpenType(B::BUILD)) return false;
	keys = ProfileString("buildkeyscheme") == "ours" ? Keys::Types : Keys::Tiers;   // REQ BATCH4 #12: the original starts at the tier
	if (keys == Keys::Types && deck == Deck::Factory) keys = Keys::Items;   // the tier is open: the letters are its units
	return true;
}
bool HudBuild::OpenType(int t) {
	if (!B::TypeUsable(usable, t)) return false;
	if (type == t) return true;
	HideDetail();
	if (t == B::SELECTION) keys = Keys::Off;
	type = t;
	tier.reset();
	firstCell = 0;
	dirty = true;
	return true;
}
bool HudBuild::OpenTier(int t) {
	if (!type || type == B::SELECTION || t < 0 || t >= B::TIERS || usable[*type][t] == 0) return false;
	tier = t;
	firstCell = 0;
	dirty = true;
	return true;
}
void HudBuild::NextType() {
	if (!shown || hidden || M::Selection().empty()) return;
	const int from = type.value_or(-1);
	for (int k = 1; k <= B::TYPES; ++k) if (OpenType((from + k) % B::TYPES)) return;
}
bool HudBuild::PickItem(int n, bool shift) {      // the n-th cell of the shown page; keys go off after a pick unless Shift is held
	const int i = firstCell + n;
	if ((deck != Deck::Builder && n > barSize) || n < 1 || i > static_cast<int>(cells.size()) || cells[i - 1].kind == Item::Kind::Arrow) return false;
	ClickItem(Item(cells[i - 1]), 0, 0);
	if (!shift) keys = Keys::Off;
	return true;
}
void HudBuild::Number(int d, bool shift) {
	if (keys == Keys::Types) {
		if (d < 1 || d > B::TYPES) return;
		if (OpenType(d - 1)) keys = type == B::SELECTION ? Keys::Off : Keys::Tiers;
		else Denied();
	} else if (keys == Keys::Tiers) {
		if (d < 1 || d > B::TIERS) return;
		if (OpenTier(d - 1)) keys = Keys::Items;
		else Denied();
	} else if (d >= 1) {
		if (dirty) Rebuild();
		if (!PickItem(d, shift)) Denied();
	}
}
void HudBuild::TurnPage(int d) {
	ScrollChoices(d * barSize);
}
void HudBuild::ScrollChoices(int delta) {
	firstCell = std::clamp(firstCell + delta, 0, lastStart);
	dirty = true;
}
// PARITY: lua.nx2:lua/ui/game/buildmode.lua:49-151 (OR14): 1 to 5 the tier, a letter the item, U the upgrade, Tab the repeat; the
// mode stays open after a pick; B, Escape and a refused key leave it. many: Shift, Ctrl or Alt held, five of a factory's unit
bool HudBuild::OriginalKey(int key, bool many) {
	constexpr int ESCAPE = 27, TAB = 9;           // DESIGN: SDL key codes
	if (key == ESCAPE || key == TAB) {
		if (key == TAB) ToggleRepeat();
		else keys = Keys::Off;
		MarkKeys();
		return true;
	}
	const bool digit = key >= '0' && key <= '9', letter = key >= 'a' && key <= 'z';
	if (!digit && !letter) return false;
	const auto got = B::Original(static_cast<char>(key));
	if (!got) return true;
	if (got->off) {
		keys = Keys::Off;
	} else if (got->tier > 0) {
		if (OpenTier(got->tier - 1)) keys = Keys::Items;
		else Refuse();
	} else {
		std::vector<const U::Def*> kinds;
		for (const int u: M::Selection()) kinds.push_back(U::Of(L, u));
		if (!B::OneKind(kinds)) {
			Refuse();
			MarkKeys();
			return true;
		}
		if (dirty) Rebuild();
		if (key == B::UPGRADE_LETTER) {
			if (!UpgradeKey()) Refuse();
			MarkKeys();
			return true;
		}
		keys = Keys::Items;
		const auto letters = Letters(cells);   // OR14: the item's own letter, in the whole tier
		const auto at = std::find(letters.begin(), letters.end(), static_cast<char>(key));
		if (at != letters.end()) {
			ClickItem(Item(cells[static_cast<size_t>(at - letters.begin())]), 0, many ? B::StepOf(M::ModOption("hud_queue_step")) : 1);
		} else Refuse();
	}
	MarkKeys();
	return true;
}
bool HudBuild::Key(int key, bool ctrl, bool alt, bool shift, bool blocked) {
	constexpr int ESCAPE = 27;                    // DESIGN: SDL key code
	if (keys == Keys::Off) return false;
	if (hidden || blocked || M::Selection().empty()) {
		keys = Keys::Off;
		return false;
	}
	const bool original = ProfileString("buildkeyscheme") != "ours";
	if (original && key != '[' && key != ']') return OriginalKey(key, ctrl || alt || shift);
	if (key == ESCAPE) {                          // an armed placement first, then one level up
		if (U::ActiveCommand()) return false;
		keys = keys == Keys::Items ? Keys::Tiers : keys == Keys::Tiers ? Keys::Types : Keys::Off;
		if (deck == Deck::Factory) keys = Keys::Off;
		if (deck == Deck::Builder && keys == Keys::Tiers) { keys = Keys::Types; group = -1; dirty = true; }
		MarkKeys();
		return true;
	}
	if (ctrl || alt) return false;
	if (key == '[' || key == ']') {
		TurnPage(key == '[' ? -1 : 1);
		return true;
	}
	const bool letter = key >= 'a' && key <= 'z';
	if (key >= '0' && key <= '9' && !shift) {     // a digit never reaches the group keys while build keys are on
		Number(key - '0', false);
		MarkKeys();
		return true;
	}
	if (key == 'b') {                             // B again: off
		keys = Keys::Off;
		MarkKeys();
		return true;
	}
	if (keys == Keys::Tiers) return letter;       // the order keys are paused
	const auto letters = deck == Deck::Builder ? (keys == Keys::Types ? B::GROUP_KEYS : B::ITEM_KEYS) : B::KEYS;
	const auto place = letter ? letters.find(static_cast<char>(key)) : std::string_view::npos;
	if (place == std::string_view::npos) return letter;
	if (keys == Keys::Types && deck == Deck::Builder) {
		if (groupUsable[place]) {
			OpenGroup(static_cast<int>(place));
			keys = Keys::Items;
			if (dirty) Rebuild();
		} else Denied();
	} else if (keys == Keys::Types) {
		if (place < static_cast<size_t>(B::TYPES) && OpenType(static_cast<int>(place)) && type != B::SELECTION) keys = Keys::Items;
	} else if (Live(blocked)) {
		PickItem(static_cast<int>(place) + 1, shift);
	}
	MarkKeys();
	return true;
}

// the save widget's table, packed: "tier|unit:type=tier;..."
std::string HudBuild::Save() const {
	std::string out = tier ? std::to_string(*tier + 1) : std::string();
	out += "|";
	for (const auto& [unit, types]: commanderTier)
		for (const auto& [ty, tr]: types) out += Fmt("%d:%s=%d;", unit, B::TYPE_ID[ty], tr + 1);
	return out;
}
void HudBuild::Load(const std::string& packed) {
	commanderTier.clear();
	tier.reset();
	dirty = true;
	const auto bar = packed.find('|');
	if (bar == std::string::npos) return;
	if (const int t = std::atoi(packed.substr(0, bar).c_str()); t >= 1 && t <= B::TIERS) tier = t - 1;
	for (size_t at = bar + 1; at < packed.size();) {
		const auto end = std::min(packed.find(';', at), packed.size());
		const auto row = packed.substr(at, end - at);
		at = end + 1;
		const auto colon = row.find(':'), equals = row.find('=');
		if (colon == std::string::npos || equals == std::string::npos) continue;
		const int tr = std::atoi(row.substr(equals + 1).c_str());
		const auto category = row.substr(colon + 1, equals - colon - 1);
		if (tr < 1 || tr > B::TIERS) continue;
		if (category == B::TYPE_ID[B::BUILD] || category == "buildings")
			commanderTier[std::atoi(row.c_str())][B::BUILD] = tr - 1;
	}
}

void HudBuild::Layout() {
	Taken();
	for (const char* id: {"build", "detail", "cyclepv", "build-queue"}) if (auto* e = HudKit::El(id)) e->RemoveAttribute("style");
	dragging = false;
	Class("hud", "placing-drag", false);
	Class("build-foot", "hidden", false);
	Class("build-tabs", "icons", false);
}

void HudBuild::SetFilter() {                      // the allowed definitions, comma-separated; none: no filter
	filter.reset();
	firstCell = 0;
	dirty = true;
	if (ArgNil(0)) return;
	filter.emplace();
	const auto list = ArgString(0);
	for (size_t at = 0; at < list.size();) {
		const auto end = std::min(list.find(',', at), list.size());
		filter->insert(std::atoi(list.substr(at, end - at).c_str()));
		at = end + 1;
	}
}

// canSaveQueue, then label, count and icon of each template
void HudBuild::SetTemplates() {
	constexpr int FIELDS = 3;                     // DESIGN: fields a row
	std::vector<Template> list;
	for (int i = 1; !ArgNil(i); i += FIELDS) {
		Template t;
		t.label = ArgString(i);
		t.count = static_cast<int>(ArgNumber(i + 1));
		t.icon = static_cast<int>(ArgNumber(i + 2));   // DESIGN: field places
		list.push_back(std::move(t));
	}
	const auto same = [](const Template& a, const Template& b) { return a.label == b.label && a.count == b.count && a.icon == b.icon; };
	const bool changed = canSaveQueue != ArgBool(0) || !std::equal(list.begin(), list.end(), templates.begin(), templates.end(), same);
	templates = std::move(list);
	canSaveQueue = ArgBool(0);
	answered = answered || changed;
}

void HudBuild::Answer() {                         // the question's key, then the answer's parts
	constexpr int PARTS = 3;                      // DESIGN: at most three parts
	auto& parts = answers[ArgString(0)];
	parts.clear();
	for (int i = 1; i <= PARTS; ++i) parts.push_back(ArgString(i));
	answered = true;
}
void HudBuild::Answered() {                       // after the questions of one call: the same frame shows the answers
	if (!answered) return;
	answered = false;
	Rebuild();
	if (detail && cardDef != nullptr) ShowDetail(*cardDef, cardBuilder, std::string(cardWhy), cardFrom);
}

int HudBuild::Query(const std::string& name) {    // what still-Lua parts and the checks read
	if (name == "tier") {                         // "T": the template keys live
		if (type == B::BUILD && tier == B::TEMPLATES) lua_pushstring(L, "T");
		else if (type == B::BUILD && tier) lua_pushstring(L, std::to_string(*tier + 1).c_str());
		else lua_pushnil(L);
	} else if (name == "type") {
		if (type) lua_pushstring(L, B::TYPE_ID[*type]);
		else lua_pushnil(L);
	} else if (name == "keymode") {
		if (keys == Keys::Off) lua_pushnil(L);
		else lua_pushstring(L, keys == Keys::Types ? "cats" : keys == Keys::Tiers ? "tiers" : "items");
	} else if (name == "page") {
		lua_pushinteger(L, firstCell / barSize + 1);
	} else if (name == "key") {
		constexpr int BLOCKED = 4;                // DESIGN: the last argument's place
		lua_pushboolean(L, Key(static_cast<int>(ArgNumber(0)), ArgBool(1), ArgBool(2), ArgBool(BLOCKED - 1), ArgBool(BLOCKED)));   // DESIGN: argument places
	} else if (name == "buildkeys") {
		lua_pushboolean(L, BuildKeys());
		MarkKeys();
	} else if (name == "settier") {
		lua_pushboolean(L, OpenTier(static_cast<int>(ArgNumber(0)) - 1));
	} else if (name == "save") {
		const auto text = Save();
		lua_pushlstring(L, text.data(), text.size());
	} else return 0;
	return 1;
}

HudKit::Entry HudBuild::Doors() const {
	return {-70, {   // DESIGN: the widget's layer
		{"lua", "build", ""},
		{"take", "buildtables", ""},
		{"step", "", "", {"hudPlacement.Dragging", "textFocus", "hudModal.Top"}},
		{"on", "selection", "selection"},
		{"on", "hidden", "dirty"},
		{"on", "layout", "layout"},
		{"intercept", "buildgrid", "gridkey", {"textFocus", "hudModal.Top"}},
		{"action", "buildkeys", "buildkeys"},
		{"action", "repeat", "repeat"},
		{"action", "pauseunit", "pause"},
		{"action", "pauseproduction", "pauseproduction"},
		{"action", "resumeproduction", "resumeproduction"},
		{"action", "viewcycle", "viewcycle"},
		{"callin", "CommandsChanged", "dirty"},
		{"callin", "UnitCommand", "unit"},
		{"callin", "UnitCmdDone", "finishedorder"},
		{"callin", "UnitFinished", "unit"},
		{"callin", "ViewResize", "dirty"},
		{"api", "hudBuild.Tier", "tier"},
		{"api", "hudBuild.SetTier", "settier"},
		{"api", "hudBuild.Type", "type"},
		{"api", "hudBuild.Category", "type"},
		{"api", "hudBuild.Dirty", "dirty"},
		{"api", "hudBuild.ClickCell", "click"},
		{"api", "hudBuild.SetCategory", "settype"},
		{"api", "hudBuild.BuildKeys", "buildkeys"},
		{"api", "hudBuild.KeyMode", "keymode"},
		{"api", "hudBuild.ToggleRepeat", "repeat"},
		{"api", "hudBuild.TogglePause", "pause"},
		{"api", "hudBuild.HoverCell", "hover"},
		{"api", "hudBuild.HideDetail", "hide"},
		{"api", "hudBuild.Refresh", "refresh"},
		{"api", "hudBuild.OrderUpgrade", "upgrade"},
		{"api", "hudBuild.Page", "page"},
		{"api", "hudBuild.SetPage", "setpage"},
	}};
}

int HudBuild::Event(const std::string& name) {
	if (name == "dirty") dirty = true;
	else if (name == "selection") SelectionChanged();
	else if (name == "unit") dirty = dirty || U::Selected(static_cast<int>(ArgNumber(0)));
	else if (name == "finishedorder") {
		const int id = static_cast<int>(ArgNumber(3)); // DESIGN: UnitCmdDone(unit, def, team, command, ...)
		if (B::SlotInstall(id) || B::SlotRemoval(id)) dirty = dirty || U::Selected(static_cast<int>(ArgNumber(0)));
	}
	else if (name == "layout") Layout();
	else if (name == "repeat") ToggleRepeat();
	else if (name == "pause") TogglePause();
	else if (name == "pauseproduction") TogglePause(Core::HudBuild::PauseMode::Pause);
	else if (name == "resumeproduction") TogglePause(Core::HudBuild::PauseMode::Resume);
	else if (name == "viewcycle") NextType();
	else if (name == "answer") Answer();
	else if (name == "answered") Answered();
	else if (name == "templates") SetTemplates();
	else if (name == "filter") SetFilter();
	else if (name == "replace") Replace(ArgString(0));
	else if (name == "load") Load(ArgString(0));
	else if (name == "refresh") Rebuild();
	else if (name == "gridkey") {                 // a text field or a dialog has the keys; the key
		const auto mods = U::Keys();
		lua_pushboolean(L, Key(static_cast<int>(ArgNumber(2)), mods.ctrl, mods.alt, mods.shift, ArgBool(0) || ArgBool(1)));   // DESIGN: argument place
		return 1;
	} else if (name == "hover") HoverCell(static_cast<int>(ArgNumber(0)));
	else if (name == "hide") HideDetail();
	else if (name == "upgrade") Upgrade(ArgString(0));
	else if (name == "upgrades") {                // name, slot, requires, kind, effect, work, mass, energy, shield, rate each, sorted by name
		upgrades.all.clear();
		constexpr int FIELDS = B::UPGRADE_FIELDS;
		for (int i = 0; !ArgNil(i); i += FIELDS) {
			Core::HudBuild::Upgrade u{ArgString(i), ArgString(i + 1), ArgString(i + 2), ArgString(i + 3), ArgString(i + 4)};   // DESIGN: field places
			u.work = ArgNumber(i + 5);
			u.mass = ArgNumber(i + 6);
			u.energy = ArgNumber(i + 7);
			u.shield = ArgNumber(i + 8);
			u.rate = ArgNumber(i + 9);
			upgrades.all.push_back(std::move(u));
		}
		NameUpgrades();
	} else if (name == "unitupgrades") {          // leaf 17-009: a unit code, then its upgrades as "upgrades" has them
		constexpr int FIELDS = B::UPGRADE_FIELDS;
		auto& set = unitUpgrades[ArgString(0)];
		set.all.clear();
		for (int i = 1; !ArgNil(i); i += FIELDS) {
			Core::HudBuild::Upgrade u{ArgString(i), ArgString(i + 1), ArgString(i + 2), ArgString(i + 3), ArgString(i + 4)};   // DESIGN: field places
			u.work = ArgNumber(i + 5);
			u.mass = ArgNumber(i + 6);
			u.energy = ArgNumber(i + 7);
			u.shield = ArgNumber(i + 8);
			u.rate = ArgNumber(i + 9);
			set.all.push_back(std::move(u));
		}
		NameUpgrades();
		dirty = true;
	} else if (name == "values") {
		values.commandRegen = ArgNumber(0);
		values.reqWater = ArgBool(1);
	} else if (name == "decorated") {
		decorated = ArgBool(0);
		answers.clear();
		asked.clear();
		lastGrid.reset();
		dirty = true;
	} else if (name == "settype") {
		const auto id = ArgString(0);
		if (id == "units" || id == "buildings") OpenType(B::BUILD);
		else if (id == "other") {
			if (!OpenType(B::UPGRADES) && OpenType(B::BUILD)) OpenTier(B::TEMPLATES);
		} else for (int t = 0; t < B::TYPES; ++t) if (id == B::TYPE_ID[t]) OpenType(t);
		firstCell = 0;
		dirty = true;
	} else if (name == "setpage") {
		firstCell = (static_cast<int>(ArgNumber(0)) - 1) * barSize;
		Rebuild();
	} else if (name == "click") {
		const int i = static_cast<int>(ArgNumber(0));
		if (i >= 1 && i <= static_cast<int>(cells.size())) ClickItem(Item(cells[i - 1]), static_cast<int>(ArgNumber(1)), static_cast<int>(ArgNumber(2)));   // DESIGN: argument places
	} else return Query(name);
	return 0;
}

} // namespace KT1
