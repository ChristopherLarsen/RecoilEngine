/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Placement core: see DepositCells.h. The float operations are in the Lua's order.

#include "DepositCells.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::Placement {

namespace {

constexpr float EDGE = 1e-3f;            // DESIGN: slack for "on the edge" and "inside"
constexpr float SIZE_SLACK = 1e-6f;      // DESIGN: a footprint a hair under whole cells counts them
constexpr float TIE = 1e-9f;             // DESIGN: halfway between two grid lines, nearer of two centres
constexpr float HALF = 0.5f;             // DESIGN: halves
constexpr float SQUARE = 8.0f;           // REQ OUT-0001: elmos of one engine square
constexpr float HALF_SQUARE = 4.0f;      // REQ OUT-0001: half of it
constexpr int DEFAULT_SQUARES = 2;       // DESIGN: a def with no footprint

// BLD-001 R10: the footprint's low edge snaps to the nearest cell line; a tie to the even line, or up
float SnapAxis(float v, float size, float cell, bool tieUp) {
	float n = std::floor(size / cell + SIZE_SLACK);
	if (n == 0) n = 1;
	const float edge = v / cell - n * HALF;
	const float f = std::floor(edge);
	const float r = edge - f;
	float line = f + 1;
	if (std::fabs(r - HALF) < TIE) line = (tieUp || std::fmod(f, 2.0f) != 0) ? f + 1 : f;   // KT1 lint: allow number-label even or odd
	else if (r < HALF) line = f;
	return (line + n * HALF) * cell;
}

// the grid of a kind: 8 elmos for a fine kind or one of a single square, else the build grid
float CellFor(Half half, float cell, bool fine) {
	if (fine) return std::min(cell, SQUARE);
	const bool one = half.x > 0 && half.z > 0 && half.x + half.x <= SQUARE + EDGE && half.z + half.z <= SQUARE + EDGE;
	return one ? std::min(cell, SQUARE) : cell;
}

} // namespace

bool Overlap(const Rect& a, const Rect& b) { return a.x1 < b.x2 - EDGE && b.x1 < a.x2 - EDGE && a.z1 < b.z2 - EDGE && b.z1 < a.z2 - EDGE; }

bool Inside(const Rect& a, const Rect& b) { return a.x1 >= b.x1 - EDGE && a.z1 >= b.z1 - EDGE && a.x2 <= b.x2 + EDGE && a.z2 <= b.z2 + EDGE; }

bool Nested(const Rect& site, const Rect& deposit) { return Inside(deposit, site) || Inside(site, deposit); }

Rect Around(float x, float z, Half half) { return {x - half.x, z - half.z, x + half.x, z + half.z}; }

Half FootprintHalf(int xsize, int zsize, int facing) {
	const float x = static_cast<float>(xsize > 0 ? xsize : DEFAULT_SQUARES) * HALF_SQUARE;
	const float z = static_cast<float>(zsize > 0 ? zsize : DEFAULT_SQUARES) * HALF_SQUARE;
	return (facing == 1 || facing == 3) ? Half{z, x} : Half{x, z};   // KT1 lint: allow number-label the east and west facings
}

void Snap(float x, float z, Half half, float cell, bool fine, float& outX, float& outZ) {
	const float grid = CellFor(half, cell, fine);
	const bool up = grid < cell && !fine;
	outX = SnapAxis(x, half.x + half.x, grid, up);
	outZ = SnapAxis(z, half.z + half.z, grid, up);
}

float SnapSquareLine(float v, int squares) { return SnapAxis(v, static_cast<float>(std::max(squares, 1)) * SQUARE, SQUARE, false); }

void SnapKind(float x, float z, int xsize, int zsize, int facing, float cell, bool fine, float& outX, float& outZ) {
	Snap(x, z, FootprintHalf(xsize, zsize, facing), cell, fine, outX, outZ);
}

Rect DepositRect(const Deposit& d, float cell) {
	if (d.nx == 0 && d.nz == 0) {
		const float i = std::floor(d.x / cell), j = std::floor(d.z / cell);
		return {i * cell, j * cell, (i + 1) * cell, (j + 1) * cell};
	}
	const Half half{static_cast<float>(std::max(1, d.nx)) * cell * HALF, static_cast<float>(std::max(1, d.nz)) * cell * HALF};
	return Around(d.x, d.z, half);
}

Deposit OnSquareCentre(const Deposit& deposit, float cell, int squares) {
	const Rect r = DepositRect(deposit, cell);
	const auto centre = [squares](float lo, float hi) { return SnapSquareLine((lo + hi) * HALF, squares); };
	return {centre(r.x1, r.x2), centre(r.z1, r.z2), std::max(1, deposit.nx), std::max(1, deposit.nz)};
}

int Find(std::span<const Deposit> deposits, const Rect& rect, float cell) {
	for (size_t i = 0; i < deposits.size(); ++i)
		if (Nested(rect, DepositRect(deposits[i], cell))) return static_cast<int>(i);
	return -1;
}

bool SkirtOver(std::span<const Deposit> deposits, const Rect& skirt, float cell, int squares) {
	const float grown = static_cast<float>(squares) * SQUARE;   // half the deposit and half of it again
	return std::any_of(deposits.begin(), deposits.end(), [&](const Deposit& d) {
		const Rect r = DepositRect(d, cell);
		return Overlap(skirt, Around((r.x1 + r.x2) * HALF, (r.z1 + r.z2) * HALF, {grown, grown}));
	});
}

int OnCell(std::span<const Deposit> deposits, float x, float z, float cell, float slack) {
	const float t = std::max(EDGE, slack);
	int best = -1;
	float bestDist = 0;
	for (size_t i = 0; i < deposits.size(); ++i) {
		const Rect c = DepositRect(deposits[i], cell);
		if (!(x >= c.x1 - t && x <= c.x2 + t && z >= c.z1 - t && z <= c.z2 + t)) continue;
		const float cx = (c.x1 + c.x2) * HALF, cz = (c.z1 + c.z2) * HALF;
		const float dist = (cx - x) * (cx - x) + (cz - z) * (cz - z);
		if (best < 0 || dist < bestDist - TIE) {
			best = static_cast<int>(i);
			bestDist = dist;
		}
	}
	return best;
}

} // namespace KT1::Core::Placement
