/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Core/HostLeaves/MatchState.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::HostLeaves;
using Message = std::vector<uint8_t>;

namespace {

Message WithFloat(Message m, float value) {
	uint8_t raw[sizeof(value)];
	std::memcpy(raw, &value, sizeof(value));
	m.insert(m.end(), raw, raw + sizeof(value));
	return m;
}
// players 0 and 1 lead teams 0 and 1, player 2 watches; team 2 belongs to computer player 0, which player 0 runs
MatchState Setup() {
	return MatchState({{0, false, false}, {1, false, false}, {0, true, false}}, {{0, true}, {1, true}, {0, true}}, {{0, {2, 0}}}, 1.0f);
}

} // namespace

KT1_CASE("HOSTLEAVES-STATE", "step, pause, speed and who is here come out of the list") {
	MatchState s = Setup();
	for (uint8_t p = 0; p < 3; ++p) s.Read(Message{6, 4, p, 0});
	KT1_CHECK(s.players[0].here && s.players[1].here && s.players[2].here);
	s.Read(Message{1, 0, 0, 0, 0});
	s.Read(Message{2});
	s.Read(Message{13, 1, 1});
	KT1_CHECK((s.at == Position{1, 1}) && s.paused && s.pausedBy == 1);
	s.Read(Message{13, 1, 0});
	s.Read(WithFloat({19, 0}, 2.5f));
	s.Read(WithFloat({20}, 1.5f));
	KT1_CHECK(!s.paused && s.userSpeed == 2.5f && s.innerSpeed == 1.5f);
	s.Read(Message{39, 0, 1});
	KT1_CHECK(!s.players[0].here && s.players[0].gone && s.players[1].here && !s.players[1].gone && !s.players[0].watches);
	s.Read(Message{75, 8, 0, 4, 1, 0, 'x', 0});
	KT1_CHECK(s.players.size() == 5 && s.players[4].watches && !s.players[4].here);
}

KT1_CASE("HOSTLEAVES-TEAMS", "resign, death, gifts and computer players change leaders as the server does it") {
	MatchState s = Setup();
	s.Read(Message{51, 0, 2, 0, 0});        // player 0 resigns: its computer player goes on, still run by it
	KT1_CHECK(s.players[0].watches && !s.teams[0].active && s.teams[0].leader == -1);
	KT1_CHECK(s.teams[2].active && s.teams[2].leader == 0);
	s.Read(Message{51, 0, 4, 1, 0});        // team 1 dies
	KT1_CHECK(s.players[1].watches && !s.teams[1].active);
	s.Read(Message{71, 0, 0, 30});          // a computer player that reloads does not die
	s.Read(Message{71, 0, 0, 60});
	KT1_CHECK(s.computers.size() == 1 && s.teams[2].active);
	s.Read(Message{71, 0, 0, 60});
	KT1_CHECK(s.computers.empty() && !s.teams[2].active);

	s = Setup();
	s.Read(Message{51, 0, 1, 1, 2});        // player 0 gives its computer player's army to team 1
	KT1_CHECK(s.computers.empty() && s.teams[2].leader == -1 && !s.players[0].watches);
	s.Read(Message{51, 1, 1, 0, 1});        // player 1 gives its own
	KT1_CHECK(s.players[1].watches && !s.teams[1].active);
	s.Read(Message{70, 7, 0, 3, 1, 'a', 0});
	KT1_CHECK(s.computers.at(3).team == 1 && s.teams[1].leader == 0 && s.teams[1].active);
}

KT1_CASE("HOSTLEAVES-DEAD", "a team that is dead in the new host's game is dead for its server, and is told again only when the list lacks it") {
	MatchState s = Setup();
	KT1_CHECK(!s.Died(2) && !s.teams[2].active && s.teams[2].leader == -1);   // a computer player's: the first host never told
	KT1_CHECK(s.Died(1) && s.players[1].watches && !s.teams[1].active);       // its message was lost with the first host
	KT1_CHECK(!s.Died(1) && !s.Died(-1) && !s.Died(9));
	s = Setup();
	s.Read(Message{51, 0, 4, 1, 0});
	KT1_CHECK(!s.Died(1) && s.teams[0].active && !s.players[0].watches);
}

KT1_CASE("HOSTLEAVES-PAUSES", "the pauses each player has made are counted, but not those of a player who is alone") {
	MatchState s = Setup();
	s.Read(Message{6, 4, 0, 0});
	const auto Pause = [&](uint8_t player) { s.Read(Message{13, player, 1}); s.Read(Message{13, player, 1}); s.Read(Message{13, 1, 0}); };
	Pause(0);
	KT1_CHECK(s.pauses.empty());
	s.Read(Message{6, 4, 1, 0});
	Pause(0);
	Pause(1);
	Pause(0);
	KT1_CHECK(s.pauses.at(0) == 2 && s.pauses.at(1) == 1 && !s.paused);
}
