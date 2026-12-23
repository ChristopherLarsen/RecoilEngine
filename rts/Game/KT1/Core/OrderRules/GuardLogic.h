/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OrderRules core: the tests behind the table's conditions, and the state the guard rules keep (the nine guard
// gadgets and the refuse rules of ord_orders.lua). Pure functions; the adapter gathers the facts and gives the orders.
// No engine include.
//
// Besides the Allow chain the system has frame work: a transferred factory's queue trim is repeated on the next steps
// (ord_transfer.lua), idle aircraft over water are looked at (mov_air_idle_water.lua), and cargo of a short set-down is
// moved when it leaves the transport (mov_air_unload_gap.lua).

#ifndef KT1_CORE_ORDER_RULES_GUARD_LOGIC_H
#define KT1_CORE_ORDER_RULES_GUARD_LOGIC_H

#include <cstdint>
#include <span>
#include <vector>

#include "OrderRuleRow.h"
#include "Game/KT1/Core/Common/Column.h"
#include "Game/KT1/Core/Common/DenseIndex.h"
#include "Game/KT1/Core/Common/SortedIdList.h"
#include "Game/KT1/Core/SimHost/UnitColumns.h"

namespace KT1::Core::OrderRules {

using Orders::Step;
using Orders::UnitId;

// ---- state ---------------------------------------------------------------------------------------------------------

struct ReclaimStill {                // ord_reclaim_still.lua rec[b]
	bool seen = false;
	Step last = Orders::NO_STEP;     // the last step asked
	Step since = Orders::NO_STEP;    // first stopped in reach
};
struct IdleAir {                     // mov_air_idle_water.lua air[u], held[u]
	bool held = false;               // the idle mode is held at "fly"
	int32_t mode = 1;                // what is given back (1: land when idle)
};
struct UnloadPending {               // mov_air_unload_gap.lua pending[transport]
	bool active = false;
	float x = 0, z = 0;              // where its cargo goes when it is out
};
struct TransferPending {             // ord_transfer.lua pending[factory]
	bool active = false;
	int32_t team = -1;               // the new team
	int32_t keep = 0;                // queued items that stay (the one in progress)
	int32_t tries = 0;
};

class State {
public:
	void Init(int32_t maxUnits);
	DenseIndex::Slot Track(UnitId unit);
	DenseIndex::Slot SlotOf(UnitId unit) const { return units.index.SlotOf(unit); }
	void Forget(UnitId unit);        // UnitDestroyed
	void BeginStep();                // empties `reissued`

	// the per-row guard against a row asking about the order it re-issues
	bool Reissuing(UnitId unit, int32_t row) const;
	void SetReissuing(UnitId unit, int32_t row, bool on);

	SimHost::UnitColumns units;
	Column<uint64_t> reissuing;      // one bit per row
	Column<ReclaimStill> reclaim;    // by builder
	Column<IdleAir> idleAir;
	Column<UnloadPending> unload;
	Column<TransferPending> transfer;
	SortedIdList landers;            // aircraft that land when idle, ascending
	SortedIdList transfers;          // factories with a pending trim, ascending

	bool settingIdleMode = false;    // the idle-mode order of the frame work (the HeldIdleMode row lets it through)

