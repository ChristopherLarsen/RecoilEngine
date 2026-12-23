/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: is a straight line open for a mover, engine-free (SupComGroundMoveType LineFits). The line is sampled a quarter of a map
// square apart, so most samples stand on the squares of the one before: those are not read again (match option kt1crowdfast 16).

#ifndef KT1_CORE_MOVE_LINE_SQUARES_H
#define KT1_CORE_MOVE_LINE_SQUARES_H

namespace KT1::Core::Move {

struct SquareBox {
	int x0, z0, x1, z1;   // the squares a footprint overlaps, the last ones included
	bool operator==(const SquareBox&) const = default;
};
struct MapSquare {
	int x, z;
	bool operator==(const MapSquare&) const = default;
};

// at(k): sample k of 1..steps. box(p, b): the squares under the footprint at p; false: it may not be there at all (tested at every
// sample, it depends on the point). blocked(b) and structure(s): answers that depend on the squares alone while the line is looked at.
// centre(p): the square the structure test is made at; structures false: not made. again: every sample reads its squares, as before.
template<typename At, typename Box, typename Blocked, typename Centre, typename Structure>
bool LineClear(int steps, bool structures, bool again, const At& at, const Box& box, const Blocked& blocked, const Centre& centre,
               const Structure& structure)
{
	SquareBox last = {}, b = {};
	MapSquare lastCentre = {};
	for (int k = 1; k <= steps; k++) {
		const auto p = at(k);
		if (!box(p, b))
			return false;
		if (again || k == 1 || !(b == last)) {
			if (blocked(b))
				return false;
			last = b;
		}
		if (!structures)
			continue;
		const MapSquare s = centre(p);
		if (again || k == 1 || !(s == lastCentre)) {
			if (structure(s))
				return false;
			lastCentre = s;
		}
	}
	return true;
}

} // namespace KT1::Core::Move

#endif
