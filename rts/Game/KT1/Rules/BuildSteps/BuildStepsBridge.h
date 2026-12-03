/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps: Spring.KT1.BuildSteps for the Lua that still runs (LUA-FREE ECON step S18). game_eco.lua's stub
// forwards its call-ins, hands in what only Lua knows and drives Step. The engine never calls Lua.
//
//   Reset()                                          the gadget was loaded afresh
//   Values(table), Facts(table), Points(list)        the active values; what other Lua knows; the resource points
//   PairHolds(table), IdealClears(table)             factory code -> unit code -> s; unit name -> s
//   UnitExisting, UnitFinished, UnitDestroyed, UnitGiven(unitID); UnitCreated(unitID, builderID | nil)
//   SetBuildSpeed(unitID, rate)
//   BuildStep(builder, unit), FeatureStep(builder, feature), CaptureStep(builder, unit)    the engine asked (reclaim)
//   AllowCommand(unitID, cmdID, queued, params) -> bool; AllowCreation(unitDefID, x | nil, z, facing) -> bool
//   Step()  -> nothing | "shields" | "capture", unit | "captured", old, new | nil | "remove", unit
//              | "reclaimed", unit | "wrecks", { unit, ... }          then Step() again
//   WreckMade(unit, featureID | false)               the answer to "wrecks" (nothing yet: no call)
//   Events() -> { event, ... }                       those since the last call, as GG.Eco.events holds them
//   Working(builder) -> target, isFeature; CaptureProgress(unit) -> p | nil
//   BuiltBy(unit) -> factory | nil; SetBuiltBy(unit, factory | nil); BuiltTargets() -> { unit, ... }
//   Paid(unit) -> m, e | nothing
//   WreckMult(feature) -> mult | nil; SetWreckMult(feature, mult | nil)
//
// While the system is off every function does nothing; writes outside synced Lua do nothing.
#ifndef KT1_RULES_BUILD_STEPS_BRIDGE_H
#define KT1_RULES_BUILD_STEPS_BRIDGE_H

#include <span>

#include "Game/KT1/Core/BuildSteps/Walk.h"

struct lua_State;

namespace KT1::BuildSteps {

void PushBuildStepsBridge(lua_State* L);   // fills Spring.KT1.BuildSteps (Rule::PushLua)
void PushEvents(lua_State* L, std::span<const Core::BuildSteps::Event> events);   // { event, ... }
void PushValueFunctions(lua_State* L);     // BuildStepsValues.cpp: the hand-ins

} // namespace KT1::BuildSteps

#endif
