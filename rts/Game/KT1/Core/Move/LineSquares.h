/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: is a straight line open for a mover, engine-free (SupComGroundMoveType LineFits). The line is sampled a quarter of a map
// square apart, so most samples stand on squares the one before stood on: those are not read again (match option kt1crowdfast 16).

#ifndef KT1_CORE_MOVE_LINE_SQUARES_H
#define KT1_CORE_MOVE_LINE_SQUARES_H

#include <algorithm>

namespace KT1::Core::Move {

struct SquareBox {
	int x0, z0, x1, z1;   // the squares a footprint overlaps, the last ones included
	bool operator==(const SquareBox&) const = default;
};
struct MapSquare {
	int x, z;
	bool operator==(const MapSquare&) const = default;
};

// whether read(part) holds for a part of b that lies outside seen (nullptr: for b). For an answer that is true of a box when it is true
// of any square in it, and is known to be false for seen
template<typename Read>
bool AnyNew(const SquareBox& b, const SquareBox* seen, const Read& read)
{
	if (seen == nullptr || seen->x1 < b.x0 || seen->x0 > b.x1 || seen->z1 < b.z0 || seen->z0 > b.z1)
		return read(b);
	const int z0 = std::max(b.z0, seen->z0), z1 = std::min(b.z1, seen->z1);
	return (b.z0 < z0 && read(SquareBox{b.x0, b.z0, b.x1, z0 - 1})) || (z1 < b.z1 && read(SquareBox{b.x0, z1 + 1, b.x1, b.z1}))
		|| (b.x0 < seen->x0 && read(SquareBox{b.x0, z0, seen->x0 - 1, z1})) || (seen->x1 < b.x1 && read(SquareBox{seen->x1 + 1, z0, b.x1, z1}));
}

// what a walk along a line knows of the footprint's last place on it, which was open
struct FootSeen {
	SquareBox ground = {}, under = {};   // the squares tested for the ground and for structures
	bool any = false;                    // there was a last place
	bool bare = false;                   // no object at all on under
};

// at(k): sample k of 1..steps. box(p, b): the squares under the footprint at p; false: it may not be there at all (tested at every
// sample, it depends on the point). blocked(b) and structure(s): answers that depend on the squares alone while the line is looked at;
// blocked(b) is true when any square of b is.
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
			if (AnyNew(b, (again || k == 1)? nullptr: &last, blocked))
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
