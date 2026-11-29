/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules: Spring.KT1.EconomyRules for the Lua that still runs (LUA-FREE ECON step S20). Each replaced gadget's
// stub forwards its call-ins at its own place in the gadget chain and hands in what only Lua knows
// (game-build code/LuaRules/kt1/economyrules.lua asks for every function below). The engine never calls Lua. In check
// mode the same calls mirror the Lua: nothing is written and each value is answered to the engine's check.
//
// Unit rules (unit_t36_rules.lua)
//   T36Reset(period)                                  the gadget was loaded: steps between scout checks
//   T36Values({ deploy_idle_s, deploy_pack_s, launch_dist, float_base, float_step, exit_margin, fac_test })
//                                                     before T36FromFactory and T36Frame
//   T36Finished(unit, unitDefID); T36Destroyed(unit); T36Frame(frame)
//   T36FromFactory(unit, unitDefID, factory, factoryDefID)
//   T36LuaMoves(unit, { x1, z1, x2, z2, ... })        check mode: the moves Lua read before it ordered
// Tech (eco_tech.lua)
//   TechReset()
//   TechFinished(unit, unitDefID, team); TechDestroyed(unit, unitDefID, team)
//   TechGiven(unit, unitDefID, newTeam, oldTeam)
//   TechFrozen(unit) -> bool;  TechNeeded(unit) -> tier | nil;  TechBest(team, domain | nil) -> tier or 0
//   TechAllow(builder, fixed) -> bool                 AllowUnitCreation's answer for a builder
// Adjacency (eco_adjacency.lua); gap: cells
//   AdjacencyReset(); AdjacencyAdd(unit, unitDefID, gap); AdjacencyRemove(unit, gap)
// Build reasons (bld_reasons.lua)
//   ReasonsReset({ period, refresh, debug, restricted, cap, tiers = { [tier] = text } })
//   ReasonsCreated(unit, unitDefID); ReasonsDestroyed(unit)
//   ReasonsPass(frame, restrictions, identity [, { [team] = atCap }])    the caps on a period's first step
//   ReasonsLuaRead(unit, option, tooltip)             check mode: a tooltip Lua read before it wrote
//
// While the system is off, and outside synced Lua, every function does nothing and returns nothing: the readers too (the
// Lua's tables were synced and hold every army's state).
#ifndef KT1_RULES_ECONOMY_RULES_BRIDGE_H
#define KT1_RULES_ECONOMY_RULES_BRIDGE_H

struct lua_State;

namespace KT1::EconomyRules {

void PushEconomyRulesBridge(lua_State* L);   // fills Spring.KT1.EconomyRules (Rule::PushLua)
void PushBuildingFunctions(lua_State* L);    // its adjacency and build reason functions

} // namespace KT1::EconomyRules

#endif
