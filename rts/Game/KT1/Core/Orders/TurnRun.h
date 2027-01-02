/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: what the busy-unit turn does for one unit after TurnStep.h has planned it (LUA-FREE S05 on mode):
// the attack-move start, the reach work, the guard check and the assist, the strip and the patrol check, in
// ord_orders.lua's order (EngWork, CheckReach, CheckWalk, CheckGuard, CheckAssist, GG.Ord.GuardTask, CheckPatrol;
// REQ ORD-004 v3, ORD-005 v2, ECO-006 v1 R3). The world is read and the orders are given through ActPort; the family's
// own records (own, walk, stall, given, guardRepair, guardShield, stripped) are read and written in State. One run
// serves the live engine, the check's dry run (a port that gives nothing) and the Core tests. No engine include.

#ifndef KT1_CORE_ORDERS_TURN_RUN_H
#define KT1_CORE_ORDERS_TURN_RUN_H

#include <cstdint>
#include <span>
#include <vector>

#include "GuardRules.h"
#include "PatrolWork.h"
#include "OrdersState.h"
#include "TurnStep.h"

namespace KT1::Core::Orders {

struct OrdersConfig;

// The side of a unit as the one that acts sees it: an allied unit counts as its own, whatever its ally team
constexpr int32_t SideFor(int32_t viewer, int32_t other, bool sameSide) { return sameSide ? viewer : other; }

// a unit as the actions read it
struct UnitView {
	int32_t defId = 0;
	int32_t ally = -1;               // SideFor the unit whose turn it is
	float x = 0, y = 0, z = 0;
	float vx = 0, vz = 0;            // elmos per step
	float radius = 0;
	float health = 0, maxHealth = 0;
	float build = 1;                 // build progress
	bool beingBuilt = false;
	bool dead = false;               // Spring.GetUnitIsDead
	bool holdsFire = false;          // rules param fire_state is "hold", or a walking bomb: it finds no enemy (Detonator.h)
	bool airborne = false;
	bool fuelShort = false;          // uses fuel and its tank is not full
	bool reclaimable = true;
	bool neutral = false;            // a neutral unit (ORD-004 v6 R5: not reclaimed)
	bool held = false;               // its script, a stun or a carrier keeps it where it is
};

struct RingView {
	UnitId guarded = NO_UNIT;
	float dx = 0, dz = 0;
	bool settled = false;
};

struct StepOrderSpec {               // an order the turn puts in front
	CommandKind kind = CommandKind::Other;   // Attack, Repair, Reclaim, Capture, Guard, Move or Build
	int32_t id = 0;                          // Build only: the engine's command id (minus the def id)
	uint8_t numParams = 0;
	float params[4] = {0, 0, 0, 0};         // a build: x, y, z, facing
};

// whether the ground lets a builder come within reach of its work. Later: not looked now, ask again at the next check
enum class WayIn : uint8_t { Open, Shut, Later };

class ActPort {
public:
	virtual ~ActPort() = default;

	virtual bool Unit(UnitId unit, UnitView& out) = 0;     // false: no such unit (Spring.ValidUnitID)
	// the units of the circle, in the engine's cylinder order; `out` is cleared
	virtual void InCylinder(float x, float z, float radius, std::vector<UnitId>& out) = 0;
	// IN2: what a guard may go for within `reach`: the units, and the false contacts whose jammer is within `jammerReach`
	virtual void GuardTargets(UnitId guard, const UnitView& me, float reach, float jammerReach, std::vector<UnitId>& out) {
		(void)guard; (void)jammerReach;
		InCylinder(me.x, me.z, reach, out);
	}
	virtual bool Seen(int32_t ally, UnitId enemy) = 0;     // the army's intel sees it
	virtual bool Blip(int32_t ally, UnitId enemy) = 0;     // seen or on its radar (11-078: guards answer blips)
	// DS-000051: the unit's target-priority lane for the enemy (BestEnemy): < 0 its weapons cannot take it, 0 no
	// priorities known, else lower is better
	virtual int32_t TargetLane(UnitId unit, UnitId enemy) { (void)unit; (void)enemy; return 0; }
	virtual UnitId Building(UnitId builder) = 0;           // GetUnitIsBuilding; NO_UNIT: nothing
	virtual bool Reclaiming(UnitId builder, int32_t target, bool feature) = 0;   // it is at work on that unit or feature
	virtual bool Capturing(UnitId builder, UnitId target) { (void)builder; (void)target; return false; }
	// over the ground alone: slopes, water and buildings. Units that stand in the way do not count, so a jam is Open; Open too when it cannot tell
	virtual WayIn WayTo(UnitId unit, float x, float z, float reach) { (void)unit; (void)x; (void)z; (void)reach; return WayIn::Open; }
	// the unit's queue now, at most `max` entries; `out` is cleared
	virtual void Queue(UnitId unit, int32_t max, std::vector<OrderView>& out) = 0;
	virtual bool Feature(int32_t feature, float& x, float& z, float& radius) = 0;   // radius < 0: its def gives none
	virtual float GroundHeight(float x, float z) = 0;
	virtual bool CanStand(int32_t defId, float x, float y, float z) = 0;            // TestMoveOrder
	virtual bool ShieldHasRoom(UnitId unit) = 0;
	// a structure going up or upgrading whose guards leave when it is done: no factory, shield, silo or mobile unit
	virtual bool SiteOrUpgrade(UnitId unit) { (void)unit; return false; }
	// it upgrades, takes an upgrade or makes a missile: a guard of it adds to that
	virtual bool WorksOnItself(UnitId unit) { (void)unit; return false; }
	// OR2b: `buildId` (a build order's id) is a structure and on the unit's own build list
	virtual bool BuildsStructure(UnitId unit, int32_t buildId) { (void)unit; (void)buildId; return true; }
	virtual bool EnergyEmpty(UnitId unit) = 0;             // the energy store of the unit's team is empty
	virtual float MassShare(UnitId unit) = 0;              // the mass store of the unit's team, 0 to 1
	virtual float EnergyShare(UnitId unit) = 0;            // the energy store of the unit's team, 0 to 1
	virtual PatrolArea WorkArea(UnitId unit) = 0;
	virtual bool BeingReclaimed(UnitId unit) = 0;
	virtual void FeatureYield(int32_t feature, float& mass, float& energy) = 0;   // what reclaiming it gives now
	// the reclaimable features of the circle; `out` is cleared
	virtual void Reclaimable(float x, float z, float radius, std::vector<int32_t>& out) = 0;
	virtual bool Ring(UnitId unit, RingView& out) = 0;     // the guard's slot in the guarded unit's guard formation; false: none
	virtual void SetRingSettled(UnitId unit, bool settled) = 0;

