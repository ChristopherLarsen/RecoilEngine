/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#ifndef KT1_HOST_HUDECONOMY_READS_H
#define KT1_HOST_HUDECONOMY_READS_H

#include <array>

#include "Game/KT1/Core/HudEconomy/Panel.h"

struct lua_State;

namespace KT1 {

struct ViewedHudEconomy {
	std::array<Core::HudEconomy::Resource, 2> resources;
	bool hidden = false;
};

// Like LuaUI's GetMyTeamID, GetTeamResources, GetTeamRulesParam and GetSpectatingState.
std::optional<ViewedHudEconomy> ReadViewedHudEconomy(lua_State* ui);

} // namespace KT1

#endif
