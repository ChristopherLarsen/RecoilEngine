/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules core: what its parts share (LUA-FREE step S20). No engine include.

#ifndef KT1_CORE_ECONOMY_RULES_TYPES_H
#define KT1_CORE_ECONOMY_RULES_TYPES_H

#include <cstdint>
#include <string_view>

namespace KT1::Core::EconomyRules {

using UnitId = int32_t;
constexpr UnitId NONE = -1;

struct SaveAccess;   // EconomyRulesSave.h

struct Point {
	float x = 0;
	float z = 0;
};

// a text as one number both sides of the check compute alike: every step stays below two to the power 24, so the Lua's
// single-precision numbers hold it exactly (the stub's TextHash)
constexpr uint32_t HASH_FACTOR = 31;         // DESIGN: the check's text hash
constexpr uint32_t HASH_MODULUS = 65521;     // DESIGN: the check's text hash
inline float TextHash(std::string_view text) {
	uint32_t h = 0;
	for (const char c : text) h = (h * HASH_FACTOR + static_cast<unsigned char>(c)) % HASH_MODULUS;
	return static_cast<float>(h);
}

} // namespace KT1::Core::EconomyRules

#endif
