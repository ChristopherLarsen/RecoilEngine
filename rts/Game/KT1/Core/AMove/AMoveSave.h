/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AMove core: what a saved game keeps of system AMove (LUA-FREE H06 part 2). No engine include.
//
// Saved between steps (the engine saves between frames, never inside a walk):
//   every task in slot order (so a loaded index gives each unit its old slot) with all its columns and its route (points,
//   leg, leg boxes and their radius); the wheel's last taken step; the lists changed and stepping; the SeenCache (each
//   army's built flag, its units and their cells, the cell size and the build step: a unit seen after the build is found
//   only at the next build, so a cache built again at the load would pick other targets); the attackers; and started and
//   events (BeginStep empties both before anything reads them in the walk, but Lua may read Events() and start tasks
//   between frames, so they are kept too and a load changes nothing a caller can see).
// Rebuilt, not saved: the wheel's entries (State::RebuildWheel: each task at min(due, pickDue), which gives TakeDue the
// same units; the proof is in AMoveState.cpp); the params (made from the config and Orders' shared config, which Orders
// loads before this rule); the walk's scratch and the rule's own-step list (filled again at each walk).

#ifndef KT1_CORE_AMOVE_SAVE_H
#define KT1_CORE_AMOVE_SAVE_H

#include <cstdint>

#include "AMoveState.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::AMove {

constexpr uint32_t SAVE_VERSION = 3;   // DESIGN: bump when what AMoveSave writes changes (2: picked, 3: chase)

void SaveState(const State& state, Registry::Writer& out);
// Needs a State just made by Init with the same unit limit, armies and seen cell size; refuses another, and any id, enum,
// count or order out of range.
bool LoadState(State& state, Registry::Reader& in);

} // namespace KT1::Core::AMove

#endif
