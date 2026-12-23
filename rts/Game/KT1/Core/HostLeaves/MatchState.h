/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 HostLeaves core: what a server that starts in the middle of a match must know, read from the list of messages (Journal.h):
// the step, the pause, the speed, who is here, who watches, who leads which team and who runs which computer player. It follows
// the same rules as the server (Net/GameServer.cpp), which changes these on the messages it broadcasts. No engine include.

#ifndef KT1_CORE_HOSTLEAVES_MATCHSTATE_H
#define KT1_CORE_HOSTLEAVES_MATCHSTATE_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <utility>
#include <vector>

#include "Game/KT1/Core/HostLeaves/Journal.h"

namespace KT1::Core::HostLeaves {

struct PlayerState { int32_t team = 0; bool watches = false, here = false, gone = false; };   // gone: everyone has been told that this player left
struct TeamState { int32_t leader = -1; bool active = false; };
struct ComputerState { int32_t team = 0, runBy = -1; bool reloading = false; };

class MatchState {
public:
	// as the match's setup has them, before the first message
	MatchState(std::vector<PlayerState> players, std::vector<TeamState> teams, std::map<int32_t, ComputerState> computers, float speed)
		: players(std::move(players)), teams(std::move(teams)), computers(std::move(computers)), userSpeed(speed), innerSpeed(speed) {}

	void Read(Bytes m) {
		if (m.empty() || !Listed(m[0])) return;
		at = at.Next(m);
		switch (m[0]) {
			case PLAYERNAME: if (Player(m, 2)) Here(players[m[2]], true); break;
			case PLAYERLEFT: if (Player(m, 1)) Here(players[m[1]], false); break;
			case PAUSE:
				if (m.size() <= 2) break;
				if (m[2] != 0 && !paused && std::count_if(players.begin(), players.end(), [](const PlayerState& p) { return !p.watches && p.here; }) > 1) ++pauses[m[1]];
				paused = m[2] != 0;
				pausedBy = m[1];
				break;
			case USER_SPEED: Float(m, 2, userSpeed); break;
			case INTERNAL_SPEED: Float(m, 1, innerSpeed); break;
			case TEAM: if (m.size() > 4 && Player(m, 1)) TeamMessage(m[1], m[2], m[3], m[4]); break;
			case CREATE_NEWPLAYER:
				if (m.size() <= NEW_TEAM) break;
				if (players.size() <= m[NEW_PLAYER]) players.resize(m[NEW_PLAYER] + 1);
				players[m[NEW_PLAYER]] = {m[NEW_TEAM], m[NEW_WATCHES] != 0};
				break;
			case AI_CREATED:
				if (m.size() <= 4 || m[4] >= teams.size()) break;
				computers[m[3]] = {m[4], m[2]};
				if (teams[m[4]].leader < 0) teams[m[4]] = {m[2], true};
				break;
			case AI_STATE_CHANGED: if (m.size() > 3) ComputerChanged(m[2], m[3]); break;
			default: break;
		}
	}

	std::vector<PlayerState> players;
	std::vector<TeamState> teams;
	std::map<int32_t, ComputerState> computers;   // by the number of the computer player
	Position at;
	float userSpeed, innerSpeed;
	bool paused = false;
	int32_t pausedBy = -1;
	std::map<int32_t, int> pauses;                // how many each player has made; alone in the match they do not count (MatchGuard::Pauses)

	// The new host's own game says that this team is dead. The list says so only of a team that a player played, and not when the
	// first host died just then. True: the list does not have it yet, so it must be told once more.
	bool Died(int32_t team) {
		if (team < 0 || static_cast<std::size_t>(team) >= teams.size()) return false;
		const bool news = PlayersOf(team) > 0;
		TeamMessage(0, TEAM_DIED, static_cast<uint8_t>(team), 0);
		return news;
	}

private:
	// the numbers of Net/Protocol/NetMessageTypes.h and ExternalAI/SkirmishAIBase.h, and the bytes of CREATE_NEWPLAYER, whose length
	// takes two bytes; that of PLAYERNAME and AI_CREATED takes one
	static constexpr uint8_t PLAYERNAME = 6, PAUSE = 13, USER_SPEED = 19, INTERNAL_SPEED = 20, PLAYERLEFT = 39, TEAM = 51,
		AI_CREATED = 70, AI_STATE_CHANGED = 71, CREATE_NEWPLAYER = 75;
	// KT1 lint: allow frame-literal the number of a state, not of steps
	static constexpr uint8_t GIVE_ALL = 1, RESIGN = 2, JOIN = 3, TEAM_DIED = 4, RELOADING = 30, DEAD = 60;
	static constexpr std::size_t NEW_PLAYER = 3, NEW_WATCHES = 4, NEW_TEAM = 5;

	bool Player(Bytes m, std::size_t byte) const { return m.size() > byte && m[byte] < players.size(); }
	static void Here(PlayerState& p, bool here) { p.here = here; p.gone = !here; }
	static void Float(Bytes m, std::size_t byte, float& out) {
		if (m.size() >= byte + sizeof(float)) std::memcpy(&out, m.data() + byte, sizeof(float));
	}
	int PlayersOf(int32_t team) const {
		return static_cast<int>(std::count_if(players.begin(), players.end(), [&](const PlayerState& p) { return !p.watches && p.team == team; }));
	}
	int ComputersOf(int32_t team) const {
		return static_cast<int>(std::count_if(computers.begin(), computers.end(), [&](const auto& c) { return c.second.team == team; }));
	}
	void TeamMessage(uint8_t player, uint8_t action, uint8_t a, uint8_t b);
	void ComputerChanged(uint8_t computer, uint8_t state);
};

} // namespace KT1::Core::HostLeaves

#endif