	std::vector<Orders::OrderIssue> reissued;   // per step: trace column reissued
};

// ---- the tests -----------------------------------------------------------------------------------------------------

bool BeyondMap(float x, float z, float mapX, float mapZ);
// raw line-of-sight bits of the issuer's army: 1 in sight, 2 radar, 4 seen before
bool EnemyUnseen(bool allied, bool hasLosState, int32_t losBits);
// the same, except an attack on an enemy structure seen before is accepted (INT-007 v5 R4b)
bool EnemyUnseen(bool allied, bool hasLosState, int32_t losBits, bool attackOnStructure);
bool Unreclaimable(UnitId unit, UnitId target, const Orders::DefFacts& targetDef);
// the kind an engine fight order to a point becomes: attack-move for an armed unit (or a pointer-only escort with a halt radius), else move
Orders::CommandKind AttackMoveRewrite(const Orders::DefFacts& def);
// ORD-010 v6 R6: false: refuse. factoryRally: a factory's fight to a point. Internal orders and self-destruct pass.
// An attack-move order counts as a fight, here and for the Carried condition; a unit that accepts attack accepts it.
bool PackAccepts(const Orders::DefFacts& def, Orders::CommandKind kind, bool factoryRally);
// 11-052: a factory guarding an allied factory assists its production (PARITY:fa-lua factory assist); the pack's
// short factory list must not refuse it
// 11-125: a unit still being built refuses a given order, unless it is a factory or its def takes orders while built
// (PARITY:faf-re Sim.cpp); internal orders pass, and so does
// self-destruct, which is no order in the original: it takes any selected unit (PARITY: lua/selfdestruct.lua ToggleSelfDestruct)
bool RefusesUnbuilt(const Orders::DefFacts& def, Orders::CommandKind kind, bool beingBuilt, bool internal);
bool FactoryAssistsFactory(const Orders::DefFacts& def, Orders::CommandKind kind, bool targetAlliedFactory);
// 11-052, PARITY:faf-re CUnitGuardTask (factory assist): an idle factory guarding a factory takes one slot of the guarded
// queue. queueDefs: the guarded queue's build defs, front first; buildable: whether the helper can build each one. A slot
// may be taken when it is not the front (that one is being built), or it is the only one and the guarded queue repeats.
// remove: the guarded queue loses the slot (no repeat); under repeat it keeps it.
struct AssistPick {
	int32_t index = -1;   // -1: nothing to take
	bool remove = false;
	// An order rejected by the helper must not cost the leader a slot.
	uint32_t TransferredTag(std::span<const uint32_t> tags, bool accepted) const {
		if (!accepted || !remove || index < 0 || static_cast<std::size_t>(index) >= tags.size()) return 0;
		return tags[index];
	}
	// DS-000037, PARITY:faf-re CUnitGuardTask::TryDispatchFactoryOrUpgradeFromGuardQueues: under repeat the taken slot
	// goes to the back of the guarded queue (MoveCommandToBackOfQueue), so helpers work through the whole loop.
	// The lone slot (index 0) is the one being built: moving it changes nothing, so it stays.
	bool toBack = false;
	bool Rotates(bool accepted) const { return accepted && toBack && index > 0; }
};
// the guarded queue after a helper takes `pick`: removed, rotated to the back, or (a lone repeat slot) left as it is
void ApplyAssistTake(std::vector<int32_t>& queue, const AssistPick& pick);
AssistPick PickAssistSlot(std::span<const int32_t> queueDefs, std::span<const uint8_t> buildable, bool repeat);
bool DefAccepts(const Orders::DefFacts& def, Orders::CommandKind kind);      // ord_edge.lua R6 (spc_accepts)
// the fire state a game fire-state order sets: its parameter, else the next in the cycle
Orders::FireState NextFireState(Orders::FireState current, bool hasParam, float param);
// an engine fire-state order from elsewhere: the engine's hold is hold, any other value free
Orders::FireState FireFromEngine(int32_t engineValue, int32_t engineHold);
bool DiveWanted(bool hasParam, float param, bool submerged);
// OR3c: whether a dive or surface order drops the orders before it, with Shift too. PARITY: lua.nx2 orders.lua:383-416, 485-490 and
// keyactions.lua:1394-1397, 1470-1473: D and Shift+D give one order; faf-re CCommandLuaFunctionRegistrations.cpp:2313: it clears
inline bool DiveClearsQueue(bool wanted, bool submerged) { return wanted != submerged; }
bool StayInWaterWanted(bool hasParam, float param, bool stayInWater);
bool ShortMove(float dx, float dz, float minDistance);                       // MOV-019 v3 R1
// a queued move of `queue` lies within the cancel distance of (x, z)
bool NearQueuedMove(std::span<const Orders::OrderView> queue, float x, float z, float cancel);
// MOV-003 v4 R3: the goal's cell centre, `rest` short of it on the way from (fx, fz); y is the caller's ground height
void RestPoint(float x, float z, float fx, float fz, float cell, float rest, float& outX, float& outZ);

// air set-down short of a held spot (MOV-016 v9 R12)
struct UnloadPoints {
	float landX = 0, landZ = 0;
	float cargoX = 0, cargoZ = 0;
};
bool PlanUnloadPoints(float fx, float fz, float sx, float sz, float landGap, float cargoGap, float same,
                      UnloadPoints& out);   // false: the transport is on the spot
bool HoldsSpot(float ux, float uz, float radius, float sx, float sz, float cargoRadius);

// 03-114: try the requested set-down first, then neighbouring spaces for a batch
// or a newly occupied point. Keep the engine's chosen drop if none fit.
template<class Fits>
bool ShortDropSpot(float x, float z, float stride, Fits fits) {
	if (fits(x, z)) return true;
	// A model's radius may extend just past the requested gap. Check a half
	// stride before moving a whole diameter, and the four sides before corners.
	const auto sides = [&](float step) {
		return fits(x, z - step) || fits(x + step, z) || fits(x, z + step) || fits(x - step, z);
	};
	if (sides(stride * 0.5f)) return true;
	constexpr int rings = 2;   // DESIGN: a local adjustment, never a search across the map
	for (int r = 1; r <= rings; ++r) {
		if (sides(stride * r)) return true;
		for (int n = -r; n < r; ++n) {
			if (n == 0) continue;
			if (fits(x + stride * n, z - stride * r) || fits(x + stride * r, z + stride * n) ||
				fits(x - stride * n, z + stride * r) || fits(x - stride * r, z - stride * n))
				return true;
		}
	}
	return false;
}

// an attack on a unit only remembered from a sighting, within range: attack its position. A contact on radar or sonar now stays the
// target, so the order follows it (OR1b, pr-ord-26; PARITY:faf-re CUnitAttackTargetTask.cpp:1278-1293, CAiTarget.cpp:297-330)
bool OnlyRemembered(int32_t losBits);
bool KnownTargetInRange(float range, float distSq);

// reclaim only while standing still: one asked step; true when the latency has passed
bool Still(float vx, float vz, float limit);   // elmos per step
bool AskReclaim(ReclaimStill& record, bool still, Step now, Step latency);

// ORD-012 R5: a location order's first coordinate is never the id of a unit.
inline bool EndsOnTransfer(const Orders::OrderView& order, int32_t target) {
	using Orders::CommandKind;
	return order.numParams == 1 && order.params[0] == static_cast<float>(target)
		&& (order.kind == CommandKind::Guard || order.kind == CommandKind::Repair || order.kind == CommandKind::Attack);
}

// ORD-012 v3 R6: queued builds kept by a transfer
int32_t TransferKeep(bool building, int32_t builds);
// PARITY: FAF SimUtils.lua TransferUnitsOwnership (read for reference): a factory given mid-build keeps that item and
// comes out paused, paused before or not; 15-037 stations and drones are paused too
bool PauseAfterTransfer(bool stationOrDrone, bool factoryBuilding);

} // namespace KT1::Core::OrderRules

#endif
