/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The game's actions in the key map's order (code/LuaUI/config/actions.lua): the table's, the grouped build keys (INT-61), then a
// slot for every special order. Of two actions on one key the first has it. No engine include.

#ifndef KT1_CORE_INPUT_ACTION_LIST_H
#define KT1_CORE_INPUT_ACTION_LIST_H

#include "Game/KT1/Core/HudActions/Keys.h"
#include "Game/KT1/Core/HudOrders/Grid.h"
#include <algorithm>

namespace KT1::Core::Input {

using HudActions::Action;
using HudActions::Specs;

struct BuildGroup { std::string id, key, label, action; };   // action: its key belongs to that one, it has none of its own
struct SpecialOrder {
	std::string action, label;
	bool hud = false;                                        // the HUD runs it, not a unit's button
	std::string engine = {};                                 // the button's name, where it is not the action's
};
struct ActionParts {
	std::vector<Action> table;
	std::vector<BuildGroup> groups;
	std::vector<SpecialOrder> specials;
	std::map<std::string, Specs> specialKeys;                // the special orders with a default key
	std::map<std::string, Specs> unboundKeys;                // action -> keys taken off it: the original gives them to another action
};

// every special order with a key slot: the order grid's, the buttons it has no entry for, and the HUD's own (UI-T3)
inline std::vector<SpecialOrder> SpecialOrders(const std::vector<std::string>& upgrades, const HudOrders::TextOf& text = {}) {
	std::vector<SpecialOrder> out;
	// the key queues one missile as the button does; the engine's own mode key would switch the silo's auto mode
	// the auto-surface slot keeps its saved name; the units' button is auto_surface
	for (const auto& o: HudOrders::Customs(upgrades, text)) out.push_back({o.action, o.label, o.id == HudOrders::SILO_BUILD, o.action == "autosurface" ? "auto_surface" : ""});
	// no default keys: the original has none for these
	out.push_back({"loadunits", "Load transport"});
	out.push_back({"unloadunits", "Unload transport"});
	out.push_back({"stay_in_water", "Stay in water"});
	out.push_back({"remoteview", "Remote view"});
	for (const char* kind: HudOrders::ToggleKindList())   // UI-T3: a toggle per kind is bindable too
		out.push_back({std::string("toggle_") + kind, HudOrders::ToggleLabel(kind) + " toggle", true});
	out.push_back({"upgradehover_pause", "Upgrade and pause the hovered or selected structures", true});
	out.push_back({"toggle_cloakjammingstealth", "Toggle cloak, jamming and stealth", true});
	out.push_back({"toggle_intelshield", "Toggle intel and shield", true});
	out.push_back({"cycle_firestate", "Cycle the fire state", true});   // audit-order-panel op-19
	return out;
}

inline void IncludePanelActions(ActionParts& parts) {
	const auto add = [&](const char* id, const char* category, const char* description) {
		if (std::none_of(parts.table.begin(), parts.table.end(), [&](const auto& a) { return a.id == id; }))
			parts.table.push_back({id, category, "", description, {}});
	};
	add("rename_unit", "Selection", "Rename selected unit");
	add("select_drones", "Selection", "Select drones of selected stations and carriers");
	add("context_template", "Production", "Cycle templates for the hovered unit");
	add("chatcam", "Interface", "Toggle chat camera view");
}

inline std::vector<Action> ActionList(const ActionParts& parts) {
	auto out = parts.table;
	// UI-604: these read Shift to append their orders, as the original's shift_ actions do
	for (auto& a: out) {
		for (const char* id: {"assisthighest", "dockdamaged", "loadtransports", "upgradehover", "ringstorage", "ringfab", "ringpower"})
			if (a.id == id) a.appendWithShift = true;
	}
	for (const auto& g: parts.groups) {
		if (!g.action.empty()) continue;
		out.push_back({"buildgrp_" + g.id, "Build", "", "Build: " + g.label, {g.key, "shift+" + g.key}});   // Shift: the factory batch
		out.push_back({"buildgrp_" + g.id + "_back", "Build", "", "Build: " + g.label + ", previous", {"alt+" + g.key}});
	}
	std::set<std::string> have;
	for (const auto& a: out) have.insert(a.id);
	for (const auto& s: parts.specials) {
		if (!have.insert(s.action).second) continue;
		const auto keys = parts.specialKeys.find(s.action);
		out.push_back({s.action, "Special orders", s.hud ? std::string() : s.engine.empty() ? s.action : s.engine, s.label, keys == parts.specialKeys.end() ? Specs() : keys->second});
	}
	for (auto& a: out) {   // PARITY (2026-12-19): a key the original binds to another action is not a build key here
		const auto drop = parts.unboundKeys.find(a.id);
		if (drop == parts.unboundKeys.end()) continue;
		a.keys.erase(std::remove_if(a.keys.begin(), a.keys.end(), [&](const auto& k) { return std::find(drop->second.begin(), drop->second.end(), k) != drop->second.end(); }), a.keys.end());
	}
	return out;
}

} // namespace KT1::Core::Input

#endif
