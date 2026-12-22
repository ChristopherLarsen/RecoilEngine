/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#ifndef KT1_CORE_FX_SAVE_H
#define KT1_CORE_FX_SAVE_H

#include "Game/KT1/Core/FxEvents/FxLogic.h"
#include "Game/KT1/Core/Registry/SaveChunks.h"

namespace KT1::Core::Fx {

constexpr uint32_t SAVE_VERSION = 3;   // DESIGN: 3: a waiting set's size, and a dead unit's wreck smoke
constexpr uint32_t MIN_SAVE_VERSION = 2;   // DESIGN: the oldest read, the 1226 and 1227 releases'; what waits in it has the set's own size and no wreck smoke

using HiddenAtSave = bool (*)(int32_t id);
void SaveFxState(const FxState& state, Registry::Writer& out, HiddenAtSave isHidden = nullptr);
// The current state was initialized from the frozen game options and definitions. Replace it after complete validation.
bool LoadFxState(FxState& state, Registry::Reader& in, const FxEventsConfig& config, const FxDefs& defs,
	uint32_t version = SAVE_VERSION);

} // namespace KT1::Core::Fx

#endif
