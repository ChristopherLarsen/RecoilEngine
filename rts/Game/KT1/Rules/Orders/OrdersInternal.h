/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ORDERS: calls between the family's three systems (Orders here, AMove, OrderRules). Not for other families
// (OrdersApi.h). System Orders owns the state and the config and implements everything here.
//
// Order inside one step (the Lua's). Phase::FrameStart: 2000 OrderRules, idle aircraft over water
// (mov_air_idle_water.lua, ahead of ord_orders.lua). On mode, then, from ord_orders' GameFrame through
// Spring.KT1.Orders.Step: Orders (dropped reclaims, self-destructs, move tracking, ferries, waypoint steps), AMove (the
// attack-move tasks, before the unit turn as the Lua), Orders (the busy-unit turn, which starts new attack-moves, then
// AMove's group speed caps), OrderRules (repeated queue trims of transferred factories). Check mode: Orders' passes and
// the waypoint steps in frame phases 2100 and 2110; without the hand-over OrderRules' trims in 2400.
// Run order (KT1_REGISTER_SYSTEM): Orders keeps 200; AMove 2300 (2100 is HullTurn's); OrderRules 2200.

#ifndef KT1_RULES_ORDERS_INTERNAL_H
#define KT1_RULES_ORDERS_INTERNAL_H

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Game/KT1/Core/Orders/DefFacts.h"
#include "Game/KT1/Core/Orders/OrderTypes.h"
#include "Game/KT1/Core/Orders/OrdersConfig.h"
#include "Game/KT1/Core/Orders/OrdersState.h"

struct Command;
class CUnit;
class float3;

namespace KT1::Core::Orders {
struct RuleSave;
struct TurnUnit;
}