	virtual void StartAMove(UnitId unit, uint32_t tag, float x, float y, float z) = 0;
	// one CMD.REMOVE order naming the tags
	virtual void Remove(UnitId unit, std::span<const uint32_t> tags) = 0;
	// the unit stands still: it has chosen something to reclaim on its patrol and starts it at the next check
	virtual void Hold(UnitId unit) { (void)unit; }
	// one internal order inserted at the front; true when it then is the front, `tag` its tag
	virtual bool Insert(UnitId unit, const StepOrderSpec& order, uint32_t& tag) = 0;
	// the Remove and the Insert between these two aim the unit's own guard walk anew; the match does the same with or without them
	virtual void ReaimBegins(UnitId unit) { (void)unit; }
	virtual void ReaimEnds() {}
};

struct ActParams {
	GuardParams guard;
	ReachParams reach;               // reach.trig is the caller's
	float repairThreshold = 0;       // ORD-004 v1 R3
	float massGate = 0;
	float energyGate = 0;            // ORD-004 v6 R3
	float pursuitLimit = 0;          // ORD-004 R8: distance from the patrol route in elmos, zero disables the limit
	float patrolReachScale = 1;      // ORD-004 v11 R6: share of the scan radius off the route (config patrol.reach_scale)
	Step patrolDelay = 0;            // DS-000245: from a patrol's choice of a job to its start; 0: at once
	int32_t maxUnits = 0;            // reclaim parameters from here up name features
};
ActParams MakeActParams(const OrdersConfig& config, int32_t maxUnits, const Trig& trig);   // needs Core::Rate

// reused lists, so a steady run allocates nothing
struct ActScratch {
	std::vector<OrderView> queue, queue2, guard;   // guard: CheckAssist's own queue
	std::vector<UnitId> near, near2;
	std::vector<uint32_t> tags;
	std::vector<UnitId> chain;
	std::vector<int32_t> features;
	std::vector<TurnStrip> strips;
	std::vector<GuardSpot> spots;
};

struct Actor {
	State& state;
	ActPort& port;
	const ActParams& params;
	ActScratch& scratch;
	Step now = 0;
};

// Everything `work` asks for, for the unit whose facts planned it. The unit must be tracked in the state.
void RunTurnWork(Actor& actor, const TurnUnit& unit, const TurnWork& work);

// the parts, for the tests
void CheckPatrol(Actor& actor, UnitId unit);
void CheckGuard(Actor& actor, UnitId unit, UnitId guarded, uint32_t orderTag);
void CheckGuardSpot(Actor& actor, UnitId unit, float x, float z, uint32_t orderTag);   // the guard of a spot on the ground
bool CheckAssist(Actor& actor, UnitId unit, UnitId guarded);
Task GuardTask(Actor& actor, UnitId unit);   // kind None: nothing to do (lead may still be named)
void CheckReach(Actor& actor, UnitId unit, CommandKind kind, float target);
void CheckWalk(Actor& actor, UnitId unit);
// ORD-006 and the reclaim rule of the family's frame: none here

} // namespace KT1::Core::Orders

#endif
