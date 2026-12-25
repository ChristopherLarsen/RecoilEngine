/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 PTH-003: centres of standable footprints in the move-order fill.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace KT1::Core::Move {

struct ReachAxis {
	int span;
	float margin;

	// A fractional side covers the next square too. KeepInsideMap uses the larger
	// of the physical side and the unit def, even when the planner is narrower.
	static ReachAxis From(float side, int defSquares, int square) {
		return {std::max(1, int(std::ceil(side / square))), std::max(side, float(defSquares * square)) * 0.5f};
	}

	// Odd footprints stand in a cell centre. Even footprints stand on a cell boundary.
	float Centre(int cell, int square) const { return (cell + (span % 2) * 0.5f) * square; }

	int Nearest(float pos, int cells, int square) const {
		const float shift = (span % 2) ? 0.0f : 0.5f;
		return (pos == pos) ? int(std::clamp(pos / square + shift, 0.0f, float(cells - 1))) : 0;
	}

	// The current pose can be exactly against a map edge between grid centres.
	// Seed from the inward centre so a unit at a corner can leave without a diagonal jump.
	int Start(float pos, int cells, int square) const {
		const int first = int(std::ceil(margin / square - (span % 2) * 0.5f));
		const int last = cells - first - (span % 2);
		const int cell = Nearest(pos, cells, square);
		return first <= last ? std::clamp(cell, first, last) : cell;
	}

	bool Fits(int cell, int cells, int square) const {
		const float centre = Centre(cell, square);
		return centre >= margin && centre <= cells * square - margin;
	}
};

struct ReachGrid {
	ReachAxis x, z;

	static ReachGrid Oriented(float width, float depth, int defX, int defZ, int square, bool alongX) {
		const ReachAxis across = ReachAxis::From(width, defX, square);
		const ReachAxis along = ReachAxis::From(depth, defZ, square);
		return alongX ? ReachGrid{along, across} : ReachGrid{across, along};
	}
};

// 04-009: Lua rectangles round outward to map cells. Reference goal cells
// address the footprint origin, while the fill indexes the footprint centre.
struct ReachGoal {
	int x0, z0, x1, z1; // inclusive indices
	static ReachGoal Rectangle(float ax, float az, float bx, float bz, int fx, int fz, int w, int h, int square) {
		const auto edge = [square](float pos, int size, bool upper) {
			const float cell = std::clamp(pos / square, -1.0f, float(size + 1));
			return upper ? int(std::ceil(cell)) - 1 : int(std::floor(cell));
		};
		const int x = edge(std::min(ax, bx), w, false), z = edge(std::min(az, bz), h, false);
		return {x + fx / 2, z + fz / 2,
			std::max(x, edge(std::max(ax, bx), w, true)) + fx / 2,
			std::max(z, edge(std::max(az, bz), h, true)) + fz / 2};
	}
	// 04-008: aircraft fly straight to a perimeter cell. Inside the
	// rectangle, resolve equal distances by lower x and then lower z.
	std::pair<int, int> NearestPerimeter(int x, int z) const {
		if (!Contains(x, z)) return {std::clamp(x, x0, x1), std::clamp(z, z0, z1)};
		const int d = std::min({x - x0, z - z0, z1 - z, x1 - x});
		if (x - x0 == d) return {x0, z};
		if (z - z0 == d) return {x, z0};
		if (z1 - z == d) return {x, z1};
		return {x1, z};
	}
	bool Contains(int x, int z) const { return x >= x0 && x <= x1 && z >= z0 && z <= z1; }
	std::int64_t DistanceSq(int x, int z) const {
		const std::int64_t dx = x - std::clamp(x, x0, x1), dz = z - std::clamp(z, z0, z1);
		return dx * dx + dz * dz;
	}
	// no square of the map is farther: the distance grows outward, so a corner is the farthest
	std::int64_t FarthestSq(int w, int h) const {
		return std::max({DistanceSq(0, 0), DistanceSq(w - 1, 0), DistanceSq(0, h - 1), DistanceSq(w - 1, h - 1)});
	}
};

// Rank actual stop points, independently of which flood traversal discovered them first.
struct ReachRank {
	float goalSq, startSq;
	int index;

	static ReachRank At(float x, float z, int index, float gx, float gz, float sx, float sz) {
		const float dx = x - gx, dz = z - gz, ux = x - sx, uz = z - sz;
		return {dx * dx + dz * dz, ux * ux + uz * uz, index};
	}

	bool Before(const ReachRank& other) const {
		if (goalSq != other.goalSq) return goalSq < other.goalSq;
		if (startSq != other.startSq) return startSq < other.startSq;
		return index < other.index;
	}
};

} // namespace KT1::Core::Move
