/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Common: the sim rate a version stamp names. SpringVersion::GetSync() adds " gs<N>" when the engine does not step 30
// times a second, so a replay, a save and a player of another rate can be told apart by the stamp alone.
// Standard library only.

#ifndef KT1_CORE_COMMON_STAMP_RATE_H
#define KT1_CORE_COMMON_STAMP_RATE_H

#include <string_view>

namespace KT1::Core {

inline constexpr int UNSTAMPED_RATE = 30;   // KT1 lint: allow frame-literal the rate of every stamp without " gs<N>"

// "<version> <branch>[ gs<N>][ <what a save adds>]": N, or 30 when the stamp names no rate
inline constexpr int StampRate(std::string_view stamp) {
	constexpr std::string_view TAG = " gs";
	for (size_t at = stamp.find(TAG); at != std::string_view::npos; at = stamp.find(TAG, at + 1)) {
		size_t i = at + TAG.size();
		int n = 0;
		for (; i < stamp.size() && stamp[i] >= '0' && stamp[i] <= '9' && n < 100000; ++i) n = n * 10 + (stamp[i] - '0');
		if (n > 0 && (i == stamp.size() || stamp[i] == ' ')) return n;
	}
	return UNSTAMPED_RATE;
}

} // namespace KT1::Core

#endif
