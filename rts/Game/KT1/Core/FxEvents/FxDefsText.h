/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS core: the small text lookups of the def tables (FxDefsPlan.h), for its two .cpp files. No engine include.

#ifndef KT1_FX_DEFS_TEXT_H
#define KT1_FX_DEFS_TEXT_H

#include <cstdint>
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

} // namespace KT1::Core::Fx::DefsText

#endif
