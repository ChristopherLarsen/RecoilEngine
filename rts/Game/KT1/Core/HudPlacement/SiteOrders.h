/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Keep previews and orders on the same snapped sites, in gesture order.
#pragma once

#include "Game/KT1/Core/Placement/PlacementRules.h"

#include <array>
#include <cmath>
#include <set>
#include <vector>

namespace KT1::Core::HudPlacement {

// Template stamps have no active engine command, so they must handle the
// same Shift release rule as ordinary build commands themselves (UI-139).
class StampHold {
	bool queued = false;
public:
	bool Keep(bool shift, bool issued, bool otherMode) {
		if (issued && shift) queued = true;
		return !otherMode && (shift || (!queued && !issued));
	}
};

// UI-GAP-003 R9: a refused site does not reserve space for later parts.
class Reservations {
	struct Pair { Placement::Rect block, place; };
	std::vector<Pair> kept;
public:
	bool Keep(Placement::Rect block, Placement::Rect place) {
		for (const auto& other : kept)
			if (Placement::SiteClash(block, place, other.block, other.place)) return false;
		kept.push_back({block, place});
		return true;
	}
};

struct SiteKeys {
	std::set<std::array<int, 4>> seen;
	bool First(int def, int facing, float x, float z) {
		const auto whole = [](float v) { return static_cast<int>(std::lround(v)); };
		return seen.insert({def, facing, whole(x), whole(z)}).second;
	}
};

// A dragged row, box or wall issues no order for a step that cannot be built; the other steps keep their order.
// PARITY: IssueBuildDragOrders gives a step an order only if USERUNIT_CanBeBuiltAt passes, for a single site too
// (faf-re moho/ui/UiRuntimeTypes.cpp:8713-8717, 8765-8768; moho/unit/core/UserUnit.cpp:3240: ground, structures, queued sites).
template<class Sites, class Refused>
void DropRefused(Sites& sites, Refused refused) { std::erase_if(sites, refused); }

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
