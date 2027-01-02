/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Every key shown on an order button, pressed: with the game's own key table, its presets and keys the player has changed.

#include "../KT1CaseLoader.h"
#include "Game/KT1/Core/HudBuild/Menu.h"
#include "Game/KT1/Core/HudOrders/Grid.h"
#include "Game/KT1/Core/Input/ActionList.h"

#include <map>
#include <set>

using namespace KT1::Core;
using HudActions::KeyMap;
using HudActions::Specs;

namespace {
std::string Str(simdjson::dom::element e) { return std::string(std::string_view(e)); }
std::string Str(simdjson::dom::element e, const char* key) {
	std::string_view text;
	return e[key].get(text) == simdjson::SUCCESS ? std::string(text) : std::string();
}
Specs List(simdjson::dom::element e) {
	Specs out;
	for (const auto k: simdjson::dom::array(e)) out.push_back(Str(k));
	return out;
}
std::map<std::string, Specs> Lists(simdjson::dom::element e) {
	std::map<std::string, Specs> out;
	for (const auto [key, value]: simdjson::dom::object(e)) out[std::string(key)] = List(value);
	return out;
}

struct Game {
	KeyMap map;
	std::map<std::string, std::map<std::string, Specs>> presets;
};
Game Load() {
	Game out;
	Input::ActionParts parts;
	simdjson::dom::parser a, b;
	const auto keys = KT1::Test::GameTable(a, "gamedata/input_actions"), groups = KT1::Test::GameTable(b, "design/ui/build_groups");
	for (const auto x: simdjson::dom::array(keys["action"])) parts.table.push_back({Str(x, "id"), Str(x, "cat"), Str(x, "engine"), Str(x, "desc"), List(x["keys"])});
	for (const auto x: simdjson::dom::array(groups["groups"])) parts.groups.push_back({Str(x, "id"), Str(x, "key"), Str(x, "label"), Str(x, "action")});
	parts.specialKeys = Lists(keys["special_keys"]);
	parts.unboundKeys = Lists(keys["unbound_keys"]);
	parts.specials = Input::SpecialOrders({"gun", "shield"});
	Input::IncludePanelActions(parts);
	out.map.actions = Input::ActionList(parts);
	for (const auto [name, keyed]: simdjson::dom::object(keys["preset"])) out.presets[std::string(name)] = Lists(keyed);
	return out;
}

// what the press of a shown key does: an action of the HUD first, else the engine's order
struct Press { std::string hud, engine; };
struct Presses {
	KeyMap& map;
	std::map<std::string, std::string> engine;
	explicit Presses(KeyMap& m): map(m) {
		for (const auto& line: map.Build()) {
			const auto at = line.find(' '), next = line.find(' ', at + 1);
			const auto key = HudKit::Lower(line.substr(at + 1, next == std::string::npos ? next : next - at - 1));
			if (line.starts_with("unbindkeyset ")) engine.erase(key);
			else engine[key] = line.substr(next + 1);
		}
	}
	Press Of(const std::string& spec) const {
		const auto p = HudActions::Parse(spec);
		const auto hud = map.Pressed(p.code, p.mods, 0);
		if (!hud.empty()) return {hud.front(), {}};
		const auto at = engine.find(spec);
		return {{}, at == engine.end() ? std::string() : at->second};
	}
};

// every tile the order grid can show, with the key on it: action -> key
std::vector<std::pair<std::string, std::string>> Tiles(const KeyMap& map) {
	using namespace HudOrders;
	KT1::Core::HudOrders::Input in;
	in.customs = Customs({"gun", "shield"});
	for (const auto& s: Basic()) in.cmds.push_back({s.id, 10, false, s.label, s.action, {}});
	for (const auto& s: Extra()) in.cmds.push_back({s.id, s.state ? TYPE_MODE : 10, false, s.label, s.action, {"0", "Off", "On"}});
	for (const auto& s: in.customs) {
		if (s.id == DRONE_ASSIST || std::ranges::any_of(in.cmds, [&](const Cmd& c) { return c.id == s.id; })) continue;   // a drone has its own tile
		in.cmds.push_back({s.id, 10, false, s.label, s.action, {}});
	}
	in.launch = Launch{};
	in.mode = [](int) { return Mode{0.0f, false}; };
	in.fire = {"Hold", "Free", "Ground"};
	in.mobile = true;
	in.drones = {DroneTile{}};
	for (const char* kind: ToggleKindList()) in.toggles.push_back({kind, Mode{0.0f, false}});
	in.letter = [&](const std::string& action) { const auto keys = map.Keys(action); return keys.empty() ? std::string() : keys.front(); };
	const auto rml = Build(in).rml;
	std::vector<std::pair<std::string, std::string>> out;
	const std::string name = "data-action=\"", key = "<div class=\"tk\">";
	for (size_t at = 0; (at = rml.find(name, at)) != std::string::npos;) {
		at += name.size();
		const auto action = rml.substr(at, rml.find('"', at) - at);
		const auto next = rml.find(name, at), shown = rml.find(key, at);
		std::string text;
		if (shown < next) text = rml.substr(shown + key.size(), rml.find('<', shown + key.size()) - shown - key.size());
		for (const auto& [from, to]: {std::pair{"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&#39;", "'"}})
			for (size_t p; (p = text.find(from)) != std::string::npos;) text.replace(p, std::string(from).size(), to);
		out.push_back({action, text});
	}
	return out;
}
// the button's click is the HUD's own work, so the key must be too; an engine key would do something else
const std::set<std::string> HUD_CLICKS{"stop", "pauseunit", "repeat", "dock", "silobuild"};

bool Does(const std::string& action, const Press& press) {
	if (action == "firestate" && (press.hud == "cycle_firestate" || press.engine == "firestate")) return true;
	if (HUD_CLICKS.contains(action) || action.starts_with("toggle_")) return press.hud == action;
	return press.hud.empty() && press.engine == (action == "autosurface" ? "auto_surface" : action);
}
// the first tile whose key does something else; empty: none
std::string Wrong(KeyMap& map, int* shown = nullptr) {
	const Presses presses(map);
	for (const auto& [action, key]: Tiles(map)) {
		if (key.empty()) continue;
		if (shown != nullptr) ++*shown;
		const auto got = presses.Of(key);
		if (!Does(action, got)) return action + " shows " + key + ", which does " + (got.hud.empty() ? got.engine.empty() ? "nothing" : got.engine : got.hud);
	}
	return {};
}
} // namespace

