/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once

#include <algorithm>
#include <cstddef>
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

// A link's cost runs between the reference squares of its two blocks. Once a block's square has moved, the links to it that its neighbours store
// are out of date, and those worked out before it kept them: the costs then went by the order of the updates (PTH-001-G). mark(x, z, bit) is
// called for each neighbour and its link to (x, z); stored: the links a block stores; done(x, z): worked out together with it, after its square
template <typename Done, typename Mark>
void LinksTo(int x, int z, int width, int height, std::uint8_t stored, const Done& done, const Mark& mark)
{
	for (int dir = 0; dir < 8; ++dir) {
		const int nx = x + LINK_STEPS[dir].x, nz = z + LINK_STEPS[dir].z;
		const std::uint8_t back = static_cast<std::uint8_t>(1u << ((dir + 4) & 7));
		if ((stored & back) != 0 && nx >= 0 && nz >= 0 && nx < width && nz < height && !done(nx, nz))
			mark(nx, nz, back);
	}
}

// The coarse level works its links out from the finer level's. A coarse block worked out while a finer block under one of its links still waited
// kept the old ways for good, so a route led on through a wall. It is due once no finer block under it or under its eight neighbours waits.
// ratio: finer blocks to a coarse one along a side; width, height: the finer level's size; waiting(x, z): is that finer block still to be done
template <typename Waiting>
bool CoarseDue(int x, int z, int ratio, int width, int height, const Waiting& waiting)
{
	for (int fz = std::max(0, (z - 1) * ratio); fz < std::min(height, (z + 2) * ratio); ++fz) {
		for (int fx = std::max(0, (x - 1) * ratio); fx < std::min(width, (x + 2) * ratio); ++fx) {
			if (waiting(fx, fz))
				return false;
		}
	}
	return true;
}

// brings the first block that is due to the front of the queue; those before it go to its end. Looks at `looks` blocks at most in one update (counted
// down), and at none twice. False: none found
inline constexpr std::size_t COARSE_LOOKS = 256;
template <typename Queue, typename Due>
bool NextDue(Queue& queue, std::size_t& looks, const Due& due)
{
	while (looks > 0 && !queue.empty()) {
		--looks;
		if (due(queue.front()))
			return true;
		const auto later = queue.front();
		queue.pop_front();
		queue.push_back(later);
	}
	return false;
}

}
