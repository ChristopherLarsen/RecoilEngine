/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Orders core: move tracking (ord_orders.lua TrackMoves and its helpers; REQ PTH-003 v2 R1, R7, PTH-004 v3 R3, R5):
// stale and give-up timing, the reachability fill's schedule and budget, the redirect of an unreachable goal, and the
// footprint probes. Pure functions; the adapter asks the engine (positions, fills, move tests). No engine include.
//
// Time thresholds stay seconds x steps per second in float, compared with whole step differences as the Lua compares
// frames; only periods are whole step counts (Rate::Every). Speeds from the engine are elmos per step.

#ifndef KT1_CORE_ORDERS_MOVE_TRACKING_H
#define KT1_CORE_ORDERS_MOVE_TRACKING_H

#include <cstdint>

#include "GuardRules.h"      // Trig
#include "OrdersState.h"

namespace KT1::Core::Orders {

struct OrdersConfig;

struct TrackParams {
	Step period = 1;                 // steps between passes
	Step refill = 1;                 // steps between refills
	float giveUp = 0;                // the rest in steps, as float
	float aheadRecent = 0;
	float stuckStill = 0;
	float stuckNoGain = 0;
	float stopStill = 0;
	float trustStill = 0;
	float retryWindow = 0;
	float refillMax = 0;
	float arrive = 0;                // the arrival radius, elmos
	float endSlack = 0;              // arrival radius plus the slack, elmos
	float progressMin = 0;           // elmos
	float gain = 0;                  // elmos
	float movingSpeed = 0;           // elmos per step
	float ahead = 0;
	float aheadRadius = 0;
	float redirectNear = 0;
	float redirectSmallFill = 0;     // squares
	float tieTolerance = 0;
	float beyond = 0;                // BeyondElmo
	float refillNear = 0;            // elmos
	float refillMoved = 0;           // elmos
	int32_t fillSquares = 0;
	int32_t fillBudget = 0;          // 0: none
	int32_t tiePoints = 0;
	int32_t retryMax = 0;
	bool schedule = true;
	bool skipFarOrderFill = true;
	bool skipFarRefill = true;
	bool tiesNearest = false;        // the tie points nearest first, until none left can be nearer (kt1steplight 512); the same point
	Trig trig;                       // set by the caller after MakeTrackParams (TiePoint reads cos and sin)
};
// Rate must be set (the host sets it before any system starts)
TrackParams MakeTrackParams(const OrdersConfig& config);

// a pass runs every period, and on the step after a ground mover was given a move
bool TrackingDue(Step now, bool anyFresh, const TrackParams& p);

// the move's life
MoveTrack BeginTrack(uint32_t tag, float gx, float gz, Step now, float sx, float sz);
MoveTrack RedirectedTrack(uint32_t tag, float gx, float gz, float aimX, float aimZ, Step now, Step start, int32_t tries);
void NoteGain(MoveTrack& m, float dist, Step now, const TrackParams& p);
void NoteSpeed(MoveTrack& m, float speed, Step now, const TrackParams& p);
void ForcedStop(MoveTrack& m, float x, float z, Step now);   // stunned, carried or under construction: the clocks wait
// keeps the last position of progress; true when the unit has not moved progressMin for `wait` steps (the caller
// then asks whether anything ahead of it is moving)
bool WaitedByPosition(MoveTrack& m, float x, float z, Step now, const TrackParams& p, float wait);
// PARITY: faf-re CAiPathNavigator.cpp:1833-1863: no change of place at all, a push included, for more than 30 ticks in a row
bool AtRest(const MoveTrack& m, Step now);
// DESIGN (PTH-002-J, pr-move-107): the original has no clock by place. Ours stays where units jostle for a place at one goal, for they come to
// rest later here than there; and for one pushed about elsewhere only as a backstop, 12 x 5 s, the minute that L23305 proved on the gap
inline constexpr float GOAL_CROWD_ELMO = 96.0f, NUDGED_GIVE_UPS = 12.0f;
float PlaceClock(const MoveTrack& m, float dist, Step now, const TrackParams& p);   // the steps WaitedByPosition waits, with SupComRestClock
bool IsStuck(const MoveTrack& m, float dist, Step now, const TrackParams& p);   // standing without gaining, not owed a fill
bool EndsAtRedirectStop(const MoveTrack& m, float dist, Step now, const TrackParams& p);
bool ShortOfGoal(float x, float z, float gx, float gz, const TrackParams& p);   // farther than arrival radius plus slack
// the trace columns stale_due and giveup_due: the first step the timer can end the move; NO_STEP while it cannot
Step StaleDue(const MoveTrack& m, const TrackParams& p);
Step GiveUpDue(const MoveTrack& m, const TrackParams& p);

// a friend ahead (PTH-002 R2): false when the goal is nearer than 1 elmo, else the centre of the look ahead
bool AheadPoint(float x, float z, float gx, float gz, const TrackParams& p, float& px, float& pz);
// that friend is "making progress": it moves now, or its own tracked move moved recently
bool CountsAsProgressing(float speed, const MoveTrack* other, Step now, const TrackParams& p);

// the fill's schedule
float BeyondElmo(const OrdersConfig& config);
bool OrderFillBeyond(float x, float z, float gx, float gz, float beyondElmo);   // Chebyshev distance over it
Step NextRefill(Step now, UnitId unit, Step period);        // within a period, on the unit's own phase
bool FillWanted(const MoveTrack& m, Step now, bool outsideStructures, const TrackParams& p);
inline bool IsOrderFill(const MoveTrack& m) { return m.nextReach == NO_STEP && m.reachAt == NO_STEP; }
// no fill for a goal beyond the flood: recorded as the undecided verdict it would give (order and refill)
void RecordSkippedFill(MoveTrack& m, UnitId unit, Step now, float x, float z, const TrackParams& p);
bool RefillDue(const MoveTrack& m, Step now, float x, float z, const ChangeGrid& changes, bool terrainDeforms,
               const TrackParams& p);
// DESIGN: an "unreachable" answer far from the goal is used only once the unit has stood for trustStill with no friend ahead (RedirectUnreachable).
// false: such an answer could not be used now. That alone does not make the refill useless: its answer may differ from the last one, so the
// refill is left out only when ClosedAreaHolds too. True where something near changed, refillMax passed or the unit was near the goal at that
// fill. Not for ships (their answer is used at any distance). ord_reach_sched "0": always true, as before
bool UnreachableRefillUseful(const MoveTrack& m, Step now, float x, float z, const ChangeGrid& changes, bool queuedBehind, const TrackParams& p);
// Whether the last unreachable answer still stands: no blocking change in the closed area or at its edge since, the unit still there, its
// footprint lying the same way (shape). False: not known (no fill since a load, a fill that kept no area), a tiny pocket (its answer waits for
// the unit to be boxed in, which a step aside can do), or a fill from a square the unit did not fit on, left by a square or more.
bool ClosedAreaHolds(const State& state, const MoveTrack& m, float x, float z, uint8_t shape);
// the area for a fill's cells: one already kept with the same cells, or a new one; 0 for none
int32_t KeepArea(State& state, const std::vector<int32_t>& cells);
void DropUnusedAreas(State& state);
void PostponeRefill(MoveTrack& m, UnitId unit, Step now, const TrackParams& p);
bool MakeUpFillWanted(const MoveTrack& m, Step now, bool outsideStructures, const TrackParams& p);
// REQ PTH-003 v2 R2 (the goal becomes unreachable during the move): a blocking change near the goal since the move's last
// fill (a structure, a closed ring of impassable ground) asks for a fill at once, even while the unit still gains. Only
// within redirectNear of the goal: a verdict there moves the order at once (RedirectUnreachable).
bool GoalChangedSinceFill(const MoveTrack& m, const ChangeGrid& changes, bool outsideStructures, const TrackParams& p);
constexpr Step REFILLS_HOLD = -2;        // DESIGN: State::refillTurn: orders' own fills wait, so no refill goes
constexpr Step REFILLS_RELEASE = -3;     // DESIGN: this less a step: one refill last filled at that step or before goes, though orders wait
constexpr int REFILL_SLOT = 10;          // DESIGN: passes between two such releases, about a second
bool BudgetLeft(const State& state, const TrackParams& p);
void NoteFill(MoveTrack& m, UnitId unit, Step now, float x, float z, Reach verdict, const TrackParams& p);

// the redirect
struct RedirectQuery {
	bool naval = false;
	Reach verdict = Reach::Undecided;
	bool hasNearest = false;
	float nx = 0, nz = 0;            // the fill's nearest reachable point
	float gx = 0, gz = 0;
	bool hasVisited = false;
	float visited = 0;               // squares the fill visited
	float stillSteps = 0;            // standing this long; 0 while queued behind a friend
};
// IfBoxed: yes only when the unit is boxed in where it stands (the caller probes only then)
enum class Redirect : uint8_t { No, Yes, IfBoxed };
Redirect RedirectUnreachable(const RedirectQuery& q, const TrackParams& p);
// the fill's nearest point is where the unit already stands while the goal is far: unused unless the unit is boxed in
bool StaleIfNotBoxed(float ux, float uz, bool hasNearest, float nx, float nz, float gx, float gz, float endSlack);
bool TieNear(float px, float pz, float gx, float gz, float r, float tolerance);
// a move gone at once with the unit where it was ordered and the goal not near
bool EngineDropped(float ageSteps, float ux, float uz, bool hasStart, float sx, float sz, float gx, float gz,
                   const TrackParams& p);
void TiePoint(int32_t k, float gx, float gz, float r, const TrackParams& p, float& px, float& pz);
// the redirect's move point: past the stop point by the arrival radius, unless the engine ends a move at its goal
void RedirectAim(float x, float z, float nx, float nz, bool exactGoal, const TrackParams& p, float& tx, float& tz);
// a redirected move gone at once while the unit has not come near its point: give it again
bool RetryDroppedRedirect(const MoveTrack& m, bool away, bool noCommand, Step now, const TrackParams& p);

// footprint probes (PTH-004 v3 R5)
void BoxProbe(int32_t k, int32_t directions, float x, float z, float radius, const Trig& trig, float& px, float& pz);
// |px - vx| < hx + vhx and the same on z
bool FootprintsOverlap(float px, float pz, float hx, float hz, float vx, float vz, float vhx, float vhz);
bool InYard(float x, float z, float vx, float vz, float vhx, float vhz);       // within the longer half side, either facing
bool InFootprint(float x, float z, float vx, float vz, float vhx, float vhz);

} // namespace KT1::Core::Orders

#endif
