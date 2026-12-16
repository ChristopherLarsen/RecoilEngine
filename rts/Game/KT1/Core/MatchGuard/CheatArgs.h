/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <algorithm>
#include <charconv>
#include <cmath>
#include <optional>
#include <string_view>

namespace KT1::Core::MatchGuard {

// A malformed unit or army selection must never alias the valid id zero.
inline int CheatTarget(std::string_view token) {
	if (token.empty()) return -1;
	int id;
	const auto result = std::from_chars(token.data(), token.data() + token.size(), id);
	return result.ec == std::errc{} && result.ptr == token.data() + token.size() && id >= 0 ? id : -1;
}

inline std::optional<float> CheatNumber(std::string_view token) {
	if (token.starts_with('+')) {
		token.remove_prefix(1);
		if (token.starts_with('-')) return std::nullopt;
	}
	if (token.empty()) return std::nullopt;
	float n;
	const auto result = std::from_chars(token.data(), token.data() + token.size(), n);
	if (result.ec != std::errc{} || result.ptr != token.data() + token.size() || !std::isfinite(n)) return std::nullopt;
	return n;
}

inline bool TeleportPoint(std::string_view text, float& x, float& z) {
	const auto comma = text.find(',');
	if (!text.starts_with('@') || comma == std::string_view::npos) return false;
	const auto a = CheatNumber(text.substr(1, comma - 1));
	const auto b = CheatNumber(text.substr(comma + 1));
	if (!a || !b) return false;
	x = *a;
	z = *b;
	return true;
}

inline float TeleportHeight(float y, float startGround, float endGround, bool aboveWater) {
	if (aboveWater) {
		startGround = std::max(0.0f, startGround);
		endGround = std::max(0.0f, endGround);
	}
	return endGround + (y - startGround);
}

} // namespace KT1::Core::MatchGuard
