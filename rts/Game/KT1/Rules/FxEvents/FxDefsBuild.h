/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxEvents: the per def tables of the synced effect system, made at Start from the engine's weapon, unit and feature
// defs, their customParams, the explosion generator ids and gamedata/kt1/fxfacts.lua (the game's look tables). The rules
// are engine-free (Core/FxEvents/FxDefsPlan.h). With the switch on it also makes the draw side's def rows. Synced.

#ifndef KT1_FX_DEFS_BUILD_H
#define KT1_FX_DEFS_BUILD_H

#include <string>

#include "Game/KT1/Core/FxEvents/FxSamplePlan.h"
#include "Game/KT1/Core/FxEvents/FxState.h"

namespace KT1::Fx {

// every field of `defs`; call at Start, after Core::Rate is set. "", or why it failed (defs is then empty).
// The mod options frontend, data and crit_fx_off are read here too. `draw` (nullptr: not wanted) takes the rows the draw
// systems read (FxSamples.h); the models of the plants and unit wreck defs are then loaded for their size.
std::string LoadFxDefs(const Core::Fx::FxEventsConfig& config, Core::Fx::FxDefs& defs,
	Core::Fx::FxDrawDefs* draw = nullptr);

} // namespace KT1::Fx

#endif
