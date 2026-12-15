/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The game's actions in the key map's order (code/LuaUI/config/actions.lua): the table's, the grouped build keys (INT-61), then a
// slot for every special order. Of two actions on one key the first has it. No engine include.

#pragma once

#include "Game/KT1/Core/HudActions/Keys.h"
#include "Game/KT1/Core/HudOrders/Grid.h"

namespace KT1::Core::Input {

using HudActions::Action;
using HudActions::Specs;

struct BuildGroup { std::string id, key, label, action; };   // action: its key belongs to that one, it has none of its own
struct SpecialOrder { std::string action, label, engine = action; };   // empty engine: the HUD owns the action
struct ActionParts {
	std::vector<Action> table;
	std::vector<BuildGroup> groups;
	std::vector<SpecialOrder> specials;
	std::map<std::string, Specs> specialKeys;                // the special orders with a default key
};

// UI-600/604, UI-T3: the grid's special orders plus the two transport tiles and the HUD's per-kind switches.
inline std::vector<SpecialOrder> SpecialOrders(const std::vector<std::string>& upgrades) {
	std::vector<SpecialOrder> out;
	for (const auto& o: HudOrders::Customs(upgrades)) {
		// Keep the stored key id. OrderFrame names the engine command auto_surface.
		out.push_back({o.action, o.label, o.action == "autosurface" ? "auto_surface" : o.action});
	}
	out.push_back({"loadunits", "Load transport"});
	out.push_back({"unloadunits", "Unload transport"});
	for (const char* kind: HudOrders::ToggleKindList())
		out.push_back({std::string("toggle_") + kind, HudOrders::ToggleLabel(kind) + " toggle", ""});
	return out;
}

inline std::vector<Action> ActionList(const ActionParts& parts) {
	auto out = parts.table;
	// UI-604: these HUD helpers read Shift to append orders, so the key must also reach them with Shift held.
	for (auto& a: out) {
		if (a.id == "assisthighest" || a.id == "dockdamaged" || a.id == "loadtransports" || a.id == "upgradehover"
			|| a.id == "ringstorage" || a.id == "ringfab" || a.id == "ringpower") a.appendWithShift = true;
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
		out.push_back({s.action, "Special orders", s.engine, s.label, keys == parts.specialKeys.end() ? Specs() : keys->second});
	}
	return out;
}

} // namespace KT1::Core::Input
