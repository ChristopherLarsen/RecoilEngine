/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: the grids behind Grids.h (ord_orders.lua RS.Mark and RS.Near; RS.SGAdd, RS.SGDel and the cell walk of
// RS.Structs; LUA-FREE S10). No engine include.

#include "Grids.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::Orders {

namespace {

// a range of cell numbers, inclusive; empty when from > to
struct Span {
	int32_t from = 0;
	int32_t to = -1;   // DESIGN: -1, empty
};

// the cells floor((v - r) / cell) .. floor((v + r) / cell) that lie within lo .. hi; none: empty (as is a NaN)
Span Clipped(float v, float r, float cell, int32_t lo, int32_t hi) {
	const float a = std::floor((v - r) / cell);
	const float b = std::floor((v + r) / cell);
	const float low = static_cast<float>(lo);
	const float high = static_cast<float>(hi);
	if (!(a <= high && b >= low))
		return {};
	return {static_cast<int32_t>(std::max(a, low)), static_cast<int32_t>(std::min(b, high))};
}

// the cell of v, held within 0 .. count - 1 (a NaN: 0)
int32_t Held(float v, float cell, int32_t count) {
	const float c = std::floor(v / cell);
	if (!(c >= 0))
		return 0;
	return static_cast<int32_t>(std::min(c, static_cast<float>(count - 1)));
}

int32_t CellsAlong(float size, float cell) {
	return static_cast<int32_t>(std::floor(std::max(size, 0.0f) / cell)) + 1;
}

} // namespace

// ---- where something that blocks appeared or went -------------------------------------------------------------------

void ChangeGrid::Init(float mapX, float mapZ, float cellElmo, float marginElmo) {
	cell = std::max(cellElmo, 1.0f);
	first = static_cast<int32_t>(std::ceil(std::max(marginElmo, 0.0f) / cell));
	wide = CellsAlong(mapX, cell) + first + first;
	deep = CellsAlong(mapZ, cell) + first + first;
	cells.assign(static_cast<size_t>(wide) * static_cast<size_t>(deep), NO_STEP);
}

// Lua RS.Mark: changes[cell] = f for every cell the square touches
void ChangeGrid::Mark(float x, float z, float radius, Step step) {
	if (cells.empty())
		return;
	const Span sx = Clipped(x, radius, cell, -first, wide - first - 1);
	const Span sz = Clipped(z, radius, cell, -first, deep - first - 1);
	for (int32_t cx = sx.from; cx <= sx.to; ++cx) {
		for (int32_t cz = sz.from; cz <= sz.to; ++cz)
			cells[(cx + first) * deep + (cz + first)] = step;
	}
}

// Lua RS.Near: a cell with t and t >= since
bool ChangeGrid::Near(float x, float z, float reach, Step since) const {
	if (cells.empty())
		return false;
	const Span sx = Clipped(x, reach, cell, -first, wide - first - 1);
	const Span sz = Clipped(z, reach, cell, -first, deep - first - 1);
	for (int32_t cx = sx.from; cx <= sx.to; ++cx) {
		for (int32_t cz = sz.from; cz <= sz.to; ++cz) {
			const Step t = cells[(cx + first) * deep + (cz + first)];
			if (t != NO_STEP && t >= since)
				return true;
		}
	}
	return false;
}

std::vector<int32_t> ChangeGrid::CellsOf(const std::vector<int32_t>& squares, int32_t mapSquares, float squareElmo, float margin) const {
	std::vector<int32_t> found;
	if (cells.empty() || mapSquares <= 0)
		return found;
	std::vector<uint8_t> hit(cells.size(), 0);
	for (const int32_t i: squares) {
		const float x = (static_cast<float>(i % mapSquares) + 0.5f) * squareElmo;
		const float z = (static_cast<float>(i / mapSquares) + 0.5f) * squareElmo;
		const Span sx = Clipped(x, margin, cell, -first, wide - first - 1);
		const Span sz = Clipped(z, margin, cell, -first, deep - first - 1);
		for (int32_t cx = sx.from; cx <= sx.to; ++cx) {
			for (int32_t cz = sz.from; cz <= sz.to; ++cz)
				hit[(cx + first) * deep + (cz + first)] = 1;
		}
	}
	for (size_t k = 0; k < hit.size(); ++k) {
		if (hit[k] != 0)
			found.push_back(static_cast<int32_t>(k));
	}
	return found;
}

bool ChangeGrid::AnySince(const std::vector<int32_t>& areaCells, Step since) const {
	return std::any_of(areaCells.begin(), areaCells.end(), [&](int32_t k) {
		return k >= 0 && static_cast<size_t>(k) < cells.size() && cells[k] != NO_STEP && cells[k] >= since;
	});
}

bool ChangeGrid::Within(const std::vector<int32_t>& areaCells, float x, float z) const {
	const Span sx = Clipped(x, 0, cell, -first, wide - first - 1);
	const Span sz = Clipped(z, 0, cell, -first, deep - first - 1);
	return sx.from <= sx.to && sz.from <= sz.to
		&& std::binary_search(areaCells.begin(), areaCells.end(), (sx.from + first) * deep + (sz.from + first));
}

// ---- the immobile units ---------------------------------------------------------------------------------------------

void StructureGrid::Init(float mapX, float mapZ, float cellElmo, int32_t maxUnits) {
	cell = std::max(cellElmo, 1.0f);
	wide = CellsAlong(mapX, cell);
	deep = CellsAlong(mapZ, cell);
	cells.assign(static_cast<size_t>(wide) * static_cast<size_t>(deep), {});
	cellOf.assign(static_cast<size_t>(std::max(maxUnits, 0)), -1);   // DESIGN: -1, not in the grid
}

// Lua RS.SGAdd
void StructureGrid::Add(UnitId unit, float x, float z) {
	if (unit < 0 || unit >= static_cast<UnitId>(cellOf.size()))
		return;
	Remove(unit);
	const int32_t at = Held(x, cell, wide) * deep + Held(z, cell, deep);
	cells[at].push_back(unit);
	cellOf[unit] = at;
}

// Lua RS.SGDel
void StructureGrid::Remove(UnitId unit) {
	if (unit < 0 || unit >= static_cast<UnitId>(cellOf.size()) || cellOf[unit] < 0)
		return;
	std::vector<UnitId>& in = cells[cellOf[unit]];
	in.erase(std::remove(in.begin(), in.end(), unit), in.end());
	cellOf[unit] = -1;   // DESIGN: -1, not in the grid
}

// the cell walk of Lua RS.Structs
void StructureGrid::Candidates(float x, float z, float reach, std::vector<UnitId>& out) const {
	if (cells.empty())
		return;
	const int32_t x0 = Held(x - reach, cell, wide);
	const int32_t x1 = Held(x + reach, cell, wide);
	const int32_t z0 = Held(z - reach, cell, deep);
	const int32_t z1 = Held(z + reach, cell, deep);
	for (int32_t cx = x0; cx <= x1; ++cx) {
		for (int32_t cz = z0; cz <= z1; ++cz) {
			const std::vector<UnitId>& in = cells[cx * deep + cz];
			out.insert(out.end(), in.begin(), in.end());
		}
	}
}

} // namespace KT1::Core::Orders
