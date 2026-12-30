/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: DrawSight.h.

#include "DrawSight.h"

#include <string_view>

#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Core/Intel/BeamSight.h"
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h"
#include "Game/KT1/Rules/IntelCoverage/IntelCoverageApi.h"
#include "Game/Players/Player.h"
#include "Game/Players/PlayerHandler.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/MoveTypes/SupComLayer.h"
#include "Sim/Projectiles/Projectile.h"
#include "Sim/Units/UnitHandler.h"
#include "System/float3.h"

namespace KT1::DrawSight {
namespace {
bool PointSeenBy(int allyTeam, const float3& pos) { return IntelCoverageApi::PointSeen(allyTeam, pos.x, pos.y, pos.z, false); }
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

std::string_view MovementLayer(int unitID) {
	const CUnit* u = unitHandler.GetUnit(unitID);
	return u != nullptr ? SupComLayer::Name(*u) : "";
}

bool UnderWater(int unitID) {
	const auto layer = MovementLayer(unitID);
	return layer == "sub" || layer == "seabed";
}

bool PosSeenBy(int allyTeam, const float3& pos) {
	return losHandler != nullptr && teamHandler.IsValidAllyTeam(allyTeam) && PointSeenBy(allyTeam, pos);
}

bool ProjectileSeenBy(int allyTeam, const CProjectile& p) {
	if (losHandler == nullptr || !teamHandler.IsValidAllyTeam(allyTeam)) return false;
	const int from = p.GetAllyteamID();
	return Core::Intel::ShotSeenBy(teamHandler.IsValidAllyTeam(from) && teamHandler.Ally(from, allyTeam), p.alwaysVisible,
		[&] { return PointSeenBy(allyTeam, p.pos); },
		[&] { return PointSeenBy(allyTeam, p.pos + p.speed); });
}

bool OwnShown(const float3& pos, bool model) {
	return Core::Intel::OwnShown(model, pos.IsInMap(), Core::TerrainTypes::PathBounds().Contains(pos.x, pos.z));
}

bool ProjectileShownBy(int allyTeam, const CProjectile& p) {
	if (!ProjectileSeenBy(allyTeam, p)) return false;
	const int from = p.GetAllyteamID();
	if (p.alwaysVisible || !teamHandler.IsValidAllyTeam(from) || !teamHandler.Ally(from, allyTeam)) return true;
	const bool model = p.weapon && !p.hitscan;
	return OwnShown(p.pos, model) || OwnShown(p.pos + p.speed, model);
}

bool PosInRadar(float x, float y, float z) {
	if (gu->spectatingFullView) return true;
	if (losHandler == nullptr || !teamHandler.IsValidAllyTeam(gu->myAllyTeam)) return false;
	return Core::IntelCoverage::SeenOr(IntelCoverageApi::RadarAt(gu->myAllyTeam, x, z),
		[&] { return losHandler->InRadar(float3(x, y, z), gu->myAllyTeam); });
}

std::string LeaderName(int team) {
	const CTeam* t = teamHandler.IsValidTeam(team) ? teamHandler.Team(team) : nullptr;
	if (t != nullptr && t->HasLeader() && playerHandler.IsValidPlayer(t->GetLeader())) return playerHandler.Player(t->GetLeader())->name;
	return "team " + std::to_string(team);
}

} // namespace KT1::DrawSight
