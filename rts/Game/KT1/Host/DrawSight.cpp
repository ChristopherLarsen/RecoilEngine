/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: DrawSight.h.

#include "DrawSight.h"

#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Core/Intel/BeamSight.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageApi.h"
#include "Game/Players/Player.h"
#include "Game/Players/PlayerHandler.h"
#include "Map/Ground.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Projectiles/Projectile.h"
#include "System/float3.h"

namespace KT1::DrawSight {
namespace {
bool PointSeenBy(int allyTeam, const float3& pos, bool air) {
	if (losHandler->GetGlobalLOS(allyTeam)) return true;
	return Core::IntelCoverage::PointSeen(pos.y, CGround::GetWaterLevel(pos.x, pos.z, false),
		[&] { return air ? losHandler->InAirLos(pos, allyTeam) : losHandler->InLos(pos, allyTeam); },
		[&] { return IntelCoverageApi::WaterSightAt(allyTeam, pos.x, pos.z); });
}
} // namespace

int ReconAt(float x, float z) {
	if (gu->spectatingFullView) return 2;
	if (losHandler == nullptr || !teamHandler.IsValidAllyTeam(gu->myAllyTeam)) return 0;
	if (losHandler->GetGlobalLOS(gu->myAllyTeam)) return 2;
	return IntelCoverageApi::ReconAt(gu->myAllyTeam, x, z);
}

bool PosSeen(float x, float y, float z) {
	if (gu->spectatingFullView) return true;
	return PosSeenBy(gu->myAllyTeam, float3(x, y, z));
}

bool PosSeenBy(int allyTeam, const float3& pos) {
	return losHandler != nullptr && teamHandler.IsValidAllyTeam(allyTeam) && PointSeenBy(allyTeam, pos, false);
}

bool ProjectileSeenBy(int allyTeam, const CProjectile& p) {
	if (losHandler == nullptr || !teamHandler.IsValidAllyTeam(allyTeam)) return false;
	const int from = p.GetAllyteamID();
	return Core::Intel::ShotSeenBy(teamHandler.IsValidAllyTeam(from) && teamHandler.Ally(from, allyTeam), p.alwaysVisible, p.hitscan,
		[&] { return PointSeenBy(allyTeam, p.pos, p.useAirLos); },
		[&] { return PointSeenBy(allyTeam, p.pos + p.speed, p.useAirLos); });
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
