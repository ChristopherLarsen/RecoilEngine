/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks: Spring.KT1.Wrecks for the Lua that still runs (LUA-FREE ECON step S20). eco_wrecks.lua's stub forwards its
// call-ins at its own place in the gadget chain, hands in what only Lua knows and drives Step. The engine never calls
// Lua. In check mode the same calls mirror the Lua: nothing is written and each value is answered to the engine's check.
//
//   Reset(rateFix, damageScale)                      the gadget was loaded: unit defs are read, nothing is kept
//   Values({ eco = GG.Eco.values.eco | nil, land_delay, death_delay, ticks, ship_s })   before Died and Release
//   UnitDamaged(unit, damage, paralyzer)
//   Died(unit, unitDefID, noWreck, inFactory, noOverkill, cargo | nil)
//       -> "pending" | "held" | "none", reason | nil (the cargo rule's words are the caller's), usedNoOverkill
//   Release(unit, x, y, z, contactFrame) -> bool;  Drop(unit) -> bool
//   Step(frame) -> nothing | "poses", { feature, ... } | "pose", unit | "placed", record;  then Step(frame) again
//       record: unit, feature, m, e, h, overkill, water, posed, rx, ry, rz, read_x, read_z
//   Poses({ [i] = { rx, ry, rz, moving } | false })  the answer to "poses", in its order
//   Pose([rx, rz])                                   the answer to "pose": the death's end pose, or nothing
//   LuaMade(unit, feature | false [, rx, ry, rz])    check mode, before Step: the wreck Lua made, its rotation as read
//   FeatureDamaged(feature, damage, weaponDefID | nil) -> damage
//   FeatureDestroyed(feature)
//
// While the system is off, and outside synced Lua, every function does nothing and returns nothing.
#ifndef KT1_RULES_WRECKS_BRIDGE_H
#define KT1_RULES_WRECKS_BRIDGE_H

struct lua_State;

namespace KT1::Wrecks {

void PushWrecksBridge(lua_State* L);   // fills Spring.KT1.Wrecks (Rule::PushLua)

} // namespace KT1::Wrecks

#endif
