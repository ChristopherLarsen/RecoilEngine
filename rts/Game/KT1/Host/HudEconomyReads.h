/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#ifndef KT1_HOST_HUDECONOMY_READS_H
#define KT1_HOST_HUDECONOMY_READS_H

#include <array>

#include "Game/KT1/Core/HudEconomy/Panel.h"
#include "Game/KT1/Core/HudEconomy/Sources.h"

struct lua_State;

namespace KT1 {

struct ViewedHudEconomy {
	std::array<Core::HudEconomy::Resource, 2> resources;
	bool hidden = false;
	int team = -1;
};

// Like LuaUI's GetMyTeamID, GetTeamResources, GetTeamRulesParam and GetSpectatingState.
std::optional<ViewedHudEconomy> ReadViewedHudEconomy(lua_State* ui);

// what the viewed army's units make and what their upkeep takes, by kind; nothing about an army the viewer may not read
std::optional<Core::HudEconomy::Sources> ReadHudEconomySources(lua_State* ui);

} // namespace KT1

#endif
