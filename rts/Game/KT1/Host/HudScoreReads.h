/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#ifndef KT1_HUD_SCORE_READS_H
#define KT1_HUD_SCORE_READS_H

#include "Game/KT1/Core/HudScore/Rows.h"

#include <array>
#include <vector>

struct lua_State;

namespace KT1 {

struct HudScoreRow {
	int team;
	bool ally;
	bool dead;
	int allyTeam;
	std::array<unsigned, 3> color;
	std::string side;
	std::string name;
	std::optional<float> count;
	std::optional<Core::HudScore::Stats> stats;
	Core::HudScore::Totals totals;
	std::array<Core::HudEconomy::Resource, 2> resources;
};

struct HudScoreView {
	int playerTeam;
	float count = 0.0f;
	std::optional<float> cap;
	std::vector<HudScoreRow> rows;
};

std::optional<HudScoreView> ReadHudScore(lua_State* L, Core::HudScore::Mode mode, bool score, bool observer, bool originalColours = false);

} // namespace KT1

#endif
