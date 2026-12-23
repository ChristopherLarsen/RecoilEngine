// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace KT1::Audio {

using CueMap = std::map<std::string, std::vector<std::string>, std::less<>>;
using CueOverrides = std::map<std::string, std::map<std::string, std::string, std::less<>>, std::less<>>;
// An absent index gives the same result as an unpopulated Lua list slot.
using RandomIndex = std::function<std::optional<std::size_t>(std::size_t)>;

struct CueClass {
	std::optional<std::string_view> family;
	std::optional<std::string_view> size;
	std::optional<std::string_view> voiceKind;
};

struct CueSelection {
	std::optional<std::string> item;
	std::string key;
};

struct CueQuery {
	std::string_view event;
	CueClass classification;
	std::optional<std::string_view> faction;
	std::optional<std::string_view> variant;
	std::optional<std::string_view> directKey;
	std::optional<std::string_view> unitName;
	std::optional<std::string_view> weaponSize;   // of an impact: the weapon's, not the unit's
};

// Each multi-item selection draws once, including the base selection before a unit override.
std::optional<CueSelection> SelectMappedCue(const CueMap& cues, const CueOverrides& overrides,
	const CueQuery& query, const RandomIndex& chooseIndex);

} // namespace KT1::Audio
