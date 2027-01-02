/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Shields: the engine side the shield rules ask (Core/Shields ShieldWorld, ShotWorld) and the reader of shd_absorb.
// LUA-FREE S22.

#ifndef KT1_RULES_SHIELDS_WORLD_H
#define KT1_RULES_SHIELDS_WORLD_H

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Shields/ShieldBook.h"

namespace KT1::ShieldsSide {

std::vector<std::pair<std::string, float>> ParseAbsorb(const std::string& text);   // shd_absorb, in the string's order

// a look-only note (MsgHit, MsgState, MsgGone) as a display event: FxFields draws the shields
void Show(const Core::Shields::Note& note, const Core::Shields::ShieldDef& def);

class EngineWorld : public Core::Shields::ShieldWorld, public Core::Shields::ShotWorld {
public:
	bool Position(int32_t unit, float (&pos)[3]) override;
	bool MidPosition(int32_t unit, float (&pos)[3]) override;
	bool Frame(int32_t unit, Core::Shields::UnitFrame& frame) override;
	void Cargo(int32_t unit, std::vector<int32_t>& out) override;
	int32_t AllyTeam(int32_t unit) override;
	bool SameSide(int32_t ally, int32_t unit) override;
	bool TeamsAllied(int32_t a, int32_t b) override;
	float ArmourMult(const std::string& armour, const std::string& dtype) override;   // CV().mult (CMB-007)
	bool ShotPosition(int32_t projectile, float (&p)[3]) override;
	void DeleteShot(int32_t projectile) override;
	bool ShotOwn(int32_t projectile, float& damage, float& radius, float& blast) override;
	void BurstShot(int32_t projectile, const float (&p)[3]) override;
	void ShotStruck(int32_t projectile, int32_t weapon, int32_t attacker, const float (&p)[3]) override;
	void SplitShot(int32_t projectile, const float (&p)[3]) override;
	std::map<std::string, std::map<std::string, float>> armour;   // class -> type -> multiplier
};

} // namespace KT1::ShieldsSide

#endif
