/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 AMove core: the attack-move's walk, tick, pick and builder step (ord_orders.lua AMoveFrame, AMoveTick,
// AMoveStart, AMoveArrived, CapGroups, Pick, BuilderStep; REQ ORD-003 v1 R3 to R5, ORD-004 v1 R3 for the repair
// threshold). Every question to the engine and every order goes through Port, so the whole walk runs engine-free.
// LUA-FREE steps S03 and S04 together: the pick and the builder step are answered here, so no step waits for Lua. The
// state's events say what happened in the step (the trace column). No engine include.

#ifndef KT1_CORE_AMOVE_STEP_H
#define KT1_CORE_AMOVE_STEP_H

#include <cstdint>
#include <span>
#include <vector>

#include "AMoveState.h"
#include "Game/KT1/Core/MatchStart/NoRush.h"
#include "Game/KT1/Core/Orders/OrderTypes.h"

namespace KT1::Core::Orders {
struct PatrolConfig;                 // OrdersConfig.h
}

namespace KT1::Core::AMove {

struct FrontOrder {                  // entry 1 of the unit's queue
	bool amove = false;              // it is the game's attack-move
	uint32_t tag = 0;                // 0 with an empty queue
};
struct StepOrder {                   // ours[u]: the family's step ahead of the unit's order; None: none
	Orders::OwnKind kind = Orders::OwnKind::None;
	uint32_t tag = 0;
};
struct Engaged {                     // Targeting's reach and rank (GG.Cmb.Engage)
	bool can = false;
	float reach = 0;                 // elmos
	int32_t rank = 0;
};
struct EngagedPair {
	Engaged primary;                 // weapon 1
	Engaged any;                     // the best of all weapons
};
// what an army knows of an enemy. The numbers are the trace's: 0 and 1 are the no and yes of its older rows
enum class Sight : uint8_t {
	None = 0,                        // no contact now
	Seen = 1,                        // in sight now
	SeenBefore = 2,                  // on radar or sonar only; its kind is known from before
	Blip = 3                         // on radar or sonar only and never seen: its kind is not known
};
struct Friend {                      // a finished unit of the same army, not the builder itself
	UnitId id = Orders::NO_UNIT;
	float x = 0, z = 0;
	float health = 0, maxHealth = 0;
};
struct Wreck {
	int32_t id = -1;                 // the feature id; under 0: a standing enemy (its unit id less the unit limit)
	float x = 0, z = 0;
	float metal = 0;
};

// what a walk will ask about one of its units, told before it so that the port may find the answers for all of them at once
struct AheadAsk {
	UnitId unit = Orders::NO_UNIT;
	UnitId target = Orders::NO_UNIT;   // the one it fights; NO_UNIT: none
	int32_t onlyWeapon = 0;
};

class Port {
public:
	virtual ~Port() = default;

	// The asks of the walk that starts now, ascending by unit; empty: the walk is over. The answers must be those that Front and Engage
	// would give at their call: a port that keeps some drops them as soon as something in the walk may change one
	virtual void LookAhead(std::span<const AheadAsk> /*asks*/) {}

	// units
	virtual bool Valid(UnitId unit) = 0;
	virtual bool Position(UnitId unit, float& x, float& z) = 0;    // false: dying (its place still given) or no such unit
	virtual float Height(UnitId unit) = 0;                          // of the unit itself; 0: no such unit
	virtual const Orders::DefFacts& Facts(UnitId unit) = 0;
	virtual int32_t AllyOf(UnitId unit) = 0;
	virtual bool HoldsFire(UnitId unit) = 0;
	virtual FrontOrder Front(UnitId unit) = 0;
	virtual StepOrder OwnStepOf(UnitId unit) = 0;
	virtual int32_t ScanSteps(UnitId unit) = 0;                     // the first scanned weapon's interval; 0: none

	// targeting (COMBAT's TargetingApi.h)
	virtual Engaged Engage(UnitId unit, UnitId target, bool noLine, int32_t onlyWeapon) = 0;
	virtual EngagedPair Engage2(UnitId unit, UnitId target) = 0;    // no line of fire test
	virtual bool BestKey(UnitId unit, UnitId target, int32_t& group, int32_t& rank) = 0;   // false: no weapon may take it

