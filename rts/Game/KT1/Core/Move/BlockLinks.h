/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <cstdint>

// rr-052 (card MO2): the ways between neighbouring blocks of the coarse path map that a change of the ground touches.
// PARITY: faf-re sim/COGrid.cpp:916-954, path/PathTables.cpp:1745-1775: what is built or removed marks every path cluster it covers, and the
// next search works those out again. So no long route leads through a structure.
namespace KT1::Core::Move {

struct LinkStep { int x, z; };
// in the order of PATHDIR_LEFT .. PATHDIR_LEFT_DOWN (Sim/Path/HAPFS/PathConstants.h)
inline constexpr LinkStep LINK_STEPS[8] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};

// sideX, sideZ: the block's place against the changed blocks: -1 before them, 0 among them, 1 past them.
// The bits (1 << direction) of the links from it whose way lies partly in a changed block. The way of a link is searched in the rectangle of its
// two blocks, so a slanting one touches the two blocks beside it as well.
inline constexpr std::uint8_t LinksTouched(int sideX, int sideZ)
{
	std::uint8_t links = 0;
	for (int dir = 0; dir < 8; ++dir) {
		const bool x = sideX == 0 || LINK_STEPS[dir].x == -sideX;
		const bool z = sideZ == 0 || LINK_STEPS[dir].z == -sideZ;
		if (x && z)
			links |= static_cast<std::uint8_t>(1u << dir);
	}
	return links;
}

}
