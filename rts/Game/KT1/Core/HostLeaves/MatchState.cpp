/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 HostLeaves core: see MatchState.h.

#include "MatchState.h"

namespace KT1::Core::HostLeaves {

void MatchState::TeamMessage(uint8_t player, uint8_t action, uint8_t a, uint8_t b) {
	const auto Alone = [this](TeamState& t) { t = {-1, false}; };
	switch (action) {
		case GIVE_ALL: {   // to team a, from team b: the player's own, or one of its computer players'
			if (b >= teams.size()) return;
			const int people = PlayersOf(b), all = people + ComputersOf(b);
			const bool own = players[player].team == b;
			if (own) players[player].watches = true;
			else if (people == 0) {
				const auto first = std::find_if(computers.begin(), computers.end(),
					[&](const auto& c) { return c.second.team == b && c.second.runBy == player; });
				if (first != computers.end()) computers.erase(first);
			}
			if ((own || people == 0) && all == 1) Alone(teams[b]);
		} break;
		case RESIGN: {
			players[player].watches = true;
			for (std::size_t t = 0; t < teams.size(); ++t) {
				if (teams[t].leader != player) continue;
				const auto Of = [&](int32_t team) { return team == static_cast<int32_t>(t); };
				const auto person = std::find_if(players.begin(), players.end(), [&](const PlayerState& p) { return !p.watches && Of(p.team); });
				const auto computer = std::find_if(computers.begin(), computers.end(), [&](const auto& c) { return Of(c.second.team); });
				if (person != players.end()) teams[t].leader = static_cast<int32_t>(person - players.begin());
				else if (computer != computers.end()) teams[t].leader = computer->second.runBy;
				else Alone(teams[t]);
			}
		} break;
		case JOIN:
			if (a >= teams.size()) return;
			players[player].team = a;
			players[player].watches = false;
			teams[a].active = true;
			if (teams[a].leader < 0) teams[a].leader = player;
			break;
		case TEAM_DIED:
			if (a >= teams.size()) return;
			Alone(teams[a]);
			for (PlayerState& p : players) if (p.team == a) p.watches = true;
			break;
		default: break;
	}
}

void MatchState::ComputerChanged(uint8_t computer, uint8_t state) {
	const auto it = computers.find(computer);
	if (it == computers.end()) return;
	if (state != DEAD || it->second.reloading) {
		it->second.reloading = state == RELOADING;
		return;
	}
	const int32_t team = it->second.team;
	const bool last = PlayersOf(team) + ComputersOf(team) == 1;
	computers.erase(it);
	if (last && team >= 0 && static_cast<std::size_t>(team) < teams.size()) teams[team] = {-1, false};
}

} // namespace KT1::Core::HostLeaves