	// what an army sees or has on radar or sonar
	virtual void Seen(int32_t ally, std::vector<SeenUnit>& out) = 0;      // the enemies whose SightOf is not None, ascending id
	virtual Sight SightOf(int32_t ally, UnitId enemy) = 0;
	virtual bool UnderWater(UnitId /*unit*/) { return false; }          // on the sub or sea bed layer
	virtual bool Wall(UnitId /*unit*/) { return false; }                // no unit picks it by itself
	virtual MatchStart::NoRush PickArea(UnitId /*unit*/) { return {}; }      // DS-000268: its army's no-rush circle while one runs

	// the builder step's search, within `radius` of (x, z)
	virtual void Friends(UnitId builder, float x, float z, float radius, std::vector<Friend>& out) = 0;
	// every wreck, map object and standing enemy worth reclaiming as the stores are, one that yields only energy too
	virtual void Wrecks(float x, float z, float radius, std::vector<Wreck>& out) = 0;

	// the pathfinder's way for the unit's move class; nothing for aircraft or when it fails
	virtual void Path(UnitId unit, const Goal& goal, std::vector<Point>& out) = 0;

	// what the task does
	virtual void MoveGoal(UnitId unit, float x, float z, float radius) = 0;   // at the ground's height
	virtual void DriveTo(UnitId unit, const Goal& goal) = 0;                  // the order's own point, radius 0
	virtual void RemoveOrder(UnitId unit, uint32_t tag) = 0;
	virtual bool WaitsForFormation(UnitId /*unit*/) { return false; }        // FRM-006 R10: at its leg's end, mates are not in place yet
	virtual bool HeldByScript(UnitId /*unit*/) { return false; }             // its own script holds it still: no headway is no arrival
	virtual bool Driving(UnitId /*unit*/) { return false; }                  // a ground unit still under way to its last move goal
	virtual bool InFormation(UnitId /*unit*/) { return false; }              // OR9a: this attack-move is a formation's
	virtual void DropOwnStep(UnitId unit) = 0;
	virtual void InsertStep(UnitId unit, Orders::OwnKind kind, int32_t target) = 0;   // Repair: a unit; Reclaim: a feature
	virtual bool SetMaxSpeed(UnitId unit, float speed) = 0;                   // false: the move type refuses
	// the focus fire and the rules params amove_state and amove_target
	virtual void ShowMode(UnitId unit, Mode mode, UnitId target) = 0;
};

struct Choice {                      // Pick's answer
	UnitId target = Orders::NO_UNIT;
	bool primary = false;            // weapon 1 takes it
	UnitId harmless = Orders::NO_UNIT;   // only without a target, for a PointerOnly escort: the enemy it halts for
};

// the walk's reused buffers
struct Scratch {
	std::vector<UnitId> due;
	std::vector<AheadAsk> asks;
	std::vector<SeenUnit> seen;
	std::vector<int64_t> visited;
	std::vector<UnitId> strip;
	std::vector<Friend> friends;
	std::vector<Wreck> wrecks;
	std::vector<Point> path;
	std::vector<Started> groups;
};

struct Walker {
	State& state;
	Port& port;
	const Params& params;
	const Orders::PatrolConfig& patrol;   // the repair threshold of the builder step
	Scratch& scratch;
	Step now = 0;
};

// the attack-move order reached the front of the unit's queue: asks the route, drives, notes the start for the group cap
void StartTask(Walker& w, UnitId unit, uint32_t tag, const Goal& goal);
// the step's walk over the units due, ascending; withOwnStep: units the family holds a step for
void RunWalk(Walker& w, std::span<const UnitId> withOwnStep);
void EndTask(Walker& w, UnitId unit);          // takes off the speed cap, clears focus and rules params
void UnitDestroyed(Walker& w, UnitId unit);    // the units attacking it are due at once; its own task ends
// after the unit turn: the attack-moves started this step to one point share the slowest member's speed
void CapGroups(Walker& w);
// ord_orders.lua Pick: over the enemies seen or on radar in the strip round the remaining route from (x, z) or the resume point
Choice PickEnemy(Walker& w, UnitId unit, float x, float z);
// An armed builder on attack-move repairs damaged friends, else reclaims wrecks, near its route and in its sight: one
// step ahead of the order. True when one was put there.
bool BuilderStep(Walker& w, UnitId unit, float x, float z);

} // namespace KT1::Core::AMove

#endif
