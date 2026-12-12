/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the terrain type table. Engine-free.
//
// The original's table (TerrainTypes.lua, loaded by STIMap) has 59 named types keyed by a unique TypeCode in 256
// slots; a cell's type byte picks its row, code 1 (Default) is the fallback everywhere off the grid, and a blocking
// row admits no entry. Only the tuning our rules read lives here: whether the type blocks, the height offset Lua
// adds to the ground (wreck placement, the seabed-sink floor), and a health rate as a fraction of max health per
// second. Our numbers stay near the shipped ones, never equal (the example lava: offset -0.16, health -0.021/s,
// blocking); the codes, the 256 slots and the Default fallback stay exact. Slippery and Bumpiness are table-only in
// the original (no reader) and stay inert here.
//
// Coordinates here are type-map cells (the type map is at half resolution, SQUARE_SIZE * 2 world units a cell); an
// adapter truncates world x, z to a cell before it calls. The one table of a game is SharedTable(): MapTerrain's
// Paint fills it from the map's zones on load (it is rebuilt, not saved), and the other rules read it.

#ifndef KT1_CORE_TERRAIN_TYPES_H
#define KT1_CORE_TERRAIN_TYPES_H

#include <array>
#include <cstdint>
#include <span>
#include <string>

namespace KT1::Core::TerrainTypes {

constexpr int SLOT_COUNT = 256;              // DESIGN: one slot per uint8 type code
constexpr uint8_t DEFAULT_CODE = 1;          // DESIGN: Default, the fallback off the grid

struct Row {
	std::string name;
	uint8_t code = DEFAULT_CODE;
	bool blocking = false;
	float heightOffset = 0;                    // DESIGN: added to the ground height (the original's HeightOffset)
	float healthPerSecond = 0;                 // DESIGN: fraction of max health per second (negative hurts)
};

using Table = std::array<Row, SLOT_COUNT>;

inline Table DefaultTable() {
	Table table;
	for (int i = 0; i < SLOT_COUNT; ++i) table[static_cast<size_t>(i)].code = static_cast<uint8_t>(i);
	table[DEFAULT_CODE].name = "Default";
	return table;
}

// the running game's table, filled by MapTerrain::Paint
inline Table& SharedTable() {
	static Table table = DefaultTable();
	return table;
}

inline void ResetSharedTable() { SharedTable() = DefaultTable(); }

inline const Row& RowAt(const Table& table, uint8_t code) { return table[code]; }
inline Row& RowAt(Table& table, uint8_t code) { return table[code]; }

// the type code of a cell; DEFAULT_CODE off the grid (x, z are cells, the grid is w by h)
inline uint8_t TypeAt(std::span<const uint8_t> grid, int w, int h, int x, int z) {
	if (x < 0 || z < 0 || x >= w || z >= h) return DEFAULT_CODE;
	const size_t index = static_cast<size_t>(z) * static_cast<size_t>(w) + static_cast<size_t>(x);
	return index < grid.size() ? grid[index] : DEFAULT_CODE;
}

// KT1 hot
inline bool IsBlocking(const Row& row) { return row.blocking; }

// IsBlocking(row) of the cell's row; off the grid is Default, which does not block (the playable rectangle is the
// map-edge gate, in MapTerrain)
// KT1 hot
inline bool IsBlockingAt(const Table& table, std::span<const uint8_t> grid, int w, int h, int x, int z) {
	return IsBlocking(RowAt(table, TypeAt(grid, w, h, x, z)));
}

// KT1 hot
inline float OffsetAt(const Row& row) { return row.heightOffset; }

inline float OffsetAt(const Table& table, uint8_t code) { return RowAt(table, code).heightOffset; }

// the cell's height offset; 0 off the grid (Default's row has none)
// KT1 hot
inline float OffsetAt(const Table& table, std::span<const uint8_t> grid, int w, int h, int x, int z) {
	return RowAt(table, TypeAt(grid, w, h, x, z)).heightOffset;
}

// the health change over one terrain period: healthPerSecond * maxHealth * periodSeconds (negative hurts, so a
// unit whose health reaches 0 dies)
// KT1 hot
inline float HealthDelta(const Row& row, float maxHealth, float periodSeconds) {
	return row.healthPerSecond * maxHealth * periodSeconds;
}

} // namespace KT1::Core::TerrainTypes

#endif
