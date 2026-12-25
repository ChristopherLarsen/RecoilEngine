/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 march cost: whether any square of a box is closed to a move class by the terrain, read from bits kept per tile of 8 x 8 squares
// (match option kt1crowdfast 64). On open ground there is no gap to queue for, and most of a march is open ground. Engine-free.
// A tile is read when it is first asked about and again after the terrain has changed. For one thread at a time.

#ifndef KT1_CORE_MOVE_OPEN_GROUND_H
#define KT1_CORE_MOVE_OPEN_GROUND_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace KT1::Core::Move {

class OpenGround {
public:
	static constexpr int TILE = 8;

	// kind: the move class. x0..x1, z0..z1: squares, both ends included; a box that leaves the map is not open.
	// version: counts the terrain's changes, never 0. closed(x, z): the terrain closes this square to the class
	template<class Closed> bool Open(size_t kind, int x0, int z0, int x1, int z1, int mapX, int mapZ, uint32_t version, const Closed& closed)
	{
		if (x0 < 0 || z0 < 0 || x1 >= mapX || z1 >= mapZ)
			return false;
		if (mapX != sizeX || mapZ != sizeZ) {
			kinds.clear();
			sizeX = mapX;
			sizeZ = mapZ;
			tilesX = (mapX + TILE - 1) / TILE;
		}
		if (kinds.size() <= kind)
			kinds.resize(kind + 1);
		std::vector<Tile>& tiles = kinds[kind];
		if (tiles.empty())
			tiles.resize(size_t(tilesX) * ((mapZ + TILE - 1) / TILE));

		for (int tz = z0 / TILE; tz <= z1 / TILE; ++tz) {
			for (int tx = x0 / TILE; tx <= x1 / TILE; ++tx) {
				Tile& t = tiles[size_t(tz) * tilesX + tx];
				if (t.version != version)
					Read(t, tx * TILE, tz * TILE, version, closed);
				if (t.closed != 0 && (t.closed & Part(x0 - tx * TILE, z0 - tz * TILE, x1 - tx * TILE, z1 - tz * TILE)) != 0)
					return false;
			}
		}
		return true;
	}

private:
	struct Tile {
		uint64_t closed = 0;   // bit x + z * TILE
		uint32_t version = 0;  // 0: not read yet
	};
	template<class Closed> void Read(Tile& t, int x0, int z0, uint32_t version, const Closed& closed) const
	{
		t.closed = 0;
		t.version = version;
		for (int z = 0; z < TILE && z0 + z < sizeZ; ++z) {
			for (int x = 0; x < TILE && x0 + x < sizeX; ++x) {
				if (closed(x0 + x, z0 + z))
					t.closed |= uint64_t(1) << (x + z * TILE);
			}
		}
	}
	// the bits of a box given from the tile's corner; it may reach beyond the tile
	static uint64_t Part(int x0, int z0, int x1, int z1)
	{
		x0 = std::max(x0, 0);
		z0 = std::max(z0, 0);
		x1 = std::min(x1, TILE - 1);
		z1 = std::min(z1, TILE - 1);
		const uint64_t row = (uint64_t(0xff) >> (TILE - 1 - (x1 - x0))) << x0;
		uint64_t part = 0;
		for (int z = z0; z <= z1; ++z)
			part |= row << (z * TILE);
		return part;
	}

	std::vector<std::vector<Tile>> kinds;
	int sizeX = 0, sizeZ = 0, tilesX = 0;
};

} // namespace KT1::Core::Move

#endif
