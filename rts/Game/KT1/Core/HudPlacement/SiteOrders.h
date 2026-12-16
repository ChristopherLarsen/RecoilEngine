/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Keep previews and orders on the same snapped sites, in gesture order.
#pragma once

#include <array>
#include <cmath>
#include <set>
#include <vector>

namespace KT1::Core::HudPlacement {

struct SiteKeys {
	std::set<std::array<int, 4>> seen;
	bool First(int def, int facing, float x, float z) {
		const auto whole = [](float v) { return static_cast<int>(std::lround(v)); };
		return seen.insert({def, facing, whole(x), whole(z)}).second;
	}
};

// A mixed selection can start its queues on different parts of the same template.
// Skipped and duplicate sites consume no builder's first (unshifted) order.
template<class Sites, class CanBuild, class Give>
bool IssueSites(const Sites& sites, const std::vector<int>& builders, bool append, CanBuild canBuild, Give give) {
	SiteKeys keys;
	std::set<int> started;
	for (const auto& s: sites) {
		if (!s.verdict.reason.empty() || !keys.First(s.def, s.facing, s.x, s.z)) continue;
		std::vector<int> first, later;
		for (int u: builders) {
			if (!canBuild(u, s.def)) continue;
			const bool fresh = started.insert(u).second;
			(append || !fresh ? later : first).push_back(u);
		}
		if (!first.empty()) give(first, s, false);
		if (!later.empty()) give(later, s, true);
	}
	return !started.empty();
}

} // namespace KT1::Core::HudPlacement
