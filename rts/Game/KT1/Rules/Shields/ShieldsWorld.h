/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Shields: the engine side the shield rules ask (Core/Shields/ShieldState.h ShieldWorld) and the def readers' helpers
// (customParams as Lua's tonumber reads them). LUA-FREE S22.

#ifndef KT1_RULES_SHIELDS_WORLD_H
#define KT1_RULES_SHIELDS_WORLD_H

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Shields/ShieldState.h"
#include "System/UnorderedMap.hpp"

namespace KT1::ShieldsSide {

using Params = spring::unordered_map<std::string, std::string>;

const std::string* Param(const Params& cp, const char* key);
bool Number(const Params& cp, const char* key, float& out);      // Lua's tonumber(cp[key]): false when absent or not a number
float NumberOr(const Params& cp, const char* key, float fallback);
std::vector<std::pair<std::string, float>> ParseAbsorb(const std::string& text);   // shd_absorb, in the string's order

class EngineWorld : public Core::Shields::ShieldWorld {
public:
	bool Position(int32_t unit, float (&pos)[3]) override;
	bool MidPosition(int32_t unit, float (&pos)[3]) override;
	int32_t AllyTeam(int32_t unit) override;
	bool TeamsAllied(int32_t a, int32_t b) override;
	// Spring.GetUnitsInSphere for a synced full-read handle: the quad field's order, mid points within r (both ends in)
	void UnitsInSphere(float x, float y, float z, float r, std::vector<int32_t>& out) override;
	// CMB-007 (CV().mult): the Damage system's multiplier of the armour class, asked of a unit def that has it
	float ArmourMult(const std::string& armour, const std::string& dtype) override;
	std::map<std::string, int32_t> armourDef;   // armour class -> the first unit def with it
};

} // namespace KT1::ShieldsSide

#endif
