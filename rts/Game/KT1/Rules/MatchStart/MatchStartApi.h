/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 MatchStart: for other native rules.

#ifndef KT1_RULES_MATCHSTART_API_H
#define KT1_RULES_MATCHSTART_API_H

#include <cstdint>
#include <string>
#include <vector>

#include "Game/KT1/Core/MatchStart/NoRush.h"

namespace KT1::MatchStartApi {
bool PrebuiltBase();    // the lobby's start_base setting, shared with commander arrival
bool Spawned(int32_t team, float& x, float& y, float& z);   // where the army started (GG.StartPos); false: nowhere
bool Protection(int32_t team, float& x, float& z, float& radius);   // PARITY:15-060 the no-rush circle of an army, while it runs; false: none
Core::MatchStart::NoRush NoRushOf(int32_t team);   // the same circle; one that holds everything when none runs. Automatic target choices ask it
int32_t Seats(int32_t team);    // the players of a common army (army_control=common): commanders and start stores; else 1
struct FurtherStart {    // a further player of a common army, after the first at Spawned
	float x = 0, y = 0, z = 0;
	std::string name, side;   // the player's; side empty: the team's
};
std::vector<FurtherStart> FurtherStarts(int32_t team);
bool Revealed();   // the start positions are public (the start_revealed option); false without the rule
}

#endif
