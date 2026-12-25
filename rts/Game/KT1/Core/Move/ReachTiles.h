/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 PTH-003: the map in tiles for a long reach fill. One fill of 65,536 squares takes 15 to 30 ms, and only one that long runs in a pass,
// so it is the fill itself that shares its work: which squares a footprint can stand on is looked up a few tiles at a time on all
// threads, and the fill then walks over known squares in the same order. No engine include.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace KT1::Core::Move {

class ReachTiles {
public:
	static constexpr int SIDE = 32;              // DESIGN: squares a side; a tile takes a thread longer than handing it over
	static constexpr int AFTER = 4096;           // DESIGN: squares a fill looks up on its own first: most fills end before, and would only pay for tiles
	static constexpr int PER_THREAD = 2;         // DESIGN: tiles a thread in one go

	// gen: the fill's number, never 0; it grows from fill to fill, and starts again at 1
	void Begin(int mapW, int mapH, std::uint32_t fill) {
		const int w = (mapW + SIDE - 1) / SIDE, h = (mapH + SIDE - 1) / SIDE;
		if (w != tilesW || h != tilesH || fill <= gen)
			taken.assign(std::size_t(w) * h, 0);
		tilesW = w;
		tilesH = h;
		gen = fill;
		asked = 0;
	}

	// a square was not known: whether to look at tiles now. False for the first AFTER of a fill
	bool Due() { return ++asked > AFTER; }
	bool Looked() const { return asked > AFTER; }

	// up to `most` tiles not taken yet, the one that holds (x, z) first, then in rings round it. Empty when that one is taken
	void Take(int x, int z, int most, std::vector<int>& out) {
		out.clear();
		const int cx = x / SIDE, cz = z / SIDE;
		if (taken[Index(cx, cz)] == gen)
			return;
		for (int ring = 0; ring < std::max(tilesW, tilesH) && ring <= most; ring++) {
			for (int tz = cz - ring; tz <= cz + ring; tz++) {
				const bool edge = std::abs(tz - cz) == ring;
				for (int tx = cx - ring; tx <= cx + ring; tx += (edge || ring == 0) ? 1 : 2 * ring) {
					if (tx < 0 || tz < 0 || tx >= tilesW || tz >= tilesH || taken[Index(tx, tz)] == gen)
						continue;
					taken[Index(tx, tz)] = gen;
					out.push_back(int(Index(tx, tz)));
					if (int(out.size()) >= most)
						return;
				}
			}
		}
	}

	// each(x, z) for the tile's squares on the map
	template<class Each> void Squares(int tile, int mapW, int mapH, const Each& each) const {
		const int x0 = tile % tilesW * SIDE, z0 = tile / tilesW * SIDE;
		for (int z = z0; z < std::min(z0 + SIDE, mapH); z++)
			for (int x = x0; x < std::min(x0 + SIDE, mapW); x++)
				each(x, z);
	}

private:
	std::size_t Index(int tx, int tz) const { return std::size_t(tz) * tilesW + tx; }

	std::vector<std::uint32_t> taken;            // by tile: the fill that looked at it
	int tilesW = 0, tilesH = 0;
	std::uint32_t gen = 0;
	int asked = 0;
};

} // namespace KT1::Core::Move
