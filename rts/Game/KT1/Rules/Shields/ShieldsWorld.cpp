/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Shields: ShieldsWorld.h. LUA-FREE S22.

#include "ShieldsWorld.h"

#include <cctype>
#include <cstdlib>

#include "Game/KT1/Rules/Damage/DamageApi.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1::ShieldsSide {

constexpr int32_t NONE = Core::Shields::NONE;

const std::string* Param(const Params& cp, const char* key) {
	const auto it = cp.find(key);
	return it == cp.end() ? nullptr : &it->second;
}

// Lua's tonumber(cp[key] or <absent>): false when absent or not a number
bool Number(const Params& cp, const char* key, float& out) {
	const std::string* s = Param(cp, key);
	if (s == nullptr || s->empty()) return false;
	char* end = nullptr;
	const double v = std::strtod(s->c_str(), &end);   // KT1 lint: allow double Lua's tonumber, then the float it stores
	if (end == s->c_str()) return false;
	out = static_cast<float>(v);
	return true;
}

float NumberOr(const Params& cp, const char* key, float fallback) {
	float v = fallback;
	return Number(cp, key, v) ? v : fallback;
}

// shd_absorb: the pairs "([%w_]+):([%d%.]+)" in the string's order
std::vector<std::pair<std::string, float>> ParseAbsorb(const std::string& text) {
	std::vector<std::pair<std::string, float>> out;
	const auto word = [](char ch) { return std::isalnum(static_cast<unsigned char>(ch)) != 0 || ch == '_'; };
	const auto digit = [](char ch) { return std::isdigit(static_cast<unsigned char>(ch)) != 0 || ch == '.'; };
	size_t i = 0;
	while (i < text.size()) {
		if (!word(text[i])) { ++i; continue; }
		size_t j = i;
		while (j < text.size() && word(text[j])) ++j;
		if (j < text.size() && text[j] == ':' && j + 1 < text.size() && digit(text[j + 1])) {
			size_t k = j + 1;
			while (k < text.size() && digit(text[k])) ++k;
			out.emplace_back(text.substr(i, j - i), static_cast<float>(std::strtod(text.substr(j + 1, k - j - 1).c_str(), nullptr)));   // KT1 lint: allow double Lua's tonumber
			i = k;
		} else {
			i = j;
		}
	}
	return out;
}

bool EngineWorld::Position(int32_t unit, float (&pos)[3]) {
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return false;
	pos[0] = u->pos.x; pos[1] = u->pos.y; pos[2] = u->pos.z;
	return true;
}
bool EngineWorld::MidPosition(int32_t unit, float (&pos)[3]) {
	const CUnit* u = unitHandler.GetUnit(unit);
	if (u == nullptr) return false;
	pos[0] = u->midPos.x; pos[1] = u->midPos.y; pos[2] = u->midPos.z;
	return true;
}
int32_t EngineWorld::AllyTeam(int32_t unit) {
	const CUnit* u = unitHandler.GetUnit(unit);
	return u == nullptr ? NONE : u->allyteam;
}
bool EngineWorld::TeamsAllied(int32_t a, int32_t b) {
	const CUnit* ua = unitHandler.GetUnit(a);
	const CUnit* ub = unitHandler.GetUnit(b);
	return ua != nullptr && ub != nullptr && teamHandler.AlliedTeams(ua->team, ub->team);
}
void EngineWorld::UnitsInSphere(float x, float y, float z, float r, std::vector<int32_t>& out) {
	out.clear();
	QuadFieldQuery q;
	quadField.GetUnitsExact(q, float3(x - r, 0.0f, z - r), float3(x + r, 0.0f, z + r));
	const float3 c(x, y, z);
	for (const CUnit* u : *q.units)
		if (u->midPos.SqDistance(c) <= r * r) out.push_back(u->id);
}
float EngineWorld::ArmourMult(const std::string& armour, const std::string& dtype) {
	const auto it = armourDef.find(armour);
	const int32_t def = it == armourDef.end() ? NONE : it->second;
	return def == NONE ? 1.0f : Damage::ArmourMult(def, dtype.c_str());
}


} // namespace KT1::ShieldsSide
