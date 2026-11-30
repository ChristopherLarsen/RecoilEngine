/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_CORE_PLACEMENT_SAVE_H
#define KT1_CORE_PLACEMENT_SAVE_H

#include <functional>

#include "Game/KT1/Core/Registry/SaveChunks.h"
#include "PlacementState.h"

namespace KT1::Core::Placement {

constexpr uint32_t SAVE_VERSION = 1;   // DESIGN: bump when the Placement chunk layout changes

void Save(const State& state, Registry::Writer& out);
// Read a whole chunk and validate active build definitions against the rebuilt defs before replacing the state.
// The engine restores queues and collision state separately. Unit references may outlive the units they describe.
bool Load(State& state, Registry::Reader& in, const std::function<bool(int)>& isStructure);

} // namespace KT1::Core::Placement

#endif
