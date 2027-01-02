/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: what a patrol, a guard and a guarding builder do at their turn (ord_orders.lua CheckPatrol,
// CheckGuard, CheckAssist, GuardShield and the engineering flow's walk to a free spot; REQ ORD-004 v1, ORD-005 v2,
// ECO-006 v1 R3). Pure decisions; the adapter reads the units and gives the orders. No engine include.

#ifndef KT1_CORE_ORDERS_GUARD_RULES_H
#define KT1_CORE_ORDERS_GUARD_RULES_H

#include <array>
#include <cstdint>

#include "OrdersState.h"

namespace KT1::Core::Orders {

struct OrdersConfig;

// The nearest of the units offered. The Lua keeps two tie rules, both kept here.
struct Nearest {
	UnitId id = NO_UNIT;
	float distance = 0;
	// equal distance: the lower id (patrol and guard sight of an enemy by army, the attack-move builder step)
	void OfferByLowestId(UnitId unit, float d);
	// equal distance: the one offered first, so offer in the engine's cylinder order (patrol repair, guard engage)
	void OfferFirst(UnitId unit, float d);
};

// a guard hits back at whoever struck its charge within the window (stock MobileCAI's test; AirCAI had it reversed)
inline bool RecentAttack(int lastAttackFrame, int frame, int window) { return lastAttackFrame + window > frame; }
// DS-000051: the original's FindBestEnemy for guard and patrol: the lowest target-priority lane wins, distance only breaks
// ties within a lane. lane < 0: the unit's weapons cannot take it (skipped); 0: no priority known (all equal: nearest).
inline int32_t TargetLaneOf(int32_t group, int32_t rank) { return group * 256 + rank; }   // weapon 1's lanes first
struct BestEnemy {
	UnitId id = NO_UNIT;
	int32_t lane = 0;
	float distance = 0;
	void Offer(UnitId unit, int32_t lane, float d, bool lowestIdTie);
};

// KT1-NEXT-1317: a guard of a unit ends when that unit is aboard a transport (the original's guard task returns at once when
// the guarded unit is attached and not being built, CUnitGuardTask 0x00614434), as at its death; it does not wait for the unload
inline bool GuardEndsAboard(bool guardeeTransported, bool guardeeBeingBuilt) { return guardeeTransported && !guardeeBeingBuilt; }

// OR2a: a guard nearer its standing charge than the place the engine's guard walk wants stays where it is; the original moves a guard only
// when it is too far off, never away (CUnitGuardTask.cpp:951-974, 1781-1787). The walk out and Follow's walk in took turns for 11 s, 3.5 to 12
// map units from the charge (case OR2A-STANDS). A charge that cannot move, a factory, keeps the walk out: its exit stays clear (DESIGN)
inline bool GuardStands(bool chargeCanMove, float sqrDistance, float walkDistance) {
	return chargeCanMove && sqrDistance < walkDistance * walkDistance;
}

// a unit below the threshold share of its health (ORD-004 v1 R3)
bool NeedsRepair(float health, float maxHealth, float threshold);   // PARITY: CUnitPatrolTask.cpp:675, strictly below

struct GuardParams {
	Step check = 1;                  // steps between checks
	float half = 0;                  // half the guard radius, elmos
	float leadSteps = 0;             // follow the guarded unit's place this many steps on
	float behind = 0;                // elmos short of that point
	float movingSpeed = 0;           // elmos per step
	float ringSettle = 0;            // elmos
	float cell = 0;                  // a map unit, elmos
	float ferryNear = 0;             // a ferry marker's guard: stopping distance it walks to, elmos (UI-GAP-024 v3 R6)
	float ferryFar = 0;              // and beyond which it walks back, elmos
	float stillSpeed = 0.05f;        // DESIGN: elmos per step, given here at 30 a second; slower, a guard of a ferry marker counts as standing
};
GuardParams MakeGuardParams(const OrdersConfig& config);

// R5 and the group guard's ring place (FRM-005; the ring itself is family GLUE's)
struct FollowFacts {
	float gx = 0, gy = 0, gz = 0;    // the guarded unit
	float vx = 0, vz = 0;            // its velocity, elmos per step
	float ux = 0, uz = 0;            // the guard
	bool repairs = false;            // the guard is a builder that repairs
	bool frontIsMove = false;        // the guard's front order is a move
	float frontX = 0, frontZ = 0;    // that move's point
	bool chargeMoves = false;        // the guarded unit's kind can move
	bool hasRing = false;            // a slot of the guarded unit's guard formation; ringDx, ringDz: from that unit
	float ringDx = 0, ringDz = 0;
	bool ringSettled = false;
	float coverRadius = 0, coverDeltaY = 0;   // 17-216: mobile bubble
	float separation = 0;            // body clearance; 0: an aircraft
	int32_t spread = 0;              // a ferry marker's guard: its place round the marker, 0 to 7 (unit id mod 8)
	bool still = false;              // the guard stands (horizontal speed below GuardParams::stillSpeed)
	float guardedSide = 0;           // the guarded unit's larger footprint side, elmos
	float guardScan = 0;             // the guard's own guard scan radius, elmos; with guardedSide 0 too: the DESIGN near
	float holdWithin = 0;            // an engineer guard: twice its build distance, elmos; 0: none
};
struct FollowPlan {
	bool removeOwnFront = false;     // take back the family's own step in front first
	bool move = false;               // insert a follow move to (x, y, z)
	float x = 0, y = 0, z = 0;
	bool ringSettled = false;        // the ring place's new settled flag (write it back when hasRing)
};
FollowPlan PlanFollow(const FollowFacts& facts, const GuardParams& p);
// PARITY:faf-re CUnitGuardTask.cpp:894-913, 951-974, 1781-1787, 1821-1825: after a fight a guard only walks back, and takes the next enemy
// once it is within the guarded footprint + half its scan radius of its own place: its slot, an engineer's spot (both given here as
// ringDx, ringDz), or the charge itself for an aircraft
bool GuardInPlace(const FollowFacts& facts, const GuardParams& p);
// the spots an engineer guard may keep, nearest first within a ring: the guarded unit's own place, then square rings round it, each
// two of the guard's footprints out (PARITY:faf-re CUnitGuardTask.cpp:793-824, Unit.cpp:15538-15668). Ring 0 is that place alone.
struct GuardSpot { float x = 0, z = 0; };
void SpotRing(float gx, float gz, float ux, float uz, float guardSide, int32_t ring, std::vector<GuardSpot>& out);
// an engineer that keeps such a spot: no shield bubble to hold over the charge (17-216)
bool KeepsSpot(const DefFacts& def);
// its guard adds its build rate to its charge's missile, upgrade or shield: it takes the repair order, or its def has no list of orders
bool HelpsCharge(const DefFacts& def);
// two points are in the same map unit cell
bool SameCell(float ax, float az, float bx, float bz, float cell);
// a guard of a ferry marker (UI-GAP-024 v3 R6): within ferryFar it stays; farther, it walks to ferryNear on its own side
FollowPlan PlanFerryGuard(const FollowFacts& facts, const GuardParams& p);

// R3: the assist step a guarding builder should hold. leaveAlone: its own factory (the engine's guard and the economy
// assist it): nothing is changed. Neither flag: take back any assist step and walk.
struct AssistWant {
	bool leaveAlone = false;
	bool wanted = false;
	CommandKind kind = CommandKind::Other;   // Repair, Reclaim, Capture or Guard
	int32_t param = NO_UNIT;                 // the order's parameter (a wreck: feature id plus maxUnits)
};
AssistWant WantedAssist(const Task& task, UnitId unit, UnitId guarded, const DefFacts& def, int32_t maxUnits);

// R2: does an armed guard turn on enemies near the guarded unit? Not an engineer guarding an engineer (ACU and SACU are
// engineers): PARITY:faf-re CUnitGuardTask.cpp:551-555 sets the guard's reaction off for that pair
bool GuardReacts(const DefFacts& guard, const DefFacts* guarded);

// PARITY:faf-re CUnitGuardTask.cpp:1829-1835 (TryResolveGuardBuildBlueprint, DispatchMobileBuildTask): a guard of a
// builder whose lead work is a build order with no site yet places the same building itself, at the same place
bool WantsMirrorBuild(const OrderView& leadWork, bool leadHasSite, const DefFacts& guard);
// the same build: command id and position (and facing, when both carry one)
bool SameBuild(const OrderView& a, const OrderView& b);

// the guard tops up the guarded unit's shield: full health, finished, and the shield has room
bool WantsShield(float health, float maxHealth, bool beingBuilt, bool shieldHasRoom);

// The trig the Lua's math.cos, math.sin and math.atan2 call. Core may not include the engine's synced maths and the C
// library's differs between builds, so the adapter hands the engine's functions in (SpotPoint, PlanWalk).
struct Trig {
	float (*cos)(float) = nullptr;
	float (*sin)(float) = nullptr;
	float (*atan2)(float y, float x) = nullptr;
};

// the walk of a builder held out of reach
struct ReachParams {
	Step every = 1;
	Step walkingEvery = 1;
	float stall = 0;                 // steps
	float walkSlack = 0;             // steps
	float walkTimeFactor = 0;
	float progress = 0;              // elmos, as are the rest
	float inside = 0;
	float minOut = 0;
	float clear = 0;
	float tried = 0;
	float out = 0;
	float arcStep = 0;               // radians
	float doneInside = 0;
	float featureRadius = 0;
	float giveUp = 0;                // steps
	float stand = 0;
	float unitRadius = 0;
	float stepsPerSecond = 0;
	int32_t spots = 0;
	int32_t tries = 0;
	Trig trig;                       // set by the caller after MakeReachParams
};
ReachParams MakeReachParams(const OrdersConfig& config);

bool ReachCheckDue(UnitId unit, Step now, bool walking, const ReachParams& p);   // spread over units by id
// keeps the stall record of this target; true: look for a free spot now
bool NoteReach(ReachStall& stall, CommandKind kind, float target, float dist, float reach, Step now, const ReachParams& p);
// the clock of a builder out of reach: whether it has stayed near one place for p.giveUp. held: its script or a stun keeps it there
bool StandsOut(ReachStall& stall, float x, float z, bool held, Step now, const ReachParams& p);
float SpotRadius(float targetRadius, float reach, const ReachParams& p);
void SpotPoint(int32_t i, float tx, float tz, float r, const ReachParams& p, float& sx, float& sz);
bool SpotTried(const ReachStall& stall, float sx, float sz, const ReachParams& p);
void NoteSpotSearch(ReachStall& stall, float dist, Step now);                     // counts the try, restarts the clock
void NoteSpot(ReachStall& stall, float sx, float sz);

// the way there goes round outside the ring of builders: back out, along the circle, then in to the spot
struct Walk {
	int32_t count = 0;
	std::array<std::array<float, 2>, WALK_ORDERS> points{};   // in driving order, the spot last
	float length = 0;
};
Walk PlanWalk(float ux, float uz, float tx, float tz, float spotX, float spotZ, float dist, float reach,
              const ReachParams& p);
void BeginWalk(ReachStall& stall, float length, float speed, Step now, const ReachParams& p);   // speed: elmos per second
// in reach of the work behind the walk
bool WalkArrived(float ux, float uz, float tx, float tz, float reach, const ReachParams& p);
bool WalkExpired(const ReachStall& stall, Step now);
void EndWalk(ReachStall& stall, Step now);                                        // the next check may pick another spot

} // namespace KT1::Core::Orders

#endif
