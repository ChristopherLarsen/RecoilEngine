/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// PARITY-VALUES. Preferred command positions from lua/ui/game/orders.lua and layouts/orders_mini.lua.
#pragma once

#include <algorithm>
#include <array>
#include <string>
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
inline bool HasOverflow(const std::vector<int>& slots) {
	return std::any_of(slots.begin(), slots.end(), [](int slot) { return slot >= CAPACITY; });
}
inline int Left(int cell) { return INSET + cell % COLUMNS * PITCH; }
inline int Top(int cell) {
	return cell < CAPACITY ? TOP + cell / COLUMNS * PITCH : -(1 + (cell - CAPACITY) / COLUMNS) * PITCH;
}

} // namespace KT1::Core::HudUnitPanel
