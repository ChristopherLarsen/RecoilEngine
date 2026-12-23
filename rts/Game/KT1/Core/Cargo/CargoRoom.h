/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: transport room (REQ ORD-009 v2 R1-R3, ORD-011 v3 R1, R2), the three calls the ferry makes into spc_cargo.lua
// (SelectLoad, Full; NoteRefused is the adapter's), pulled forward for ORDERS S12 (plan ruling 2026-11-28: a native system
// never calls Lua). GLUE's S13 takes this folder over. Ported as the Lua has it; spc_cargo.lua keeps its own copy until
// GLUE moves, so both must pick alike. No engine include.
//
// A transport has three room counters (small, medium, large). A unit of size class z fits if, in some class k with
// need[z][k] > 0, the room left is at least that need; loading takes use[z][k] from every class.

#ifndef KT1_CORE_CARGO_ROOM_H
#define KT1_CORE_CARGO_ROOM_H

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace KT1::Core::Cargo {

constexpr int32_t CLASSES = 3;                 // small, medium, large
constexpr int32_t NO_SIZE = -1;                // a unit with no carry_class
using Room = std::array<float, CLASSES>;

// spc_helpers.lua V.cargo (or the data file's cargo table): by size class, the room needed and taken in each class
struct RoomModel {
	std::array<Room, CLASSES> need{};
	std::array<Room, CLASSES> use{};
};

// one transport as the room rules see it
struct Transport {
	bool hasSlots = false;                     // customParams spc_slots_*
	Room slots{};
	int32_t capacity = 1;                      // UnitDef transportCapacity (the Lua's `or 1`)
	std::vector<int32_t> aboard;               // the size class of each unit aboard, in loading order (no class: small)
	bool carriesCommand = false;
};

// Lua Used(t): the room the cargo aboard takes, summed in loading order
Room Used(const Transport& t, const RoomModel& m);
// Lua Place(t, c, extra): the size class the unit takes if it fits beside `extra`, else NO_SIZE (no slots: the caller's case)
int32_t Place(const Transport& t, int32_t size, const Room& extra, const RoomModel& m);
// Update a local planning copy on success so the next rider sees all earlier assignments.
bool TakePlace(Transport& t, int32_t size, const RoomModel& m);
// Lua GG.SpcCargo.SelectLoad(t, cands): indices into `sizes` taken and left, each in the given order
void SelectLoad(const Transport& t, std::span<const int32_t> sizes, const RoomModel& m, std::vector<int32_t>& taken,
	std::vector<int32_t>& left);
// OR8a: the order in which one pick-up offers its room: the largest size class first, inside a class the nearest to the
// transport (`dist2`, ascending; ties keep the given order). Indices into `sizes`. PARITY:CUnitLoadUnits.cpp:80-125,399
std::vector<int32_t> LoadOrder(std::span<const int32_t> sizes, std::span<const float> dist2);
// port 13-077 (PARITY: the original reserves a transport's slots for each unit ordered aboard): true if a unit of `size`
// still fits once every unit in `pending` (ordered aboard, not yet loaded, in the given order) has its place
bool Reserve(const Transport& t, std::span<const int32_t> pending, int32_t size, const RoomModel& m);
// Lua GG.SpcCargo.Full(t)
bool Full(const Transport& t, const RoomModel& m);

// port 11-118 smart load (PARITY: the original's load-into-transports command, read for reference): a selection of units
// spread over several transports. Transports are filled one at a time, the one with the most small room first (ties keep
// the given order); into each go the largest size class first, then medium, then small, and inside a class the units
// nearest the transports' mean position first (`dist2`, ascending; ties keep the given order). A unit with no size class
// is never placed. Each unit gets the index of its transport in `ts`, or -1 when none has room.
struct LoadUnit {
	int32_t size = NO_SIZE;
	float dist2 = 0;                           // squared distance to the transports' mean position (the caller's)
	bool command = false;
};
std::vector<int32_t> SpreadLoad(std::span<const Transport> ts, std::span<const LoadUnit> units, const RoomModel& m);

// OR8a: whether a transport takes part in a smart load: a selected one also with cargo aboard (SpreadLoad counts it), one that is
// only called from nearby must be empty. PARITY: lua.nx2 load-in-transport.lua:31-57
inline bool MayLoad(bool selected, bool hasCargo) { return selected || !hasCargo; }
// OR8a: the load button leaves a commander standing, whatever the transport can carry; our own call of nearby transports takes it.
// PARITY: lua.nx2 load-in-transport.lua:89-330: only units with a tier are taken, a commander has none (UEL0001)
inline bool MayBoard(bool command, bool selectedTransports) { return !command || !selectedTransports; }

// port 11-118: which transports a smart load uses. The selected ones when any is selected (the original's rule); else
// the idle ones within `radius` of the riders' mean position (x, z), nearest first (ties keep the given order).
struct Candidate {
	int32_t id = 0;
	float x = 0, z = 0;
	bool selected = false;
	bool idle = false;
};
std::vector<int32_t> CallTransports(std::span<const Candidate> cands, float x, float z, float radius);

// port 13-084: where an unloaded unit may be set down. Grid offsets (in cells of the unit's footprint) to try in order: the
// spot under the transport first, then square rings outward up to `rings`, nearest first; ties keep a fixed order. The
// original looks for free room around the transport and else the nearest valid spot; the caller tests each offset.
struct Cell {
	int32_t x = 0, z = 0;
	bool operator==(const Cell& o) const { return x == o.x && z == o.z; }
};
std::vector<Cell> UnloadSpots(int32_t rings);
// 11-071: an area unload also generates a four-parameter command internally.
// Only the explicit portrait order overrides the transport's unload-all policy.
inline bool ExplicitPassenger(bool single, bool hasPassenger, bool areaChild) {
	return single && hasPassenger && !areaChild;
}
inline bool ReleaseBatch(bool unloadAll, bool hasPassenger, bool areaChild) {
	return unloadAll && !ExplicitPassenger(true, hasPassenger, areaChild);
}

// A stale single-rider order must never release another unit.
std::optional<int32_t> UnloadTarget(std::span<const int32_t> aboard, std::optional<int32_t> named);

} // namespace KT1::Core::Cargo

#endif
