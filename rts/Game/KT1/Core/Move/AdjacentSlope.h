/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: when a cell is too steep to enter (DS-000255, MOV-009 v10 R11), engine-free, tested in Test/Move.
// PARITY (faf-re STIMap footprint occupancy; community patched original): the largest height difference between two corners
// that share an edge of the cell, against the footprint's MaxSlope. The corner-to-corner diagonal does not count, so a slope that
// runs diagonally over the cells is passable up to 1.41 times the gradient. A rise equal to the limit is passable.
// A move class keeps its limit as 1 - cos(angle); the comparison is done on squares, with no root or division.

#ifndef KT1_CORE_MOVE_ADJACENT_SLOPE_H
#define KT1_CORE_MOVE_ADJACENT_SLOPE_H

namespace KT1::Core::Move {

// the limit reaches us through degrees and a cosine, so an exact 0.75 comes back a few bits off
inline constexpr float SLOPE_EDGE_TOLERANCE = 1.0002f; // DESIGN: one part in ten thousand of the rise

// the largest rise along an edge; h00 and h10 share an edge, h00 and h11 do not
inline float AdjacentRise(float h00, float h10, float h01, float h11) {
	const auto abs = [](float v) { return (v < 0.0f) ? -v : v; };
	const auto most = [](float a, float b) { return (a > b) ? a : b; };
	return most(most(abs(h10 - h00), abs(h11 - h01)), most(abs(h01 - h00), abs(h11 - h10)));
}

// rise over the cell's side is steeper than the class limit (1 - cos of the angle; 1 or more: no limit)
inline bool TooSteep(float rise, float cellSide, float maxSlope) {
	const float c = 1.0f - maxSlope;
	if (!(c > 0.0f))
		return false;
	return rise * rise * (c * c) > cellSide * cellSide * (1.0f - c * c) * SLOPE_EDGE_TOLERANCE;
}

// W021: a square a land class can enter by its four corners alone: dry at the lowest, no edge too steep. False says nothing.
inline bool PlainGround(float h00, float h10, float h01, float h11, float cellSide, float maxSlope, float depth) {
	const float row0 = (h00 < h10) ? h00 : h10, row1 = (h01 < h11) ? h01 : h11;
	const float lowest = (row0 < row1) ? row0 : row1;
	return lowest > 0.0f && depth >= 0.0f && !TooSteep(AdjacentRise(h00, h10, h01, h11), cellSide, maxSlope);
}

} // namespace KT1::Core::Move

#endif