namespace KT1 {

struct SimContext;

namespace OrderRules {
// the repeated queue trims of transferred factories, for Spring.KT1.Orders.Step (nothing while the system is off)
void RepeatTrimsStep(const SimContext& context);
// 11-052: idle factories guarding a factory take a slot of its queue (PARITY:faf-re CUnitGuardTask)
void FactoryAssistStep(const SimContext& context);
} // namespace OrderRules

namespace Orders {

constexpr int PHASE_IDLE_WATER = 2000;   // DESIGN: the orders above, in Phases::Add
constexpr int PHASE_PRE_TURN = 2100;     // DESIGN
constexpr int PHASE_TRANSFER = 2400;     // DESIGN
constexpr int RUN_ORDER_AMOVE = 2300;    // DESIGN: KT1Register.h, synced "before move"
constexpr int RUN_ORDER_RULES = 2200;    // DESIGN

namespace Internal {

// on mode: Spring.KT1.Orders.Step runs the step's passes (no frame phase does)
bool StepTaken();
// The take-over (Spring.KT1.Orders.Native), and later changes of its values: what the running data set holds. false: the family
// switch is off, or a system it relies on is.
struct TurnValues {
	float guardCheckS = 0, patrolCheckS = 0, fightCheckS = 0, guardRadius = 0, repairThreshold = 0, arrivalMu = 0, giveUpS = 0;
	float selfDestructS = 0;
	bool schedule = true, skipFarOrderFill = true, skipFarRefill = true, fillBudget = true, routeFollow = true, terrainDeforms = false;
	bool stepAll = false;
	float massGate = 0;   // 0: the config's
	float energyGate = 0, pursuitMu = 0;   // ORD-004 v6 R3, R8; 0: the config's
};
bool TakeTurn(const TurnValues& values);
void StepTurn();                                       // one step's passes (Spring.KT1.Orders.Step)
void SetRing(int unit, int guarded, float dx, float dz);   // a guard's slot, from the guarded unit (Formations)
bool RingShared(int unit, int guarded);   // another guard has a slot there too
void DropRing(int unit);
bool WorksOnItself(int unit);   // it upgrades, takes an upgrade or makes a missile
bool RingOf(int unit, int& guarded, float& dx, float& dz);   // false: none (tests)

// the family's config (data/kt1/orders.json), read on first use by whichever system asks first (OrdersShared.cpp)
const Core::Orders::OrdersConfig& Config();
// what the family knows of each unit def, by unit def id (0 unused), built on first use
const std::vector<Core::Orders::DefFacts>& Defs();
// a new game: forgets the config, the def facts and what the game handed over
void ResetShared();
// What the running data set holds and the JSON cannot, handed over by synced Lua at load (system OrderRules): a def's
// accepted-order words (rebuilds Defs()). false: no such def.
bool HandAccepts(int unitDefId, std::string_view words);
// the running data set's self-destruct delay (a fixture changes it), seconds, over the config's
// The running data set's values the on mode runs on, over the config's: the waypoint step, AMove and the self-destruct
// rows read them too (Spring.KT1.Orders.Native).
struct HandedValues {
	float guardCheckS, patrolCheckS, fightCheckS, repairThreshold, arrivalMu, selfDestructS;
	bool stepAll;   // mod option ord_step_all
	float massGate = 0;   // 0: the config's
	float energyGate = 0, pursuitMu = 0;   // ORD-004 v6 R3, R8; 0: the config's
};
void HandValues(const HandedValues& values);
void QueueValuesChanged();   // the waypoint step reads the config again
// the running data set's arrival radius alone, over the config's (check mode); the waypoint step reads it again
void HandArrivalRadius(float mapUnits);
// A def's waypoint advance radius (ord_orders.lua wpAdv, MOV-020), elmos, over the config's waypoint.units (rebuilds
// Defs()). false: no such def.
bool HandWaypointAdvance(int unitDefId, float elmos);
Core::Orders::State* State();            // nullptr while system Orders is off
// UnitCmdDone (S12): drops ours[u] and guardRepair when the unit's own step has this tag
void ClearOwn(int unit, std::uint32_t tag);

// the unit's queue as the engine holds it (a factory: its orders for new units), at most `max` entries; `out` is cleared
int32_t QueueCount(const CUnit& unit);
const ::Command* FrontOf(const CUnit& unit);           // the first order, a factory's for its units; nullptr: none
void ReadTurnPrefix(const CUnit& unit, Core::Orders::TurnUnit& out);
// the same for a record just reset, but the front order alone where the turn needs no more (true)
bool ReadTurnFront(const CUnit& unit, const Core::Orders::DefFacts* def, Core::Orders::TurnUnit& out);
void ReadQueue(int unit, int max, std::vector<Core::Orders::OrderView>& out);
Core::Orders::CommandKind KindOf(int commandID);       // engine and game command ids to kinds
Core::Orders::OrderView ViewOf(const ::Command& command);

// An order the family gives: recorded in State::issued, given as synced code gives it (it passes the Allow chain).
// false: skipped (check mode, or no such unit).
bool Give(int unit, int commandID, std::span<const float> params, std::uint8_t options);
bool Remove(int unit, std::uint32_t tag);              // an engine remove of one entry
// ord_orders.lua Insert: an internal order put in front, remembered as the unit's own step when it took the front
void InsertAhead(int unit, int commandID, std::span<const float> params, Core::Orders::OwnKind kind, int target);
void SetMoveGoal(int unit, float x, float y, float z, float radius);
// S12 (KT1OrdersFallback.cpp; approved by S05/S10 2026-11-28): the waypoint fallback, the cut point and the step
// insertion. Orders LoadConfig calls it at game setup.
void RegisterQueueHandling(bool ownPhase);   // ownPhase (check mode): the due waypoint steps in a frame phase
// the due waypoint steps, inserted in front (on mode: from Spring.KT1.Orders.Step)
void InsertDueSteps(const SimContext& context);
// S12 (KT1OrdersFerry.cpp; approved by S05/S10 2026-11-28): Orders' pre-turn pass calls them in the Lua order: dropped
// reclaims, RunSelfDestructs, move tracking, RunFerries
void RunSelfDestructs(const SimContext& c);
void RunFerries(const SimContext& c);
// MO11: a player's drag or deletion of a point of the route on a beacon, from the HUD; true: the message was one
bool FerryPointMessage(const std::string& msg, int player, bool act);
// the route on this beacon as rules params, for the order lines and the HUD; transport: the one they name, -1 as it was
void PublishFerry(int marker, int transport = -1);
CUnit* MakeFerryMarker(const float3& pos, int team);   // null at the team's unit limit
void EndFerryHelpers(int transport);                   // the routes that joined this one's end with its beacon
void StandingRiders(const Core::Orders::FerryRoute& route, std::vector<int>& units);   // the riders that wait at its beacon and that it has not called
void ExtendFerryTrip(int transport);                   // a further ferry order while it is on its way out
void AddUnloadClient();   // the ferry's stop at set-down (UnitUnloaded)

// ord_refuse.lua: rules params cmb_refused and cmb_refused_frame (the HUD shows the refusal once)
void Refuse(int unit, const char* reason, int frame);

// what OrderRules' native rows do to Orders' state (a validator has no SimContext, so these take none)
// rules param fire_state, the engine's fire-state order (State::settingFire while it is given) and the unit's button
void SetFireState(int unit, Core::Orders::FireState state);
void NoteGiven(int unit, const ::Command& command);    // RecordGiven
void ToggleSelfDestruct(int unit, int frame, bool now = false);   // starts the countdown, or cancels a running one; now: kill-selected
void CancelSelfDestruct(int unit);                     // a stop
void SetFerryRoute(int transport, std::span<const float> params, int team, int frame);   // marker, route, stop, OrderAck
bool JoinFerry(int transport, int marker);              // port 11-079: runs the route on `marker` too; stop
void EndFerry(int transport);                          // removes the marker without a blast
void SetDive(int unit, bool submerged);                // the move type and the button
void ResetAutoSurface();                               // rebuild the derived index on the first step after start/load
void SetAutoSurface(int unit, bool on);                // UI-T14: the mode is saved in the button
bool AutoSurface(int unit);
void StepAutoSurface();                                // port 13-006: a flagged submerged sub attacking what it cannot hit surfaces
void SetStayInWater(int unit, bool stayInWater);       // the move type and the button (03-120)
void NoteLivingReclaim(int builder, int target);       // a reclaim step on a unit that may not take it
// the transport gates (the answer of AllowUnitTransportLoad and Unload)
bool AskTransportLoad(const CUnit& transport, const CUnit& cargo, bool engineAllows, int frame);
bool AskTransportUnload(const CUnit& transport, const CUnit& cargo, float x, float z, bool engineAllows, int frame);

// a saved game (KT1OrdersSave.cpp): what the game handed over at its load, which a loaded game's Lua does not hand again.
// Shared: the Native values over orders.json, the accepted-order words and the waypoint radii (OrdersShared.cpp);
// transport times: OrdersRowActions.cpp. Load replaces what is held (the def facts are built again on first use).
void SaveShared(Core::Orders::RuleSave& out);
void LoadShared(const Core::Orders::RuleSave& in);
void SaveTransportTimes(Core::Orders::RuleSave& out);
void LoadTransportTimes(const Core::Orders::RuleSave& in);

// coordinated attacks (OrdersCoordinate.cpp): the HUD's message (false: another message; `act` false: read only, check mode),
// a new game, a unit gone, and the saved groups
bool CoordinateMessage(std::string_view msg, int player, bool act);
void ResetCoordinated();
void ForgetCoordinated(int unit);
void SaveCoordinated(Core::Orders::RuleSave& out);
void LoadCoordinated(const Core::Orders::RuleSave& in);

} // namespace Internal
} // namespace Orders
} // namespace KT1

#endif
