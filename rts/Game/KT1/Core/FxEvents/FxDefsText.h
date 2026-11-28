/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS core: the small text lookups of the def tables (FxDefsPlan.h), for its .cpp files. No engine include.

#ifndef KT1_FX_DEFS_TEXT_H
#define KT1_FX_DEFS_TEXT_H

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Game/KT1/Core/FxEvents/FxDefsPlan.h"

namespace KT1::Core::Fx::DefsText {

// nullptr: the key is not there (the Lua's nil; an empty value is a value)
inline const std::string* Find(const FxTextMap& map, std::string_view key) {
	const auto it = map.find(key);
	return it == map.end() ? nullptr : &it->second;
}

// the value, or `def` when the key is not there
inline std::string_view Value(const FxTextMap& map, std::string_view key, std::string_view def = {}) {
	const std::string* found = Find(map, key);
	return found == nullptr ? def : std::string_view(*found);
}

// the place of `name` in the list; -1: not there
inline int32_t IndexOf(const std::vector<std::string>& list, std::string_view name) {
	for (size_t i = 0; i < list.size(); ++i)
		if (list[i] == name) return static_cast<int32_t>(i);
	return -1;
}

// weapon effect tiers in the order of Tier (customParams fx_scale)
inline constexpr std::array<std::string_view, 4> TIER_NAMES = {"s", "m", "l", "xl"};   // DESIGN: one per Tier

// customParams fx_scale's place; an unknown scale is the smallest, as the Lua's TIER_INDEX[scale] or 1
inline int32_t TierOf(std::string_view scale) {
	const auto found = std::find(TIER_NAMES.begin(), TIER_NAMES.end(), scale);
	return found == TIER_NAMES.end() ? 0 : static_cast<int32_t>(found - TIER_NAMES.begin());
}

// the Lua's tonumber of a custom parameter
inline std::optional<float> Number(const std::string* text) {
	if (text == nullptr) return std::nullopt;
	const char* begin = text->c_str();
	char* end = nullptr;
	const float value = std::strtof(begin, &end);
	if (end == begin) return std::nullopt;
	while (std::isspace(static_cast<unsigned char>(*end)) != 0) ++end;
	if (*end != 0) return std::nullopt;
	return value;
}

} // namespace KT1::Core::Fx::DefsText

#endif
