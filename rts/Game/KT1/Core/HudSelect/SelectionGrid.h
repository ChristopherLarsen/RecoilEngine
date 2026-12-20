/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// PARITY (audit-selection-panel): the multi-selection grid. One tile per unit kind, kinds bucketed by class,
// buckets in a fixed order, then the low-fuel air and idle-builder groups; tile clicks narrow or trim the selection.
#pragma once

#include <algorithm>
#include <map>
#include <tuple>
#include <vector>

namespace KT1::Core::HudSelect::Grid {

enum Bucket { OTHER, LAND, AIR, NAVAL, STRUCTURE, CONSTRUCTION, LOW_FUEL, IDLE_BUILDERS };

struct Member {
	int unit = -1, def = -1, tech = 1;
	bool land = false, air = false, naval = false, structure = false, construction = false;
	float fuel = -1.0f; // ratio; below zero means no fuel
	bool builder = false, idle = false;
};

struct Group {
	Bucket bucket = OTHER;
	int def = -1;          // -1 for the special groups
	std::vector<int> units;
	int Count() const { return static_cast<int>(units.size()); }
	bool ShowCount() const { return units.size() > 1; }
};

constexpr float LOW_FUEL_RATIO = 0.2f; // PARITY

// A kind falls in the last class bucket it matches, in the order other, land, air, naval, structure, construction.
inline Bucket BucketOf(const Member& m) {
	Bucket b = OTHER;
	if (m.land) b = LAND;
	if (m.air) b = AIR;
	if (m.naval) b = NAVAL;
	if (m.structure) b = STRUCTURE;
	if (m.construction) b = CONSTRUCTION;
	return b;
}

// Groups in display order: class buckets, inside each the lowest tech first (then def id), then low-fuel air, then idle builders.
inline std::vector<Group> Build(const std::vector<Member>& members, bool splitIdleBuilders) {
	std::map<std::tuple<int, int, int>, Group> kinds;
	Group lowFuel{LOW_FUEL, -1, {}}, idle{IDLE_BUILDERS, -1, {}};
	for (const Member& m: members) {
		if (m.air && m.fuel >= 0.0f && m.fuel < LOW_FUEL_RATIO) { lowFuel.units.push_back(m.unit); continue; }
		if (splitIdleBuilders && m.builder && m.idle) { idle.units.push_back(m.unit); continue; }
		const Bucket b = BucketOf(m);
		Group& g = kinds[{b, m.tech, m.def}];
		g.bucket = b;
		g.def = m.def;
		g.units.push_back(m.unit);
	}
	std::vector<Group> out;
	for (auto& [key, g]: kinds) out.push_back(std::move(g));
	if (!lowFuel.units.empty()) out.push_back(std::move(lowFuel));
	if (!idle.units.empty()) out.push_back(std::move(idle));
	return out;
}

// A spacer goes before a group whose bucket differs from the previous one.
inline bool SpacerBefore(const std::vector<Group>& groups, size_t i) {
	return i > 0 && i < groups.size() && groups[i].bucket != groups[i - 1].bucket;
}

enum class Button { LEFT, RIGHT };

// The new selection after clicking a tile. Left keeps only the group. Right removes the group; with improved
// deselection on, Shift+Right removes 1, Ctrl+Right 5, Ctrl+Shift+Right 10 of its units (from the back).
inline std::vector<int> Click(const std::vector<int>& selection, const Group& g, Button button, bool shift, bool ctrl, bool improved) {
	if (button == Button::LEFT) return g.units;
	size_t drop = g.units.size();
	if (improved && (shift || ctrl)) drop = std::min(drop, static_cast<size_t>(shift && ctrl ? 10 : ctrl ? 5 : 1));
	const std::vector<int> gone(g.units.end() - static_cast<long>(drop), g.units.end());
	std::vector<int> out;
	for (const int u: selection) if (std::find(gone.begin(), gone.end(), u) == gone.end()) out.push_back(u);
	return out;
}

// Paging: tiles per page and the number of pages for a grid of groups.
inline int Pages(int groups, int perPage) { return perPage <= 0 ? 0 : std::max(1, (groups + perPage - 1) / perPage); }

} // namespace KT1::Core::HudSelect::Grid
