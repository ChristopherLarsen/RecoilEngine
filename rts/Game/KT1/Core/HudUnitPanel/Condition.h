/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U05 selected-unit card condition readout, derived from hud_unitpanel.lua and hud/d_logic.lua.
#ifndef KT1_CORE_HUD_UNIT_PANEL_CONDITION_H
#define KT1_CORE_HUD_UNIT_PANEL_CONDITION_H

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace KT1::Core::HudUnitPanel {

struct Selection {
	int count = 0;
	int types = 0;
	float hp = 0;
	float maxHp = 0;
	float shield = 0;
	float maxShield = 0;
	bool anyShieldUp = false;

	void AddShield(float current, float capacity, bool up);
};

struct Activity {
	std::optional<float> job;
	std::optional<std::string_view> building;
	std::optional<float> hold;
	std::optional<float> reclaimFull;
	std::optional<float> work;
	bool active = false;
};

struct Condition {
	std::array<int, 3> lit; // health, shield, job; -1 means hidden
	bool critical;
	bool dimShield;
	std::optional<int> jobPercent;
	std::string state;
};

Condition Read(const Selection& selection, const Activity& activity, int segments);

} // namespace KT1::Core::HudUnitPanel

#endif
