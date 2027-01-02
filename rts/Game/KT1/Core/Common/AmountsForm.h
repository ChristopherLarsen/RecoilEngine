/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Common: which economy numbers a replay was recorded with. A replay holds orders only, so one from before the scale
// (docs/engine/rules/ecoscale.md) would play out as another match: its orders against other stores, prices and incomes. The game
// archive has one name in every release and its checksum only warns, so the demo header's version string says it:
// "<version> <branch>[ gs<N>] kt1-amounts<N>". Saves need no mark of their own: SaveFormat.h's number refuses the old ones.
// Standard library only.

#ifndef KT1_CORE_COMMON_AMOUNTS_FORM_H
#define KT1_CORE_COMMON_AMOUNTS_FORM_H

#include <charconv>
#include <string>
#include <string_view>

namespace KT1::Core {

// DESIGN: 2 = the played set's material at 0.5 and power at 0.05 of the original's; 1 = every recording without the mark.
// Raise it when a release changes the scale again.
inline constexpr int AMOUNTS_FORM = 2;
inline constexpr std::string_view AMOUNTS_TAG = " kt1-amounts";

inline std::string WithAmounts(std::string_view version, int form = AMOUNTS_FORM) {
	return std::string(version) + std::string(AMOUNTS_TAG) + std::to_string(form);
}

struct RecordedVersion {
	std::string_view engine;       // the version string without the mark
	int amounts = 1;
};
inline RecordedVersion SplitAmounts(std::string_view stamp) {
	const size_t at = stamp.rfind(AMOUNTS_TAG);
	if (at == std::string_view::npos) return {stamp, 1};
	const std::string_view digits = stamp.substr(at + AMOUNTS_TAG.size());
	int form = 0;
	const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), form);
	if (error != std::errc() || end != digits.data() + digits.size() || form < 1) return {stamp, 1};
	return {stamp.substr(0, at), form};
}

} // namespace KT1::Core

#endif
