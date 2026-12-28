/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// PARITY-VALUES. Preferred command positions from lua/ui/game/orders.lua and layouts/orders_mini.lua.
#pragma once

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace KT1::Core::HudUnitPanel {

constexpr int COLUMNS = 7; // PARITY:UI-ORDERS
constexpr int PITCH = 42, INSET = 8, TOP = 42; // DESIGN: glass tile pitch, frame and heading in dp

inline int Preferred(const std::string& action) {
	constexpr std::array common{"fight", "move", "attack", "patrol", "stop", "guard", "firestate"};
	const auto it = std::find(common.begin(), common.end(), action);
	if (it != common.end()) return static_cast<int>(it - common.begin());
	if (action == "ord_attack_move") return 0; // PARITY:UI-ORDERS
	if (action == "manualfire" || action == "toggle_shield" || action == "toggle_weapon") return 7; // PARITY:UI-ORDERS
	if (action == "silobuild" || action == "unloadunits" || action == "toggle_intel" || action == "toggle_jamming") return 8; // PARITY:UI-ORDERS
	if (action == "drone_assist") return 9; // PARITY:UI-ORDERS the first drone button
	if (action == "drone_assist_2") return 10; // PARITY:UI-ORDERS the second
	if (action == "cmd_teleport" || action == "missilelaunch" || action == "strategiclaunch" || action == "ferry"
			|| action == "sacrifice" || action == "toggle_stealth" || action == "toggle_production") return 9; // PARITY:UI-ORDERS
	if (action == "dive" || action == "toggle_generic") return 10; // PARITY:UI-ORDERS
	if (action == "reclaim" || action == "toggle_cloak" || action == "toggle_special") return 11; // PARITY:UI-ORDERS
	if (action == "capture") return 12; // PARITY:UI-ORDERS
	if (action == "repair" || action == "dock") return 13; // PARITY:UI-ORDERS
	return -1;
}

// Reserve preferred places first. A collision takes the next free contextual button,
// then a place in the expandable tray. Preserve native command ids and the order of unranked actions.
inline std::vector<int> Arrange(const std::vector<std::string>& actions) {
	std::array<bool, 2 * COLUMNS> taken{};
	std::vector<int> slots;
	for (const auto& action: actions) {
		const int at = Preferred(action);
		if (at >= 0 && !taken[at]) {
			taken[at] = true;
			slots.push_back(at);
		} else slots.push_back(-1);
	}
	int next = COLUMNS;
	for (int& slot: slots) {
		if (slot >= 0) continue;
		while (next < int(taken.size()) && taken[next]) ++next;
		slot = next++;
	}
	return slots;
}

constexpr int CAPACITY = 2 * COLUMNS;

// DESIGN: Bulkhead R12. Keep every original node and click index, including
// switches and mod orders. Assign only its rectangle and contrast class.
inline bool StandardOrder(std::string_view action) {
	constexpr std::array common{"fight", "ord_attack_move", "move", "attack", "areaattack", "area_attack", "patrol", "stop", "guard",
		"ord_guard_ground", "firestate", "loadunits", "unloadunits", "unloadunit", "ferry", "callcarrier", "dock", "dive", "reclaim",
		"capture", "repair", "factory_rally", "factory_patrol"};
	return std::find(common.begin(), common.end(), action) != common.end();
}
struct DeckTile {
	int cell;
	bool special;
	int left, top, width;
	int GlyphSize() const { return std::min(26, width); }   // DESIGN: square art, at most 26dp
};
inline std::vector<DeckTile> ArrangeDeck(const std::vector<std::string>& actions) {
	constexpr int WIDTH = 352, STEP = 48, GAP = 2;   // DESIGN: inner grid in dp
	const int columns = std::max(COLUMNS, (static_cast<int>(actions.size()) + 1) / 2);
	int start = 0, end = 2 * columns;
	std::vector<DeckTile> out;
	out.reserve(actions.size());
	for (const auto& action: actions) {
		const bool special = !StandardOrder(action);
		const int cell = special ? --end : start++;
		const auto edge = [&](int col) { return (WIDTH + GAP) * col / columns; };
		const int col = cell % columns;
		out.push_back({cell, special, edge(col), STEP * (cell / columns), std::max(1, edge(col + 1) - edge(col) - GAP)});
	}
	return out;
}
inline bool HasOverflow(const std::vector<int>& slots) {
	return std::any_of(slots.begin(), slots.end(), [](int slot) { return slot >= CAPACITY; });
}
inline int Left(int cell) { return INSET + cell % COLUMNS * PITCH; }
inline int Top(int cell) {
	return cell < CAPACITY ? TOP + cell / COLUMNS * PITCH : -(1 + (cell - CAPACITY) / COLUMNS) * PITCH;
}

} // namespace KT1::Core::HudUnitPanel
