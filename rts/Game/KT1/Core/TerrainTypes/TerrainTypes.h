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
// adapter truncates world x, z to a cell before it calls (or passes the cell size to OrderAllowed, which does).
// The one table of a game is SharedTable(): MapTerrain fills it from the map's zones on load, outside its Write gate
// (it is rebuilt, not saved), and the other rules read it — in check mode the engine writes are skipped but this
// shadow table is not, so check-mode readers see the zone rows too.

#ifndef KT1_CORE_TERRAIN_TYPES_H
#define KT1_CORE_TERRAIN_TYPES_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace KT1::Core::TerrainTypes {

constexpr int SLOT_COUNT = 256;              // DESIGN: one slot per uint8 type code
constexpr uint8_t DEFAULT_CODE = 1;          // DESIGN: Default, the fallback off the grid

// Map overlay keys are archive stems (molten_basin), not lobby titles (Molten Basin 0.0.2).
inline std::string MapStem(std::string_view path) {
	if (const auto slash = path.find_last_of("/\\"); slash != std::string_view::npos) path.remove_prefix(slash + 1);
	return std::string(path.substr(0, path.find_last_of('.')));
}

inline bool MatchesMap(std::string_view key, std::string_view stem, std::string_view name) {
	if (key.empty()) return false;
	if (key == stem || key == name) return true;
	// Legacy map rows can use a title without the trailing space-separated version.
	return name.size() > key.size() && name[key.size()] == ' ' && name.substr(0, key.size()) == key
		&& name.size() > key.size() + 1 && name[key.size() + 1] >= '0' && name[key.size() + 1] <= '9';
}

// A blocking row takes precedence over its speed. Zero speed must also block order destinations.
inline bool Blocks(bool blocking, float speed) { return blocking || speed <= 0.0f; }

// Use the existing local effect palettes for terrain families named by the map
// or fx_env_roster. An unrecognised surface keeps its map's biome.
inline std::string_view EffectBiome(std::string_view family) {
	if (family == "Lava" || family == "Geothermal") return "ember";
	if (family == "Tundra") return "tundra";
	if (family == "RedRock") return "badlands";
	if (family == "Desert") return "dunes";
	if (family == "Evergreen" || family == "Tropical") return "meadow";
	return {};
}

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

// the running game's table, filled by MapTerrain from the map's zones (outside its Write gate)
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

// A point just beyond the negative edge must not alias the first cell.
inline int PointCell(float coord, int cellSize) {
	return coord >= 0 && cellSize > 0 ? static_cast<int>(coord) / cellSize : -1;
}

