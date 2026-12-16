/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Optional passenger bone and local offset. Private unit parameters already persist with the passenger.
#ifndef KT1_RULES_CARRY_ANCHOR_H
#define KT1_RULES_CARRY_ANCHOR_H

#include <cmath>
#include "Lua/LuaRulesParams.h"
#include "System/float3.h"

namespace KT1::CarryAnchor {

constexpr const char* PIECE = "kt1_anchor";
constexpr const char* OFFSET[] = {"kt1_anchor_x", "kt1_anchor_y", "kt1_anchor_z"};

inline void Clear(LuaRulesParams::Params& params) {
	if (params.erase(PIECE) == 0) return;
	for (const char* key : OFFSET) params.erase(key);
}

inline void Set(LuaRulesParams::Params& params, int piece, const float3& offset) {
	const auto write = [&](const char* key, float value) {
		auto& param = params[key];
		param.los = LuaRulesParams::RULESPARAMLOS_PRIVATE;
		param.value = value;
	};
	write(PIECE, static_cast<float>(piece));
	for (int i = 0; i < 3; ++i) write(OFFSET[i], offset[i]);
}

inline bool Read(const LuaRulesParams::Params& params, int& piece, float3& offset) {
	const auto number = [&](const char* key) -> const float* {
		const auto it = params.find(key);
		return it != params.end() ? std::get_if<float>(&it->second.value) : nullptr;
	};
	const float* p = number(PIECE);
	if (p == nullptr || !(*p >= -1 && *p <= 16777215)) return false;
	piece = static_cast<int>(*p);
	for (int i = 0; i < 3; ++i) {
		const float* value = number(OFFSET[i]);
		if (value == nullptr || !std::isfinite(*value)) return false;
		offset[i] = *value;
	}
	return true;
}

} // namespace KT1::CarryAnchor
#endif
