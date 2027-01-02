/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: the match's statistics as the score screen shows them, with the Spring call-outs' own disclosure.

#ifndef KT1_UI_FRONT_SCORE_READS_H
#define KT1_UI_FRONT_SCORE_READS_H

#include "FrontHost.h"

#include "Game/KT1/Core/Front/Score.h"

namespace KT1::Front {

struct ScoreFacts {
	std::vector<Core::Front::ScoreArmy> armies;
	std::vector<Core::Front::CommandDeath> deaths;
	std::optional<Core::HudScore::ScoreValues> values;
	float time = 0.0f;                  // raw sim seconds (graphs, rates)
	float matchTime = 0.0f;             // player-facing match clock (plan item 5)
	bool recorder = false;              // the recorder gadget ran
	bool replayLost = false;            // the match's replay will not be kept
};
ScoreFacts ReadScore(const Host& host, const std::vector<int>& winners);
std::string Badge(const Core::Front::Catalog& catalog, const std::string& side, const std::string& style = {});   // LuaUI/lib/faction_badge.lua

} // namespace KT1::Front

#endif
