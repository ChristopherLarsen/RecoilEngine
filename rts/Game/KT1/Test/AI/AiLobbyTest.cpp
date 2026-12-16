/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AI core cases: the lobby's computer-opponent rows (15-038).

#include <map>
#include <string>

#include "Game/KT1/Core/AI/AiLobby.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::AI;

KT1_CASE("AI-LOBBY", "the AI rows read with their defaults, ranges and unlimited (15-038)") {
	std::map<std::string, std::string> given;
	const auto Opt = [&](const char* k) { const auto it = given.find(k); return it == given.end() ? std::string() : it->second; };
	Lobby l = ReadLobby(Opt);
	KT1_CHECK(l.cheatMult == 1.5f && l.buildMult == 1.5f && l.tmlRandom == 0 && l.land == 5 && l.naval == 4 && l.omni);
	given = {{"ai_cheat_mult", "5.9"}, {"ai_build_mult", "9"}, {"ai_tml_random", "12.5"}, {"ai_land_expansions", "unlimited"},
		{"ai_naval_expansions", "0"}, {"ai_omni", "0"}};
	l = ReadLobby(Opt);
	KT1_CHECK(l.cheatMult == 5.9f && l.buildMult == MULT_MAX && l.tmlRandom == 12.5f && l.land == UNLIMITED && l.naval == 0 && !l.omni);
	given = {{"ai_cheat_income", "25"}, {"ai_build_multiplier", "75"}, {"ai_land_expansion", "99"},
		{"ai_naval_expansion", "3"}, {"ai_omniscience", "false"}};
	l = ReadLobby(Opt);
	KT1_CHECK(l.cheatMult == 1.25f && l.buildMult == 0.75f && l.land == UNLIMITED && l.naval == 3 && !l.omni);
	given["ai_cheat_mult"] = "0.5";
	given["ai_build_mult"] = "1.5";
	given["ai_land_expansions"] = "0";
	given["ai_naval_expansions"] = "99999";
	given["ai_omni"] = "1";
	l = ReadLobby(Opt);
	KT1_CHECK(l.cheatMult == 0.5f && l.buildMult == 1.5f && l.land == 0 && l.naval == UNLIMITED && l.omni);
	KT1_CHECK(LobbyCount("2.5", 4) == 4 && LobbyCount("5x", 3) == 3 && LobbyMult("1x", 2) == 2);
	KT1_CHECK(LobbyMult("0.1", 1.5f) == MULT_MIN && LobbyMult("x", 2.0f) == 2.0f);
	KT1_CHECK(ExpandCap(6, UNLIMITED) == 6 && ExpandCap(6, 3) == 3);
	KT1_CHECK(!NavalBaseAllowed(0, 0) && NavalBaseAllowed(0, 4) && !NavalBaseAllowed(4, 4) && NavalBaseAllowed(9, UNLIMITED));
	KT1_CHECK(TmlMiss(0, 0.7f, 8) == 0 && TmlMiss(20, 0, 8) == -16 && TmlMiss(20, 1, 8) == 16);
}