// 05-038: round the footprint origin to the nearest map square (ties to even)
// before converting to the engine's half-resolution terrain map.
inline int FootprintCell(float centre, int squares, int squareSize) {
	const float edge = centre / squareSize - squares * 0.5f;
	const int cell = static_cast<int>(std::nearbyint(edge));
	return cell < 0 ? -1 : cell / 2;
}
inline uint8_t FootprintType(std::span<const uint8_t> grid, int w, int h, float x, float z, int nx, int nz, int squareSize) {
	return TypeAt(grid, w, h, FootprintCell(x, nx, squareSize), FootprintCell(z, nz, squareSize));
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

// PARITY: DS-000147: the ground moves health directly, as the original's health adjustment does: no armour, no shield and
// no pre-damage step. At 0 the unit dies.
// KT1 hot
inline float HealthAfter(float health, float maxHealth, float delta) {
	const float next = health + delta;
	return next < 0.0f ? 0.0f : (next > maxHealth ? maxHealth : next);
}

// The order gate (MapTerrain's AllowCommand check, 05-036): the pure decision, tested engine-free in
// Test/TerrainTypes. Command ids are the engine's (Sim/Units/CommandAI/Command.h: ids below 0 are build options);
// MapTerrain static_asserts these values against the engine's, so they cannot drift silently.
constexpr int CMD_MOVE = 10;                 // DESIGN: engine fact
constexpr int CMD_PATROL = 15;               // DESIGN: engine fact
constexpr int CMD_FIGHT = 16;                // DESIGN: engine fact
constexpr int CMD_ATTACK = 20;               // DESIGN: engine fact

struct PlayableRect {
	bool bounded = false;                    // false: the whole map
	float x0 = 0, z0 = 0, x1 = 0, z1 = 0;      // world x, z, used only when bounded
	// 05-014/028: positions have an exclusive far edge. A footprint may touch it.
	bool Contains(float x, float z) const {
		return !bounded || (x >= x0 && x < x1 && z >= z0 && z < z1);
	}
	bool FitsSite(float x, float z, float halfX, float halfZ) const {
		return !bounded || (x - halfX >= x0 && x + halfX <= x1 && z - halfZ >= z0 && z + halfZ <= z1);
	}
	// 04-047: use the larger path footprint span on both axes. An outside
	// start can route back in. Search radius relaxation leaves this gate intact.
	bool Fits(float x, float z, float span) const {
		return x - span >= x0 && x + span <= x1 && z - span >= z0 && z + span <= z1;
	}
	bool Applies(float x, float z, float span) const { return bounded && Fits(x, z, span); }
	bool AllowsStep(float fromX, float fromZ, float toX, float toZ, float span) const {
		return !Applies(fromX, fromZ, span) || Fits(toX, toZ, span);
	}
	// Terrain overlap is zero on clear ground beyond a scripted boundary. Keep the push along the edge.
	void ClipPush(float x, float z, float span, float& dx, float& dz) const {
		if (!Applies(x, z, span)) return;
		dx = std::clamp(dx, (x0 + span) - x, (x1 - span) - x);
		dz = std::clamp(dz, (z0 + span) - z, (z1 - span) - z);
	}
};

// The orders whose first three parameters are a point the player chose. Command ids are the engine's and ours
// (Core/Orders/OrderTypes.h, Core/Input/Formation.h, Core/Abilities/TeleportLanding.h, the silo's and the remote view's).
constexpr bool IsPointOrder(int id) {
	constexpr int LOAD_UNITS = 75, UNLOAD_UNITS = 80, UNLOAD_UNIT = 81, MANUALFIRE = 105, TELEPORT = 39260, FERRY = 39402,
		AMOVE = 39404, FORMATION = 39410, TACTICAL = 39510, STRATEGIC = 39511, REMOTE_VIEW = 39570, GUARD_GROUND = 39415;   // DESIGN: order ids
	switch (id) {
		case CMD_MOVE: case CMD_PATROL: case CMD_FIGHT: case CMD_ATTACK: case LOAD_UNITS: case UNLOAD_UNITS: case UNLOAD_UNIT:
		case MANUALFIRE: case TELEPORT: case FERRY: case AMOVE: case GUARD_GROUND: case FORMATION: case TACTICAL: case STRATEGIC: case REMOTE_VIEW:
			return true;
		default: return id < 0;   // a build site
	}
}
// How many points of a point order the player chose. PARITY:faf-re sim/CCommandLuaFunctionRegistrations.cpp:5723-5768: the original
// orders a ferry point by point and asks each by itself; ours names the pickup and the set-down point in one order.
constexpr size_t ChosenPoints(int id, size_t params) {
	constexpr int FERRY = 39402;             // DESIGN: order id
	constexpr size_t BOTH = 6;               // DESIGN: two points of x, y, z
	return id == FERRY && params >= BOTH ? 2 : 1;
}
// PARITY:faf-re Sim.cpp:26541-26562 (OR UI5a): a player's order on a point outside the playable rectangle is dropped, not
// pulled in, and the units keep the orders they have. An order put into a queue (CMD_INSERT: place, id, options, then the
// order's own parameters) is asked by the order it holds. Blocked ground is not asked: the original sends units to it.
inline bool PlayerOrderInside(const PlayableRect& rect, int id, std::span<const float> params) {
	constexpr int CMD_INSERT = 1;            // DESIGN: engine fact
	constexpr size_t POINT = 3;              // DESIGN: x, y, z
	if (!rect.bounded) return true;
	if (id == CMD_INSERT) {
		if (params.size() < POINT) return true;
		id = static_cast<int>(params[1]);
		params = params.subspan(POINT);
	}
	if (params.size() < POINT || !IsPointOrder(id)) return true;
	for (size_t i = 0; i < ChosenPoints(id, params.size()); ++i)
		if (!rect.Contains(params[i * POINT], params[i * POINT + 2])) return false;
	return true;
}

// Clip a requested rectangle to the map. Preserve the previous limit on invalid edits.
// The all-zero tuple is KT1's explicit reset to the whole map.
inline bool SetLimits(float (&current)[4], const float (&next)[4], float width, float depth) {
	for (float v : next) if (!std::isfinite(v)) return false;
	const float clipped[] = {std::clamp(next[0], 0.0f, width), std::clamp(next[1], 0.0f, depth),
		std::clamp(next[2], 0.0f, width), std::clamp(next[3], 0.0f, depth)};
	if ((clipped[2] <= clipped[0] || clipped[3] <= clipped[1]) && (next[0] || next[1] || next[2] || next[3])) return false;
	std::copy_n(clipped, 4, current);
	return true;
}

// MapTerrain owns this copy. Path workers read it between synced updates.
inline PlayableRect& PathBounds() {
	static PlayableRect bounds;
	return bounds;
}

// Whether an order with the given id and parameters, aimed at world (x, z), passes the gate: build orders (id < 0)
// and the ground orders (move, patrol, fight, attack) must lie in the playable rectangle when there is one; a ground
// order with a position (3+ params: x, y, z) onto a blocking terrain type is refused. Other commands, and orders
// without a position (a unit target, a factory's build), always pass. cellSize is the type map's cell in world
// units (SQUARE_SIZE * 2); world coordinates truncate to a cell, as GetTerrainTypeOffset does.
// KT1 hot
inline bool OrderAllowed(const Table& table, std::span<const uint8_t> grid, int w, int h, int cellSize, int commandId,
	int numParams, float x, float z, const PlayableRect& playable) {
	const bool ground = commandId == CMD_MOVE || commandId == CMD_PATROL || commandId == CMD_FIGHT || commandId == CMD_ATTACK;
	if (commandId >= 0 && !ground) return true;
	if (!playable.bounded && !ground) return true;
	if (numParams < 3) return true;   // DESIGN: no position
	if (!playable.Contains(x, z)) return false;
	if (!ground) return true;         // a build order inside the rectangle: blocking terrain is not its gate
	const int cellX = PointCell(x, cellSize);
	const int cellZ = PointCell(z, cellSize);
	return !IsBlockingAt(table, grid, w, h, cellX, cellZ);
}

// The decal atlas (gamedata/resources.lua) holds the scorch marks first, five biomes of four: mainscar_1 to 20. From 21
// on are the terrain dressing images, which draw only through the map-dressing cutout; as a plain scorch one shows as
// a hard pale square. An explosion with no scarIndices picks at random among the scorch marks alone.
inline constexpr int SCORCH_SCARS = 20;     // DESIGN: 5 biomes x 4

constexpr int ExplosionScarCount(int uniqueScars) { return std::min(uniqueScars, SCORCH_SCARS); }

} // namespace KT1::Core::TerrainTypes

#endif
