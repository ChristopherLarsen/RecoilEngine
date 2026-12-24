/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Cargo: the transport room calls other native systems make (LUA-FREE S12; plan ruling 2026-11-28: pulled forward
// from GLUE, whose S13 takes this folder over). They mirror GG.SpcCargo.SelectLoad, Full and NoteRefused of spc_cargo.lua,
// which keeps its own copy until GLUE moves. Plain functions with no switch: used while the orders switch is on.
// Room state comes from the engine (the cargo aboard in attach order and their defs), equal to spc_cargo's loadSeq/alloc.

#ifndef KT1_RULES_CARGO_API_H
#define KT1_RULES_CARGO_API_H

#include <cstdint>
#include <span>
#include <vector>

namespace KT1::Cargo {

// once at game setup (reads gamedata/kt1/cargo.lua and the unit defs)
void Init();
// the candidates taken and left, the heaviest first, then the nearest (OR8a); `reserved`: these have their places before them
void SelectLoad(int32_t transport, std::span<const int32_t> candidates, std::vector<int32_t>& taken, std::vector<int32_t>& left,
	std::span<const int32_t> reserved = {});
// MO10: the figure a pick-up sorts its riders by (gamedata/ord_load_mass; a unit it does not name: its mass)
float LoadMass(int32_t unitDefId);
bool Full(int32_t transport);
// rules params cargo_refused_n and cargo_refused_f (allied); add: joins a note given within NOTE_JOIN steps. Not written
// in check mode. GG.SpcCargo.notes (read only by the dev cases ord_ferry and dev_ferry_test) is the Lua side's alone.
void NoteRefused(int32_t transport, int32_t n, bool add, int32_t frame);
// port 11-118 smart load: the riders spread over the transports by Core SpreadLoad, distances to the transports' mean
// position; one {transport, rider} per rider placed, in loading order. Empty before Init (the room data is not read).
struct Lift { int32_t transport = 0, rider = 0; };
bool Ready();                              // Init has read the room data
std::vector<Lift> Spread(std::span<const int32_t> transports, std::span<const int32_t> riders);

} // namespace KT1::Cargo

#endif