KT1_CASE("HUD-ORDER-KEYS-DEFAULT", "every key on an order button does that order: the game's keys and each preset") {
	auto game = Load();
	int shown = 0;
	KT1_CHECK_EQ(Wrong(game.map, &shown), std::string());
	KT1_CHECK_MSG(shown >= 14, "only " + std::to_string(shown) + " keys shown");   // DESIGN: the orders with a default key
	KT1_CHECK(game.presets.size() >= 2);
	for (const auto& [name, keys]: game.presets) {
		game.map.overrides = keys;
		KT1_CHECK_EQ(name + ": " + Wrong(game.map), name + ": ");
	}
}

KT1_CASE("HUD-ORDER-KEYS-CHANGED", "and still does after the player gives it a new key, takes another action's key, or swaps two") {
	auto game = Load();
	auto& map = game.map;
	std::set<std::string> tiles;
	for (const auto& [action, key]: Tiles(map)) tiles.insert(action);
	KT1_CHECK(tiles.size() > 30);                        // DESIGN: the grid's tiles and the nine switches
	for (const auto& id: tiles) {
		if (map.Find(id) == nullptr) continue;           // no key slot, so no key is ever shown
		for (const char* key: {"f12", "ctrl+shift+y", "alt+'"}) {
			map.overrides.clear();
			map.SetKeys(id, {key});
			KT1_CHECK_EQ(id + " on " + key + ": " + Wrong(map), id + " on " + key + ": ");
		}
		for (const auto& other: map.actions) {
			if (other.id == id || other.keys.empty()) continue;
			map.overrides.clear();
			map.SetKeys(id, {other.keys.front()});
			KT1_CHECK_EQ(id + " takes " + other.id + ": " + Wrong(map), id + " takes " + other.id + ": ");
			map.overrides.clear();
			map.Swap(id, other.id);
			KT1_CHECK_EQ(id + " swaps " + other.id + ": " + Wrong(map), id + " swaps " + other.id + ": ");
		}
	}
}

KT1_CASE("HUD-ORDER-KEYS-SAVED", "a key file from before an update: the player's key stays his, the new default gives way") {
	auto game = Load();
	game.map.overrides = {{"reclaim", {"d"}}, {"move", {"["}}};   // dive and the fire state have these by default
	game.map.GiveWay();
	KT1_CHECK_EQ(Wrong(game.map), std::string());
	KT1_CHECK(game.map.Keys("reclaim") == Specs{"d"} && game.map.Keys("move") == Specs{"["} && game.map.Keys("dive").empty());
}

KT1_CASE("HUD-ORDER-KEYS-PAUSE", "the pause key holds what the pause button holds: a missile launcher too; repeat shows for factories alone") {
	HudBuild::Def launcher, tower;
	launcher.params["spc_silo_kind"] = "tactical";
	KT1_CHECK(HudBuild::PauseKeyHolds(launcher) && !HudBuild::Pausable(launcher) && !HudBuild::PauseKeyHolds(tower));
	const auto has = [](int) { return true; };
	HudOrders::BlueprintOrders only, mixed;
	only.Offer({true, "stop", false, true}, has);
	KT1_CHECK(only.Supports(HudOrders::REPEAT));
	mixed.Offer({true, "stop", false, true}, has);
	mixed.Offer({true, "move,stop", true}, has);
	KT1_CHECK(!mixed.Supports(HudOrders::REPEAT) && mixed.Supports(HudOrders::STOP));
}
