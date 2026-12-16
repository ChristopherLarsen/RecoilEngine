/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: DrawSight.h.

#include "DrawSight.h"

#include "Game/GlobalUnsynced.h"
#include "Game/Players/Player.h"
#include "Game/Players/PlayerHandler.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/TeamHandler.h"
#include "System/float3.h"

namespace KT1::DrawSight {

bool PosSeen(float x, float y, float z) {
	if (gu->spectatingFullView) return true;
	return losHandler != nullptr && teamHandler.IsValidAllyTeam(gu->myAllyTeam) && losHandler->InLos(float3(x, y, z), gu->myAllyTeam);
}

bool PosInRadar(float x, float y, float z) {
	if (gu->spectatingFullView) return true;
	return losHandler != nullptr && teamHandler.IsValidAllyTeam(gu->myAllyTeam) && losHandler->InRadar(float3(x, y, z), gu->myAllyTeam);
}

std::string LeaderName(int team) {
	const CTeam* t = teamHandler.IsValidTeam(team) ? teamHandler.Team(team) : nullptr;
	if (t != nullptr && t->HasLeader() && playerHandler.IsValidPlayer(t->GetLeader())) return playerHandler.Player(t->GetLeader())->name;
	return "team " + std::to_string(team);
}

} // namespace KT1::DrawSight
