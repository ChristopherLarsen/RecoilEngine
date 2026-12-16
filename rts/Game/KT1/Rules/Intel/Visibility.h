/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_RULES_INTEL_VISIBILITY_H
#define KT1_RULES_INTEL_VISIBILITY_H

#include "Game/KT1/Core/Intel/Visibility.h"
#include "Lua/LuaRulesParams.h"

namespace KT1::Visibility {

constexpr const char* KEY = "kt1_visibility";

// The unit owns the saved private setting. No entry means the owner needs no detection pass.
inline int Read(const LuaRulesParams::Params& params) {
	const auto it = params.find(KEY);
	if (it == params.end()) return -1;
	const float* value = std::get_if<float>(&it->second.value);
	return value != nullptr && *value >= 0 && *value <= 255 ? static_cast<int>(*value) : -1;
}

} // namespace KT1::Visibility
#endif
