/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// DS-000059: one human-or-computer test for every rule. An army the computer took over (AI replacement) has no
// skirmish-AI entry, only MatchEnd's human override, so asking the AI handler alone calls it human.

#ifndef KT1_CORE_MATCHEND_COMPUTER_ARMY_H
#define KT1_CORE_MATCHEND_COMPUTER_ARMY_H

#include <optional>

namespace KT1::Core::MatchEnd {
// override: MatchEnd's state.human entry, if any; lobbyAI: the army has a skirmish-AI entry
inline bool ComputerArmy(std::optional<bool> humanOverride, bool lobbyAI) {
	return humanOverride.has_value() ? !*humanOverride : lobbyAI;
}
// FAF SimUtils TransferUnitsToHighestBrain: only a human's lobby rating counts; a computer army ranks by score
inline std::optional<float> RankRating(std::optional<float> rating, bool computer) {
	return computer ? std::nullopt : rating;
}
}

#endif
