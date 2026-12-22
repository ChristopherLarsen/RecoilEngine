/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Reclaim labels (18-093 to 18-097). World bounds in elmos, projected positions and merge distance in screen pixels.

#ifndef KT1_CORE_HUD_PANELS_RECLAIM_H
#define KT1_CORE_HUD_PANELS_RECLAIM_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

namespace KT1::Core::HudPanels {

inline bool ReclaimRequested(bool toggled, bool shift, bool ctrl, bool armed) {
	return toggled || armed || (shift && ctrl);   // 02-052: Shift alone shows queued orders
}

inline bool InReclaimArea(float x, float z, float width, float depth, const float (&rect)[4]) {
	if (!(x >= 0.0f && x <= width && z >= 0.0f && z <= depth)) return false;
	if (rect[2] <= rect[0] || rect[3] <= rect[1]) return true;   // no playable rectangle supplied
	return x >= rect[0] && x <= rect[2] && z >= rect[1] && z <= rect[3];
}

inline bool ReclaimAnchorVisible(float x, float y, float z, float width, float height) {
	return z >= 0.0f && z < 1.0f && x >= 0.0f && x < width && y >= 0.0f && y < height;
}

struct ReclaimLabel { float x, y, metal; };

// The lifted points are screen pixels. Only the containing cell and its eight neighbours can be in reach.
class ReclaimCells {
	using Key = std::uint64_t;
	static Key Cell(int x, int y) {
		return (static_cast<Key>(static_cast<std::uint32_t>(x)) << 32) | static_cast<std::uint32_t>(y);
	}
	Key Cell(const ReclaimLabel& point) const {
		return Cell(static_cast<int>(point.x / side), static_cast<int>(point.y / side));
	}
	const float side;
	std::unordered_multimap<Key, std::size_t> cells;

public:
	ReclaimCells(float reach, std::size_t reserve): side(std::max(1.0f, reach)) {
		if (reserve != 0) cells.reserve(reserve);
	}
	void Add(const ReclaimLabel& point, std::size_t index) { cells.emplace(Cell(point), index); }
	void Move(const ReclaimLabel& before, const ReclaimLabel& after, std::size_t index) {
		const Key from = Cell(before), to = Cell(after);
		if (from == to) return;
		auto [it, end] = cells.equal_range(from);
		for (; it != end; ++it) {
			if (it->second != index) continue;
			auto entry = cells.extract(it);
			entry.key() = to;
			cells.insert(std::move(entry));
			return;
		}
	}
	template<class Visit>
	void Nearby(const ReclaimLabel& point, Visit visit) const {
		const int x = static_cast<int>(point.x / side), y = static_cast<int>(point.y / side);
		for (int row = y - 1; row <= y + 1; ++row) {
			for (int col = x - 1; col <= x + 1; ++col) {
				auto [it, end] = cells.equal_range(Cell(col, row));
				for (; it != end; ++it) visit(it->second);
			}
		}
	}
};

// PARITY (RND-003 R13, rnd.label_cap; FAF lua/ui/game/reclaim.lua 38, MaxLabels): the most labels drawn, the largest by metal
constexpr std::size_t RECLAIM_LABELS = 1000;

// Largest first, with reproducible seeds when equally valuable features enter the view in a different order.
// Pack the sums into the front of the same array. A group of small props can outrank a single large wreck.
inline void BatchReclaim(std::vector<ReclaimLabel>& labels, float reach, std::size_t most = RECLAIM_LABELS) {
	const auto largest = [](const ReclaimLabel& a, const ReclaimLabel& b) {
		if (a.metal != b.metal) return a.metal > b.metal;
		return a.x != b.x ? a.x < b.x : a.y < b.y;
	};
	std::sort(labels.begin(), labels.end(), largest);
	if (reach > 0.0f) {
		constexpr std::size_t DIRECT = 128;   // DESIGN: skip hash lookups for small views
		const bool indexed = labels.size() > DIRECT;
		ReclaimCells cells(reach, indexed ? std::min(labels.size(), most) : 0);
		std::size_t groups = 0;
		for (const auto point: labels) {
			std::size_t first = groups;
			const auto consider = [&](std::size_t i) {
				if (i >= first) return;   // original seed order, independent of cell traversal
				const float dx = point.x - labels[i].x, dy = point.y - labels[i].y;
				if (dx * dx + dy * dy <= reach * reach) first = i;
			};
			if (indexed) cells.Nearby(point, consider);
			else for (std::size_t i = 0; i < first; ++i) consider(i);
			if (first == groups) {
				if (indexed) cells.Add(point, groups);
				labels[groups++] = point;
				continue;
			}
			auto& g = labels[first];
			const auto before = g;
			g.metal += point.metal;
			const float share = point.metal / g.metal;
			g.x += (point.x - g.x) * share;
			g.y += (point.y - g.y) * share;
			if (indexed) cells.Move(before, g, first);
		}
		if (groups < labels.size()) {
			labels.resize(groups);
			std::sort(labels.begin(), labels.end(), largest);
		}
	}
	if (labels.size() > most) labels.resize(most);
}

} // namespace KT1::Core::HudPanels

#endif
