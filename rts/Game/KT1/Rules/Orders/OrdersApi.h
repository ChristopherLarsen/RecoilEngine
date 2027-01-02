/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 ORDERS: what other families call (today's GG.Ord readers: cmb_targeting, game_eco, ord_pickup, ord_transfer,
// snd_events, family GLUE's ferry and formation code, and the engine cases). Unit, team and feature ids and plain values
// only. The custom command ids are Core::Orders::CUSTOM_* (OrderTypes.h). While system Orders is off every read answers
// "nothing" (false, 0, -1, empty) and every write does nothing; Lua then still owns the state.
// Writes made while a system runs in check mode are skipped.

#ifndef KT1_RULES_ORDERS_API_H
#define KT1_RULES_ORDERS_API_H

#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Orders/MoveTracking.h"
#include "Game/KT1/Core/Orders/OrderTypes.h"
#include "Game/KT1/Core/Orders/OrdersState.h"

namespace KT1 {

struct SimContext;

namespace Orders {

void QueueReplaced(int unit); // accepted replacement invalidates deferred waypoint work

// port 17-074 (PARITY:faf-re CUnitAttackTargetTask): the unit has reached this attack order, and it is linked with attacks no
// unit has reached yet: it holds, neither moving nor firing on it. False for every order that is not linked.
bool AttackWaits(int unit, std::uint32_t tag);

// ---- attack-move (asks system AMove) -------------------------------------------------------------------------------

bool IsAMove(const SimContext& context, int unit);                 // the unit has a running attack-move task
int AMoveTarget(const SimContext& context, int unit);              // rules param amove_target; -1: none
// GG.Ord.amTargetOf[target]: the units whose task fights or waits on it, ascending, appended to `units`
void AmTargetOf(const SimContext& context, int target, std::vector<int>& units);

// ---- guard and patrol work -----------------------------------------------------------------------------------------

// GG.Ord.GuardTask: the work the unit's guard chain reaches (kind None when it is not guarding a builder)
Core::Orders::Task GuardTask(const SimContext& context, int unit);
int GuardRepairOf(const SimContext& context, int builder);         // GG.Ord.guardRepair[builder]; -1: none
int GuardShieldOf(const SimContext& context, int builder);         // GG.Ord.guardShield[builder]; -1: none
// every (builder, guarded unit) of guardShield, ascending builder, appended
void GuardShields(const SimContext& context, std::vector<std::pair<int, int>>& out);
void ClearGuardShield(const SimContext& context, int builder);     // the economy drops a stale entry
// GG.Ord.Refused: the engine's patrol or attack-move work was removed from this unit this step or the one before
bool Refused(const SimContext& context, int unit);
// ORD-004 v6 R8: how far off its route a patrolling unit takes a target, elmos; 0: no limit (system Orders off, or none
// set). The chase itself ends by the unit's own GuardReturnOf
float PatrolPursuitLimit(const SimContext& context);
// ORD-004 v6 R8: after a fight a patrolling unit goes on to its next patrol point, not back to where it left the route
bool PatrolGoesOn(const SimContext& context);
// DS-000245: a patrolling unit stands still between choosing something to reclaim and starting on it
bool PatrolHolds(const SimContext& context, int unit);
// the original's GuardScanRadius of a definition, elmos; 0: system Orders off, or none
float GuardScanOf(const SimContext& context, int unitDefID);
// RR-21: the original's GuardReturnRadius of a definition, elmos (its default where none is set); 0: never chases;
// below 0: system Orders off
float GuardReturnOf(const SimContext& context, int unitDefID);
// ORD-003 v3 R13, R16, R18: how far from the target's centre a ground unit given an attack order on a unit comes to rest,
// elmos; 0: the stock approach (system Orders off, or none set)
float AttackStopDistance(const SimContext& context);

// ---- fire state (ORD-010 R1) ---------------------------------------------------------------------------------------

Core::Orders::FireState DefaultFireState(const SimContext& context, int unitDefID);
Core::Orders::FireState FireStateOf(const SimContext& context, int unit);   // Free for a unit not tracked
// rules param fire_state, the engine's fire-state order and the unit's button
void SetFireState(const SimContext& context, int unit, Core::Orders::FireState state);

// ---- move tracking verdicts (pure; the cases ask them) -------------------------------------------------------------

bool EngineEndsBlocked(const SimContext& context, int unit);       // the fork's route follower ends a blocked move itself
bool EngineDropped(const SimContext& context, float ageSteps, float ux, float uz, bool hasStart, float sx, float sz,
                   float gx, float gz);
bool RedirectUnreachable(const SimContext& context, const Core::Orders::RedirectQuery& query, bool boxedIn);
bool StaleFill(const SimContext& context, float ux, float uz, bool hasNearest, float nx, float nz, float gx, float gz,
               bool boxedIn);
// GG.Ord.RefillDue: the schedule's answer for a move filled before, on the live change grid
bool RefillDue(const SimContext& context, const Core::Orders::MoveTrack& move, float x, float z, bool terrainDeforms);
bool OrderFillBeyond(const SimContext& context, float x, float z, float gx, float gz);
bool TieNear(const SimContext& context, float px, float pz, float gx, float gz, float r);
void MarkBlockChange(const SimContext& context, float x, float z, float radius);

// ---- ferry routes (ORD-007 R4, R5) ---------------------------------------------------------------------------------

bool HasFerry(const SimContext& context, int transport);
// while one stands, an order given is a rule's own and ends no ferry (the EndsFerry row)
class FerryStays {
public:
	FerryStays();
	~FerryStays();
	FerryStays(const FerryStays&) = delete;
	FerryStays& operator=(const FerryStays&) = delete;
private:
	bool before = false;
};
int FerryMarker(const SimContext& context, int transport);         // -1: no route
int FerryEndMarker(const SimContext& context, int transport);      // always -1: a route has one marker (UI-GAP-024 R4)
void FerryWaiting(const SimContext& context, int transport, std::vector<int>& units);   // in arrival order, appended
void FerryStanding(const SimContext& context, int transport, std::vector<int>& units);  // those waiting at the beacon now, appended
// UI-GAP-024 v4 R7: `unit` was given the order to use `marker`; false if it is no route's marker
bool UseFerry(const SimContext& context, int unit, int marker);
// UI-GAP-024 v5 R9: `unit` is a live route's marker (a right-click on it is the order to use it)
bool IsFerryMarker(const SimContext& context, int unit);
// port 11-079 (PARITY:faf-re CUnitGuardTask / CUnitFerryTask): `transport` runs the live route on `marker` too (its beacon,
// end and riders; its own trip). false: no live route on it, or the transport is not tracked
bool JoinFerry(const SimContext& context, int transport, int marker);
// ORD-005 v5 R8, R9: `unit` holds a slot of `guarded`'s guard formation; the orders rule walks it there
bool HasGuardRing(const SimContext& context, int unit, int guarded);
// it has a slot and is not alone there: it does not strike back at what attacks its charge (ORD-005 v5 R9)
bool GuardsInGroup(const SimContext& context, int unit, int guarded);
// IN2: the engineer keeps a spot of its own beside its charge (Core/Orders/TurnRun.cpp FollowSpot): the engine's guard does not walk it
bool KeepsGuardSpot(const SimContext& context, int unit);
// it takes the repair order, so its guard helps: engineers, commanders, stations. Not a submarine or carrier, whose build rate is
// for its own missiles or deck (PARITY:faf-re CUnitGuardTask.cpp:1370-1374, category REPAIR)
bool GuardHelps(const SimContext& context, int unit);
// the guarded unit makes a missile, upgrades or has a damaged shield, and the guard stands out of its reach: it walks up
// (PARITY:faf-re CUnitGuardTask.cpp:1377-1436, CUnitRepairTask.cpp:436-471)
bool WalksToHelp(const SimContext& context, int unit, int guarded);
// IN2: the guard, with no slot, is on its way back to its charge and takes no enemy before it is there (Core/Orders/GuardRules.h GuardInPlace)
bool GuardWalksBack(const SimContext& context, int unit, int guarded);
// UI-GAP-024 v6 R7: `transport`'s route has it at its wait spot beside the marker (within the wait standoff plus the
// return distance of the marker); false with no route, or while it is still on its way there
bool FerryBeside(const SimContext& context, int transport);
// UI-GAP-024 v6 R8, R10: a load onto `transport` by a unit that is not one of its route's riders. Added to the queue
// (`queued`): held behind the ferry order, the route kept; true (the load does not run). Replacing the queue: the route ends.
// joined: the units the same command has sent aboard before it
bool FerryLoadHeld(const SimContext& context, int transport, int unit, bool queued, std::span<const int> joined);
// MO11: an order with Shift to `unit`, a rider `transport` collects for its ferry route: kept, and given once it is down. false: no such rider
bool KeepForRide(const SimContext& context, int transport, int unit, int command, int options, const std::vector<float>& params);
// `unit`'s load order onto `transport` waits behind that one's ferry order
bool FerryHolds(const SimContext& context, int transport, int unit);

// ---- goal cells (mov_goal_cell's records; read by the waypoint step) -----------------------------------------------

void NoteGoalCell(const SimContext& context, int unit, const Core::Orders::GoalCellRecord& record);
std::span<const Core::Orders::GoalCellRecord> GoalCellRecords(int unit);
std::span<const Core::Orders::GoalCellRecord> GoalCellRecords(const SimContext& context, int unit);

} // namespace Orders
} // namespace KT1

#endif
