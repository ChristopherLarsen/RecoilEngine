/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ORDERS, step S10: the adapter of the move tracking pass, for check mode and trace recording (game-build
// docs/engine/rules/orders.md "Move tracking: check and trace"). Core: Core/Orders/TrackStep.h, TrackRecord.h and
// TrackTrace.h. System Orders owns it; with neither check nor recording nothing here runs.
//
// ord_orders.lua stays authoritative. Before its walk it hands over its unit list; what the walk reads of each unit is
// read here at that moment. After the walk (the Lua has given its orders) Core runs the same pass on this adapter's own
// state: the other questions (footprints, units ahead, fills) have the same answers then, since a pass moves no unit,
// and the queue front read after a redirect is the order the Lua just inserted. The pass is recorded (trace input
// "track") and, in check mode, its columns are reported. Nothing here gives an order or writes engine state.
//
// Lua (synced; each returns nothing when the adapter does not run; Spring.KT1.Orders.TurnWatch says whether it does):
//   Spring.KT1.Orders.TrackBegin(step, movers, arrivalRadiusMu, giveUpS, schedule, skipFarOrderFill, skipFarRefill,
//                                fillBudget, routeFollow, terrainDeforms)
//       before the walk; movers: the units the walk visits, in its order
//   Spring.KT1.Orders.TrackEnd()   after the walk

#ifndef KT1_RULES_ORDERS_TRACK_H
#define KT1_RULES_ORDERS_TRACK_H

struct lua_State;

namespace KT1 {
struct SimContext;
}

namespace KT1::Core::Orders {
class State;
}

class CSolidObject;

namespace KT1::Orders::Track {

// what ord_orders.lua holds that the pass runs on (TrackBegin's arguments, or Native's on mode)
struct Values {
	float arrivalMu = 0, giveUpS = 0;
	bool schedule = true, skipFarOrderFill = true, skipFarRefill = true, fillBudget = true;
	bool routeFollow = true, terrainDeforms = false;
};
Values ReadValues(lua_State* L, int first);   // from argument `first`, in the order above

// game setup (Orders' config load): check: the switch reads check; record: kt1_trace names Orders; family:
// kt1_fam_orders is on (call-ins reach the state from TakeOver on)
void Start(bool check, bool record, bool family);
// on mode: the values; the family's live state the pass then runs on, with the structures standing; one pass
void SetValues(const Values& values);
void TakeOver(Core::Orders::State& state);
// a loaded game: as TakeOver, with the structures already in the loaded state's grid
void Resume(Core::Orders::State& state);
void Run(const SimContext& context);
void Stop();                  // the rule's end: nothing more is collected and the state is freed
void NoteTerrain(float x, float z);   // a type-map cell changed (its centre, elmos): a change mark for the fills
void NoteYard(const CSolidObject& object);   // a yard opened or closed: likewise
void PushLua(lua_State* L);   // into the table on top of the stack (Spring.KT1.Orders)

} // namespace KT1::Orders::Track

#endif
