/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_CORE_PLACEMENT_SAVE_H
#define KT1_CORE_PLACEMENT_SAVE_H

#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "PlacementState.h"

namespace KT1::Core::Placement {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: bump when the Placement chunk layout changes

void Save(const State& state, Registry::Writer& out);
// Read a whole chunk before replacing the active state. The engine restores command queues and collision state separately.
bool Load(State& state, Registry::Reader& in);

} // namespace KT1::Core::Placement

#endif
