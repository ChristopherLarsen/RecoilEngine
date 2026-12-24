/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Keep previews and orders on the same snapped sites, in gesture order.
#pragma once

#include "Game/KT1/Core/Placement/PlacementRules.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <set>
#include <unordered_map>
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

// Sites in a grid of cells: a new one is compared only with those in its own cells, so a long row costs no more a site.
class SiteGrid {
	static constexpr float CELL = 64;   // DESIGN: elmos; any size gives the same answers
	struct Pair { Placement::Rect block, place; };
	std::vector<Pair> sites;
	std::unordered_map<uint64_t, std::vector<uint32_t>> cells;   // places in `sites`
	// calls each(cell) for the cells under both rectangles until it gives true
	template<class Each> static bool AnyCell(const Placement::Rect& a, const Placement::Rect& b, Each each) {
		const auto cell = [](float v) { return static_cast<int32_t>(std::floor(v / CELL)); };
		const int32_t x2 = cell(std::max(a.x2, b.x2)), z2 = cell(std::max(a.z2, b.z2));
		for (int32_t x = cell(std::min(a.x1, b.x1)); x <= x2; ++x)
			for (int32_t z = cell(std::min(a.z1, b.z1)); z <= z2; ++z)
				if (each(static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32 | static_cast<uint32_t>(z))) return true;
		return false;
	}
public:
	void Add(const Placement::Rect& block, const Placement::Rect& place) {
		AnyCell(block, place, [&](uint64_t cell) { cells[cell].push_back(static_cast<uint32_t>(sites.size())); return false; });
		sites.push_back({block, place});
	}
	bool Clash(const Placement::Rect& block, const Placement::Rect& place) const {
		return AnyCell(block, place, [&](uint64_t cell) {
			const auto it = cells.find(cell);
			return it != cells.end() && std::any_of(it->second.begin(), it->second.end(), [&](uint32_t i) {
				return Placement::SiteClash(block, place, sites[i].block, sites[i].place);
			});
		});
	}
};

// UI-GAP-003 R9: a refused site does not reserve space for later parts.
class Reservations {
	SiteGrid kept;
public:
	bool Keep(const Placement::Rect& block, const Placement::Rect& place) {
		if (kept.Clash(block, place)) return false;
		kept.Add(block, place);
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
