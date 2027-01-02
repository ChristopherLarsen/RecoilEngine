/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The option "Factories start on repeat when first selected": each factory once. Any repeat order marks the factory; the mark is
// part of the match, so a save keeps it and a player who comes back finds it. No engine include.

#ifndef KT1_CORE_HUD_BUILD_REPEAT_SELECT_H
#define KT1_CORE_HUD_BUILD_REPEAT_SELECT_H

#include <map>

namespace KT1::Core::HudBuild {

inline constexpr const char* REPEAT_GIVEN = "kt1_repeat_given";   // DESIGN: the unit rules param

class RepeatSelect {
public:
	// a factory is selected: whether repeat is switched on now. marked: it has had a repeat order
	bool Starts(int unit, bool marked, int frame) {
		constexpr int UNDERWAY = 150;      // DESIGN: frames an order may take to arrive; after that the mark alone counts
		if (marked) {
			sent.erase(unit);
			return false;
		}
		const auto at = sent.find(unit);
		if (at != sent.end() && frame - at->second < UNDERWAY) return false;
		sent[unit] = frame;
		return true;
	}

private:
	std::map<int, int> sent;
};

} // namespace KT1::Core::HudBuild

#endif
