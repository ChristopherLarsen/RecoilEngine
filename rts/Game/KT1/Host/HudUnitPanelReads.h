/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_HOST_HUD_UNIT_PANEL_READS_H
#define KT1_HOST_HUD_UNIT_PANEL_READS_H

#include "Game/KT1/Core/HudUnitPanel/Condition.h"
#include "Game/KT1/Core/HudUnitPanel/Summary.h"

struct lua_State;

namespace KT1 {

struct HudUnitPanelOrder {
	int id;
	bool assist;
};

struct HudUnitPanelFacts {
	Core::HudUnitPanel::Selection selection;
	Core::HudUnitPanel::Activity activity;
	float buildSpeed = 0.0f;
	float reclaimSpeed = 0.0f;
	std::optional<HudUnitPanelOrder> order;
	bool orderUsesLua = false;
	Core::HudUnitPanel::Summary summary;
	bool knownStats = true;
};

// Read only the actual selected units, in the LuaUI selection order and with the same view.
std::optional<HudUnitPanelFacts> ReadHudUnitPanel(lua_State* ui, int expectedLead, bool summarize = false);
std::optional<float> ReadHudUpgrade(int unit);
bool HudCanIdle(int defId);                 // Core CanIdle of a kind of unit
std::string ReadHudReclaim(int unit);
std::string ReadHudVeterancy(int unit);

} // namespace KT1

#endif
