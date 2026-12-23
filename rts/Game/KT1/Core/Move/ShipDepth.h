/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: how near a shore a ship or submarine may come (parity row MO5a), engine-free, tested in Test/Move.
// PARITY (faf-re sim/STIMap.cpp, read for reference): a cell is open to a naval footprint of N x N cells only when the highest
// ground under all N x N cells lies at least the class's least depth under water. So a wide class turns back in deeper water
// than its least depth. The hull's own length and width play no part.

#ifndef KT1_CORE_MOVE_SHIP_DEPTH_H
#define KT1_CORE_MOVE_SHIP_DEPTH_H

namespace KT1::Core::Move {

// whether every square of the rectangle has at least minDepth of water; height(x, z) is the square's highest ground
template<class Height>
bool DeepEnough(int x0, int x1, int z0, int z1, float minDepth, Height&& height) {
	for (int z = z0; z <= z1; ++z) {
		for (int x = x0; x <= x1; ++x) {
			if (-height(x, z) < minDepth) return false;
		}
	}
	return true;
}

// one side of the box a ship's step is tested with against the ground: its hull, never more than its class's cells
constexpr float ShipStepSide(float hull, int cells, float square) {
	const float side = static_cast<float>(cells) * square;
	return (hull < side) ? hull : side;
}

// PARITY (faf-re ai/CAiPathFinder.cpp:844-871): how far from its start a unit that does not fit there searches without the ground test
inline constexpr int START_CELLS = 8;
constexpr bool NearStart(int dx, int dz) {
	return dx >= -START_CELLS && dx <= START_CELLS && dz >= -START_CELLS && dz <= START_CELLS;
}

} // namespace KT1::Core::Move

#endif
