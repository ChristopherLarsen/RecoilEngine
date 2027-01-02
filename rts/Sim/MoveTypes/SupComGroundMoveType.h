/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#pragma once

#include "Game/KT1/Core/Move/StepAhead.h" // KT1 hook: march cost
#include "GroundMoveType.h"

#include "Game/KT1/Core/Recoil/RecoilTilt.h"   // after GroundMoveType.h: its creg chain defines USING_CREG for Tilt
#include "Game/KT1/Core/Move/CrossField.h"     // KT1 hook: march cost
#include "Game/KT1/Core/Move/LineSquares.h"    // KT1 hook: march cost
#include "Game/KT1/Core/Move/Priority.h"       // 03-023 unit priority rules
#include "Game/KT1/Core/Move/StepAsks.h"       // asked for in a threaded pass, done after it
#include "Game/KT1/Core/Move/TrafficChecks.h"  // MO3 who steps aside head-on
#include "Game/KT1/Core/Move/GiantWay.h"       // after GroundMoveType.h, as HoverLean.h
#include "Game/KT1/Core/Move/HoverLean.h"      // after GroundMoveType.h: its creg chain defines USING_CREG for State

#include <array>
#include <cstdint>

/// the words of the footprint water line step (CSupComGroundMoveType::SnapWaterLine)
using SupComWaterLineWords = std::array<std::uint32_t, 48>;

/**
 * @brief Ground movement with continuous-time speed rules.
 *
 * A variant of CGroundMoveType selected per unit with the unit-definition custom
 * parameter `supcom_move = "1"`. Path following, steering, collisions and the
 * order handling are the base class's; this class replaces the speed integration,
 * the arrival, blocked steps and the vertical placement:
 *
 *  - speed rises at the unit's acceleration up to its top speed, horizontally;
 *  - under water the top speed follows the move class's depthModParams, as the engine's own ground movement;
 *    on the sea floor (amphibious) or on water (hover) it is also scaled by supcom_water_speed_factor (MOV-009 R7);
 *  - braking starts where constant braking plus the settle brings the unit to
 *    rest at its stopping point, and is not undone for the same order;
 *  - below brake / settle_rate the speed decays exponentially, and the unit is at
 *    rest (and the order complete) once it falls under stop_speed;
 *  - the turn rate limit grows with speed when a turn radius is given;
 *  - a step whose footprint would leave the map or enter impassable terrain is
 *    not taken, the speed drops to zero, and the next step restarts at
 *    blocked_restart times the top speed;
 *  - the unit sits at the mean terrain height under its footprint corners and,
 *    unless upright, tilts with the plane spanned by the corner diagonals;
 *    upright and sink_lower units are lowered by upright_sink times the spread;
 *  - an idle allied unit of this move type that a moving one touches in front makes way: it moves to the
 *    nearest free spot off the mover's route (PTH-002 R3); a unit holding position does not;
 *  - ships (Ship move class) ride on the water surface; submarines (`supcom_submarine`) cruise
 *    `supcom_dive_depth` below it and dive or surface over `supcom_dive_time` along a smooth curve,
 *    ordered from Lua with MoveCtrl.SetGroundMoveTypeData(unitID, "submerged", bool); in water shallower than the
 *    dive depth a dive stops supcom_floor_clearance above the floor (MOV-011 R7); from the start of a dive until
 *    fully surfaced a submarine moves at `supcom_sub_speed_mult` times its top speed (03-121)
 *
 * All rates are continuous (per second) and are integrated exactly over each
 * simulation frame, including phase changes inside a frame.
 */
class CSupComGroundMoveType : public CGroundMoveType
{
	CR_DECLARE_DERIVED(CSupComGroundMoveType)

public:
	/// KT1 march cost: the serial ground loop begins or ends, and a unit's own update in it is done (UpdateCrossing)
	static void BeginCrossMatch();
	static void BeginCrossStep(bool on);
	static void BeginCrossUnit(const CUnit* u);
	/// KT1 march cost: a serial pass comes to this unit soon (Core/Move/FetchAhead.h). ground: the ground loop
	static bool FetchesAhead();
	static void FetchUnit(int stage, int id, bool ground);
	/// kt1crowdfast 512: true: LookAhead for every unit, on any thread, before the loop's first unit
	static bool BeginLooksAhead();
	void LookAhead() const;
	/// kt1hashonce 8: true: WorkOutStep for every unit, on any thread, before the loop and before BeginCrossStep
	static bool BeginStepsAhead(int units);
	static void StandsFast();
	void WorkOutStep();
	/// kt1hashonce 16, after BeginStepsAhead and before WorkOutStep; then after BeginCrossStep: true: LookRoundAhead for every unit, on any thread
	static bool BeginFacesAhead(const std::vector<int>& turns);
	static bool BeginLooksRoundAhead();
	void LookRoundAhead() const;
	/// kt1crowdfast 2048: true: WaterLineAhead for every unit, on any thread, before the loop's first unit
	static bool BeginWaterLineAhead();
	void WaterLineAhead() const;
	static void CrossUnitDone(const CUnit* u);

	CSupComGroundMoveType(CUnit* owner);

	static bool IsWantedBy(const UnitDef* ud);

	void StartMovingRaw(const float3 moveGoalPos, float moveGoalRadius) override;
	void StartMoving(float3 pos, float moveGoalRadius) override;
	void StartMoving(float3 pos, float moveGoalRadius, float speed) override { StartMoving(pos, moveGoalRadius); }
	void StopMoving(bool callScript = false, bool hardStop = false, bool cancelRaw = false) override;

	void UpdateUnitPosition() override;
	bool Update() override;

	/// handles "submerged" (bool: dive or surface a submarine), "supcomHeadingFree" (bool, hover units: follow the
	/// route without turning, Lua sets the heading; MOV-005 R7) and "supcomStayInWater" (bool: the stay-in-water
	/// toggle, 03-120: swap between the primary and the water-only move def), everything else as the base class
	bool SetMemberValue(unsigned int memberHash, void* memberValue) override;

	/// movement layer (MOV-009): "land", "seabed", "water" or "sub"
	const char* GetLayerName() const;
	/// the direction a step is taken in: the unit's front, or for a heading-free hover unit its waypoint direction
	float3 MotionDir() const;
	/// amphibious unit on the sea floor (MOV-009 R8): at the water line, or with a switch depth the kept layer
	bool OnSeabed() const;
	float GetContactLift() const override { return contactLift; }
	bool OnTerrain() const { return onTerrain; } // KT1 hook: GroundStance
	int OnDeck() const { return onDeck; } // KT1 hook: GroundStance, the unit whose raised platform it stands on, or -1
	void SnapToFactoryDeck(const CUnit* factory); // KT1 hook: use the ground footprint during a scripted exit
	bool HeadingLocked() const override;
	void ClipCollisionForce(float3& force) const override;
	bool WantReverseTurnGo(const float3& wpDir, const float3& ffDir) const;
	bool HoldForTurn(int dir) const;
	bool GetHeadingFree() const { return headingFree; }
	/// KT1 hullturn (LUA-FREE S19): the native rule gives the hull direction to itself (on) or back to the move type
	/// (off), as "supcomHeadingFree" does from Lua; refused (false) for a unit that is not hover, as there
	bool SetHeadingFree(bool on);
	/// recoil tilt (03-068): an impulse in world axes; the part along the hull's forward direction is thrown away
	/// and the rest wobbles the hull (no position push). Synced callers only: the wobble enters the synced
	/// orientation. No trigger is wired (the original's firing trigger is unknown) and SetMemberValue is not used:
	/// it carries one float, not an xyz impulse
	void AddRecoil(float x, float y, float z);
	/// true while SetWaypointDir steers straight at the goal instead of along the path's waypoints (read-only: the
	/// last straight-line answer for this goal, never a new test)
	bool GetDirectSteer() const;
	/// formation follower (FRM-006): no path; steers to a place the formation rule moves (elmos), braking to rest there
	bool FollowingLeader() const { return followOn && !followFinal && progressState == Active; }
	/// started as a follower and still going, to the moving place or to its own final slot
	bool StartedAsFollower() const { return followOn && progressState == Active; }
	/// `aim` is on the map (the formation rule clamps it)
	void SetFollowAim(const float3& aim) { followAim = aim * XZVector; followFinal = false; }
	void FollowToSlot() { followFinal = true; }   ///< straight on to the goal
	void FollowOwnPath();                         ///< a path of its own to the goal, at the present speed
	void FollowAgain();                           ///< back from its own path to the place
	/// the points it is still to pass, nearest first (elmos): the goal alone while it steers straight at it; none while its path is not
	/// in yet. The engine's temporary waypoint (one square towards the goal while a search waits in the queue) is no point of the route
	void RouteAhead(std::vector<float3>& points) const;
	/// the straight line from a to b is open to its footprint
	bool FollowLineClear(const float3& a, const float3& b) const { return RouteLineClear(a, b); }
	/// the footprint this move type drives with (elmos)
	float GetFootprintX() const { return footprintX; }
	float GetFootprintZ() const { return footprintZ; }
	/// the hover height above the corner references (elmos; 0 = not a hover unit)
	float GetHoverHeight() const { return hoverHeight; }
	float GetLayerChangeOffset() const { return layerChangeOffset; } // DS-000063
	/// diagnosis (Lua GetUnitMoveTypeData): speed (elmos per frame), phase, braking, frames blocked
	float GetStepSpeed() const { return scSpeed; }
	int GetStepPhase() const { return scPhase; }
	bool GetStepBraking() const { return scBraking; }
	int GetBlockedFrames() const { return scBlockedFrames; }
	/// springsetting SupComExactGoal (synced Lua reads it: an order aimed at a point the footprint fits ends there)
	static bool ExactGoalEnabled();
	// PTH-008 v4 R4: standing at its stop beyond a covered goal with the order kept active (the orders tracker leaves it)
	bool CoverHolding() const { return coverHolding; }
	// waiting its turn at a gap (the orders tracker does not fail it)
	bool WaitsAtGap() const;
	bool WaitsForOpposed() const;
	static bool NudgesCount();   ///< switch SupComNudgesCount
	static bool TrafficWaits();  ///< switch SupComTrafficWaits
	static bool RestClock();  ///< switch SupComRestClock
	bool MovedLately() const;    ///< its place changed within the last tick
	/// a submarine's current depth below the water surface (elmos)
	float GetDepth() const { return CurrentDepth(); }
	bool IsSubmarine() const { return submarine; }
	bool IsSubmergedOrdered() const { return subOrdered; }
	int DepthStartFrame() const { return depthStartFrame; }   // the last dive or surface order; the creation frame before any
	/// 03-120: the stay-in-water toggle as ordered (true while the water-only move def drives)
	bool IsStayInWater() const { return stayInWater; }
	/// 03-023: the live formation facts the priority rules compare (group, lead, slot order, lag to the lead)
	void SetFormationPriority(int group, int lead, int order, float distance);
	bool StayInWaterCapable() const { return stayInWaterCapable; }
	bool IsDiving() const;
	bool IsDived() const { return submarine && subOrdered && !IsDiving(); }   ///< fully down, also where a shallow floor ended the dive
	bool BelowSurface() const;  ///< 03-085/121: includes both dive transitions
	static bool OtherPart(const CUnit& a, const CUnit& b);   ///< one dived, one not: neither is in the other's way
	static bool DivedPast(const CSolidObject* a, const CSolidObject* b);   ///< the same, asked only when one of them is a submarine
	bool DeckGunShut(float openFrames) const;  ///< KT1 N40: submerged, or surfaced for less than openFrames
	/// MOV-011: a dive or surfacing is under way, or ended this frame (the last Update puts the unit at its end depth); an idle submarine must not sleep (SupComHalfRate) until then
	bool DepthMoving() const;

protected:
	bool ArrivalAllowed() const override;
	// SupComHalfRate::PlanOffTick: also no coast poll, make-way or walk-back pending; a wobble unit (03-064) is
	// never plan-quiet: its re-roll is gated on the frame number, and the half-rate parity (id + frame odd) would
	// skip every re-roll tick of an odd-id unit, freezing its wobble while idle; nor is a hull that still leans from its last braking
	bool SupComPlanQuiet() const override { return CGroundMoveType::SupComPlanQuiet() && !DepthMoving() && hoverLeanWobbleFactor == 0.0f && (hoverLeanSlope == 0.0f || KT1::Core::Move::HoverLean::Settled(recoilTilt)) && !wpCoast && scPushStep < 0 && !scYielding && !yieldReturning && yieldMover < 0 && !gqHeld; }
	bool HoldLastLeg() override;
	bool WantBackTurn() const;
	bool WantReverse(const float3& wpDir, const float3& ffDir) const override;
	/// MOV-PAR M-4 (parity plan 3): the reverse rules of the original (SupComParityReverse, units without supcom_reverse_angle)
	bool ParityReverse() const;
	/// MOV-PAR M-4: the unit may back up at all (a reverse speed, its heading its own)
	bool CanBackUp() const;
	/// MOV-PAR M-4: the cosine of the angle between the front and the goal (1 ahead, -1 behind); d gets the distance (elmos)
	float GoalAlign(float& d) const;
	/// MOV-PAR M-4: a reverse may start under half the top speed or while already backing
	bool ReverseMayStart() const;
	/// MOV-PAR M-4: in a turn of more than 30 degrees, the footprint does not fit ahead (a probe of the footprint plus the
	/// braking distance)
	bool NoRoomAhead() const;
	/// the same probe behind the unit: a swing that would back into something ends, and the unit goes on forwards
	bool NoRoomBehind() const;
	/// backShut: set by a swing that ran out of room behind, cleared once the way is ahead or the front is blocked too
	void UpdateBackShut();
	void HeldLegProgress();
	float HeldLegAlign() const;
public:
	/// read-only state for Spring.GetUnitMoveTypeData (keys supcom*)
	void PushLuaState(struct lua_State* L) const;
protected:
	bool IsAtGoal() const override;
	bool BrakesAhead() const override;
	bool DrivesThrough() const override;
	bool PressesAtTaken() const override;
	bool PatrolLegWaits() const override;
	bool CoverStopHolds(const float3& pos) const;
	long long FrontCommandTag() const;
public:
	bool IsMovingTowards(const float3& pos, float radius, bool checkProgress) const override;
	float GetGoalRadius(float s = 0.0f) const override;
protected:
	bool CoverCrossing() const;
	void AdjustPosToWaterLine() override;
	void SnapToLayer();                  ///< the land/water snap without the timed transition (03-070)
	void SyncSubCategory();         ///< KT1 N1: a submarine's surface/underwater category follows its layer
	bool LayerTransitionActive() const;  ///< a timed layer transition is blending (03-070)
	/// lookForDeck false: the caller has just looked and found no raised platform
	void AdjustCornersToWaterLine(bool hover, const CUnit* factory = nullptr, bool lookForDeck = true);
	// exact reuse of the footprint water line step (SupComGroundMoveType.cpp, AdjustPosToWaterLine): every input and output of
	// the step, bitwise, except the heights, which SupComHeightStamp guards
	using WaterLineWords = SupComWaterLineWords;
	void SnapWaterLine(WaterLineWords& w, bool hover) const;
	void KeepInsideMap() override;
	bool FootprintAtMapEdge() const;

private:
	enum Phase {
		PHASE_DRIVE  = 0, // accelerating or at top speed
		PHASE_BRAKE  = 1, // constant braking
		PHASE_SETTLE = 2, // exponential settle
		PHASE_REST   = 3,
	};

	void ResetForNewOrder();
	void ExactGoalRadius();
	/// seen: the last place of a walk along a line, which fitted: what it stood on is not read again
	bool FootprintFitsAt(const float3& pos, KT1::Core::Move::FootSeen* seen = nullptr) const;
	void HoldEarlyArrival();
	bool ThereByRadius() const;
	// PTH-008 v4 R4, R4b, R4c with the R4e default: the goal's crowd, read at the order's start
	void ClassifyCoveredGoal(const float3& g, std::vector<float3>* crossWay = nullptr);
	bool CoverCrossAim(const float3& opos, float3& aim); // KT1: PTH-008 R4, in by the near end of the lane through a covered goal
	bool CoverRouteAim(const float3& opos, float3& aim);   ///< PTH-008 v5 R4e: round a crowd to the open way to its clear goal
	void CoveredStopOnContact();
	void CoverCrossHold();
	void CoverHoldLook();   // serial, from FlushCoverAsks
	/// SupComGapQueue (serial update): the gap ahead, this unit's place in its queue and the room behind the unit ahead
	// Update's two halves, and the first one ahead of its turn (kt1hashonce 8)
	enum StepBits { STEP_MOVED = 1, STEP_GOES_ON = 2, STEP_NO_GAP = 4 };
	int TakeStep();
	bool LookRound(bool moved, bool noGap);
	bool StepWorkedOut(int& step);
	std::array<KT1::Core::Move::StepSpan, 4> StepSpans();
	int GapAxisAt(const float3& wp, float3& at, bool passing) const;
	bool NoGapOnWay() const;
	void UpdateGapQueue(bool noGap);
	void UpdateCrossing();
	// KT1 march cost (Core/Move/CrossField.h)
	static KT1::Core::Move::CrossMover CrossMoverOf(const CUnit* u);
	static KT1::Core::Move::CrossMover CrossMoverBy(const CUnit* u, bool& line);
	static bool CrossFieldReady();
	static bool BuildCrossField();
	bool CrossingAhead(const KT1::Core::Move::CrossLook& look, int thread) const;
	float CrossReach() const;
	KT1::Core::Move::CrossLook CrossLookOf(const float3& dir, float reach) const;
	void CrossingUnits(const float3& dir, float reach) const;
	float BehindLook() const;
	void GiveWayAmong(const std::vector<CUnit*>& units, const float3& dir, int held);
	struct LiveFaces;
	struct FacesAhead;
	template<class Faces> KT1::Core::Move::CrossChoice GiveWay(const std::vector<CUnit*>& units, const float3& dir, int held, const Faces& faces) const;
	struct FaceReader;
	void NoteStanding() const;
	void NoteStepped() const;
	bool FaceHolds() const;
	bool LookedAhead(KT1::Core::Move::CrossChoice& choice) const;
	static void LookTurnOver(const CUnit* u);
	static KT1::Core::Move::HeadOn HeadOnPartBy(const KT1::Core::Move::PriorityFacts& own, const KT1::Core::Move::PriorityFacts& other, bool sameTeam, bool arrives);
	/// MO3: whether the lower-ranking unit of mt, coming at this one, has room for its wide step aside
	bool HeadOnRoom(const CSupComGroundMoveType* mt, const float3& udir, const float3& opos) const;
	bool HeadOnRoom(const CSupComGroundMoveType* mt, const float3& udir, const float3& opos, const float3& theirs) const;
	/// PTH-009-D: aim, or while a structure refuses the unit's steps the way off its corner (Core/Move/TrafficChecks.h OffWallAim)
	void ForgetSlideSide();
	float3 OffWall(const float3& aim, const float3& plain, const float3& opos) const;
	/// MO2a (serial update): a unit that stands on the path within the look ahead: plan again, with it counted
	void ReplanRoundStander();
	/// plans again when a structure stands on the path ahead
	void ReplanShutWay();
	/// whether the footprint fits at wp (or near it) but not one footprint to either side across one axis; at, dir: the
	/// point and the axis through the gap, pointing away from the unit
	bool GapAt(const float3& wp, float3& at, float3& dir, bool passing = false) const;
	bool NoWallNear(const float3& p, float within) const;
	// KT1 crowd step cost: the axis (0 x, 1 z, -1 none) a one-unit gap at or beside wp is crossed on, and where
	int FindGap(const float3& wp, float3& at) const;   ///< -1 none, else the axis; with TWO_WIDE when two units fit in it side by side
	int FindTwoWide(const float3& p, float3& at) const;
	bool GroupComesThrough(const float3& at, const float3& dir) const;
	int RememberedGap(const float3& wp, float3& at) const;
	// FindGap's answer and everything it was read from. Not saved: it is only ever what FindGap would return
	struct GapMemo {
		std::array<float, 9> inputs = {}; // waypoint, footprint, half size, and the path bounds where they hold this unit
		const void* moveDef = nullptr;
		unsigned int terrain = 0;         // 0: empty
		bool alongX = false;
		int axis = -1;
		float3 at;
	};
	mutable std::array<GapMemo, 2> gapMemo; // the current and the next waypoint
	mutable unsigned char gapMemoNext = 0;
	// what FootprintBlocked reads besides the terrain, for a unit that stands where it does
	std::array<float, 12> GroundInputs(const float3& wp) const;
	// FitWaypoint's looks at the ground for a unit whose steps are refused, and everything they were read from. Not saved, as GapMemo
	struct PressedMemo {
		std::array<float, 12> inputs = {};
		const void* moveDef = nullptr;
		unsigned int terrain = 0;         // 0: empty
		bool alongX = false;
		bool open = false;                // the ground lets the footprint along the line to fit
		bool searched = false;            // aim is the answer when no structure is asked about
		float3 fit, aim;
	};
	mutable PressedMemo pressedMemo;
	/// a gap between structures one unit wide through the point p: its centre, direction and half length (PTH-009 R2)
	int StructGapOpen() const;   // the most open squares across a gap that two of these units do not fit side by side
	bool NoStructureNear(const float3& p, float within) const;
	bool StructureGapAt(const float3& p, float3& at, float3& dir, float& depth) const;
	/// whether this unit takes the gap found at at, and if so joins it
	bool TakeGap(const float3& at, const float3& dir);
	bool GapHasStander(const float3& at, const float3& dir, float depth) const;
	/// SupComGapQueue: the steering target while queued with the waypoint already past the gap
	float3 GapQueueTarget(const float3& cwp, const float3& opos, const float3& target) const;
	void StandAside(float s, float queueRoom);
	void UpdateLane();
	/// SupComGapQueue: the way from p to the gap's centre (by the mouth from off its line); negative beyond it
	float GapDist(const float3& p) const;
	float GapWayLeft(float along) const;   // what a queued unit makes headway by

	/// distance needed to come to rest from speed v (elmos, v in elmos per frame)
	float StoppingDistance(float v) const;
	/// advances the speed state over one frame; returns the distance travelled
	float Advance(float topSpeed, float stopDist, bool stop);
	float AdvanceBraking(float dt, float& dist);
	void AdvanceDrive(float dt, float topSpeed, float& v, float& dist) const;

	bool FootprintBlocked(const float3& pos) const;
	bool FootprintBox(const float3& pos, KT1::Core::Move::SquareBox& box) const;
	bool SquaresImpassable(const KT1::Core::Move::SquareBox& box) const;
	int BlockedSquares(const float3& pos, float* cx, float* cz) const;
	bool FootprintOnStructure(const float3& pos) const;
	float FootprintDepth(const float3& pos) const;
	float FootprintOverlapArea(const float3& pos) const;
	bool HasFurtherPoint() const;
public:
	/// one-line hook in CUnitHandler::Update after UpdateUnitMoveTypes (MOV-020 R1 coast polls)
	static void FlushCoastPolls();
	/// SupComRouteFollow: the route searches and order ends asked for in the move update, made serially (FlushCoastPolls)
	static void FlushRouteOps();
	static void FlushCoverAsks();   // the crowds looked at again by units that wait beyond them (CoverCrossHold)
	void PostLoad() override;
	/// MOV-PAR M-14: the distance (elmos) the unit needs to stop from its current speed
	float BrakingDistance() const { return StoppingDistance(math::fabs(scSpeed)); }
private:
	void RouteDefer(int op, const char* why = nullptr);
	void RouteFollowAsk();
	static bool routeFlushing;
	static std::vector<int> routeOps;
	static std::vector<int> coastPolls;
	static KT1::Core::Move::StepAsks coverAsks;
	static std::vector<int> arrivePolls; // MOV-020-A: arrivals found after the move, reported after the loop
	/// the waypoint, or the nearest point where the footprint fits; round a corner, a point to go to first
	float3 FitWaypoint(const float3& wp) const;
	float3 NearestFit(const float3& wp) const;
	/// a point near the unit from which the footprint fits on to fit, or fit
	float3 WayInTo(const float3& fit, bool structures) const;
	float3 RoundCorner(const float3& fit, bool structures) const;
	float3 PressedWaypoint(const float3& wp, bool structures) const;
	/// SupComPathSmooth: the farthest point of the path reached in a straight line over open ground, or cwp
	float3 SmoothedWaypoint(const float3& cwp, const float3& opos);
	/// whether SetWaypointDir steers at smoothTarget (SmoothedWaypoint)
	bool SteersAhead() const;
	/// open ground all along, with room elmos on each side of the footprint
	bool LineOpen(const float3& a, const float3& b, float room) const;
	/// the squares along the line hold the unit, as the original walks them
	bool CellsOpen(const float3& a, const float3& b) const;
	/// whether the line to p runs into a standing unit near by, once the path was planned round one
	bool LineHeld(const float3& opos, const float3& p) const override;
	bool StraightAtGoal(const float3& opos) const;
	/// whether the footprint fits all along the straight line from a to b; ground false: the structures alone
	bool LineFits(const float3& a, const float3& b, bool structures = false, bool ground = true) const;
	bool DirectLineClear();
	void SetWaypointDir(const float3& cwp, const float3& opos) override;
	void UpdateTurnRate();

	/// PTH-002 R3 (mover side): an idle allied unit in contact in front for a few frames is asked to make way
	void CheckYield();
	/// SupComYieldReturn (serial update): an idle unit that made way goes back to its place once the mover has settled
	void UpdateYieldReturn();
	bool YieldSpotFree(const float3& p) const;
	/// PTH-002 R3 (idle side): move to the nearest free spot off the mover's route; false if there is none
	bool MakeWay(const CSupComGroundMoveType* mover);
	/// whether an idle unit of this move type may be asked to make way
	bool CanYield() const;
	bool HoldsAgainstPush() const override;
	bool DrivesClosedIn() const override { return closedInStep && progressState == Active; }
	int RestSince() const override { return scRestSince; }
	bool BeingPushed() const override { return scPushStep >= 0; }
	int KT1FormationGroup() const override { return priorityGroup; }
	bool PlainMoveTo(const float3& g) const; // MO3b: the front order is a move, attack-move or patrol to about this point
	float CoverReach() const;
	void GrowCoverReach();
	bool AtCoveredGoal() const; // KT1: near a goal that parked units cover
	bool AtFullGoal() const override;
	bool GoalCrowdIsObstacle() const override;
	/// 03-023: one unit's priority facts (mt supplies the cached role, footprint and live formation, if it is one)
	KT1::Core::Move::PriorityFacts PriorityFactsOf(const CUnit* u, const CSupComGroundMoveType* mt) const;
	/// 03-023: recompute the cached role from the def (a load constructs through the null-owner bind, not this one's ctor body)
	void RefreshPriorityRole();
	KT1::Core::Move::HeadOn HeadOnPartOf(const KT1::Core::Move::PriorityFacts& own, const CUnit* u, const CSupComGroundMoveType* mt) const;   ///< MO3
	bool ArrivingFrom(const float3& pos) const;
	bool Arriving() const;   ///< within 4 footprints of its goal
	float3 TrafficAim(const float3& aim, const float3& opos) const;   ///< PTH-002-E traffic rules (side by side, head-on)
	float HalfSize() const { return 0.5f * std::max(footprintX, footprintZ); }
	float3 GiantAim(const float3& target, const float3& opos);   ///< a giant skirts the large buildings on its way
	bool CrowdDetour(const float3& opos, float3& aim);   ///< PTH-008 v4 R3, R4c: round a crowd of standing units on the way

	/// a step rounded to the float grid around position p
	void KeepOffStructures(float3& step, bool pushed = false) const;   // KT1 hook: playtest bug 32
	static float GridStep(float p, float d);

	void StartDive(bool submerge);
	float CurrentDepth() const;
	/// 03-121: the factor on the top speed from Down until Top (the def's supcom_sub_speed_mult), else 1
	float SubSpeedFactor() const;

public:
	/// SupComRouteFollow (PTH-007 v2, PTH-002 v7 R9-R13; SupComRouteFollow.cpp): no timed re-planning or idle failure
	void SlowUpdate() override;
	static bool RouteFollowOn();
	/// SupComRouteFollow: the blocked-order counters (synced Lua reads them: cases PTH-002-K..R, PTH-007-E..I)
	int GetRouteWaits() const { return rfWaits; }
	int GetRouteRounds() const { return rfRounds; }
	int GetRouteRequests() const { return rfRequests; }
	int GetRouteAimIndex() const { return rfAimIdx; }
	int GetRouteNextIndex() const { return rfNext; }
	int GetRoutePoints() const { return int(rfPts.size()); }
	int GetRouteWaitUntil() const { return rfWaitUntil; }
	const float3& GetRouteAim() const { return rfAim; }
	/// SupComRouteFollow test hook: the next n route searches of this unit return what the script says (0 empty, k > 0: a
	/// straight route of k points towards the goal, -k: k points that do not reach the old route; kept until cleared)
	void ScriptRouteResults(const std::vector<int>& results) { rfScript = results; rfScriptPos = 0; }
private:
	void RouteFollowUpdate();
	void RouteReset();
	void RouteLoad(unsigned int id);
	bool RouteChooseAim(bool stuck);
	void RouteRequest(bool fresh);
	void RouteAdopt(unsigned int id, const std::vector<float3>& pts);
	void RouteEnd(const char* why);
	bool RouteLineClear(const float3& a, const float3& b) const;
	bool RouteCellOccupied(const float3& p) const;
	unsigned int RouteSearch(std::vector<float3>& pts);

private:
	// per-unit values, engine units (elmos, frames, heading units)
	float baseTurnRate = 0.0f;   ///< turn rate limit at low speed (heading units per frame)
	float turnAccelFactor = 0.333f; ///< turn acceleration per unit of turn rate (the base class's ratio)
	float turnRadius = 0.0f;     ///< elmos; 0 means none
	float wpDip = 0.0f;          ///< MOV-020 R3: speed fraction of the top speed on moving on to a new point (0: none)
	int wpDipFrames = 0;         ///< frames the dip lasts
	int wpDipUntil = -1;         ///< frame the current dip ends
	int wpArriveFrame = -1;      ///< M27P: frame of the last arrival at a point with another queued
	float3 dbgEndPos;            ///< diagnosis: the position at the end of the last update (not saved)
	bool wpFromCoast = false;    ///< the current order followed a coast (its dip already taken)
	bool wpCoast = false;        ///< MOV-020: a soft stop between queued points: coast at the dip speed until the next order
	float reorderDip = 0.0f;     ///< MOV-020 R7: speed fraction on a replacing order while driving (0: none)
	int reorderDipFrames = 0;
	float dipCap = 0.0f;         ///< the fraction of the top speed the current dip holds
	bool wpAdvance = false;      ///< MOV-020 R3: the current StartMoving moved on from a reached point (only then the dip)
	bool wpThrough = false;      ///< MOV-020 R4: moving through a point after a dip: forwards only until the goal is ahead
	float inPlaceRate = 0.0f;    ///< heading units per frame while stopped or nearly stopped; 0 means none
	float settleRate = 1.0f;     ///< per frame
	float stopSpeed = 0.0f;      ///< elmos per frame
	float blockedRestart = 0.0f; ///< fraction of the top speed
	int restartDelay = 0;        ///< customParams supcom_blocked_restart_delay (s), in frames: dead time after a blocked step
	bool blockedSinceMove = false;
	int deadUntil = -1;
	float3 deadGoal;
	float reverseDist = 0.0f;    ///< SupComTurnGo: elmos; 0 = the engine's own reverse choice
	float turnGoCos = 2.0f;      ///< SupComTurnGo: cosine of the move-off angle; above 1 = off
	float uprightSink = 0.0f;
	float3 scLogTarget; ///< diagnosis only (SupComYieldLog): the last steering target logged
	int coverOpenLog = 0; ///< diagnosis only (SupComCoverLog): the open lanes of the last classification
	// SupComPathSmooth: the path's points (read again with each choice), the target and when it is re-checked
	std::vector<float3> smoothPts;
	// SupComCrowdArrive: frames this order's early arrival was held back (not saved: a load restarts it)
	int crowdFrames = 0;
	// PTH-008 v4 (ClassifyCoveredGoal): 0 the goal is not covered by standing units, 1 covered with an open lane through it (R4),
	// 2 covered with none (R4b, R4c: the move ends at first contact with the crowd); saved
	int coveredGoal = 0;
	bool coverTaken = false;     // MO2a: someone stood on the goal of this move: only its own cell ends it, also once the goal is free; saved
	bool coverPresses = false;   // PTH-009-E: someone stands on the goal's own place: contact alone does not end the move; saved
	// PTH-008 v4 R3, R4c (CrowdDetour): the goal a detour round a crowd belongs to, its side (1 right, -1 left of the way, 0 none),
	// its near and far corner points, the way's direction when it was chosen, the stage (0 to the near corner, 1 to the far one)
	// and the frame of the next look for a crowd; saved
	// PTH-008 v4 R4 (ClassifyCoveredGoal, CoverCrossHold): the order's goal the crossing belongs to, the stop beyond the crowd on
	// the open lane, whether the move goes there, and whether it stands there holding the order; saved
	float3 coverFor;
	float3 coverCross;
	bool coverCrossOk = false;
	// PTH-008 v5 R4e: the goal inside a crowd is clear and has a way in: the radius of the circle round that crowd (0: not so),
	// the points of the way (empty: none under way) and the one steered for; saved
	float coverRound = 0.0f;
	std::vector<float3> coverRoute;
	int coverRouteAt = 0;
	bool coverHolding = false;
	long long coverStopTag = -1;  // L20192: the tag of the command the R4b stop ended
	bool coverStopped = false;  // L20192: the R4b stop ended the move to coverFor (the command finishes on it, no re-send)
	float coverReach = 0.0f;      // MO3b: how near its goal a unit counts as at the crowd there, if further out than COVER_CONTACT_REACH
	int coverRecheckFrame = -1;   // L20180: the last frame a goal not covered at the order was looked at again
	float3 scDetourGoal;
	int scDetourSide = 0;
	float3 scDetourNear;
	float3 scDetourFar;
	float3 scDetourDir;
	float3 scDetourAim;          // what the way round was judged against: the goal, or the route point before a bend
	int scDetourStage = 0;
	int scDetourCheckFrame = 0;
	int scDetourPastFrame = 0;   // until this frame, path waypoints left behind by a detour are skipped
	KT1::Core::Move::GiantWay::Track giantTrack;   ///< GiantAim: the line it looks along and where it steers
	float holdBestDist = -1.0f;      ///< HoldLastLeg: the closest the unit came to holdGoal (elmos; <0: not holding)
	float holdBestAlign = 1.0f;      ///< HoldLastLeg: the best it faced holdGoal since then (HeldLegAlign)
	int holdBestFrame = 0;           ///< HoldLastLeg: the frame of that closest approach
	float3 holdGoal;                 ///< HoldLastLeg: the goal being held
	float reverseAngle = 0.0f;       ///< customParams supcom_reverse_angle (degrees; 0 = off): MOV-005 R5 with supcom_reverse_dist
	bool backShut = false;           ///< no room behind for the swing: no backing until the way is no longer behind
	bool backTurn = false;           ///< MOV-005 R5 second branch: backing up while the front turns towards the goal
	/// MOV-PAR M-4, customParams supcom_backup_distance (elmos; default 2.9 x the footprint depth): a goal behind within this is
	/// reached backing straight; beyond it the unit backs while its front swings towards the goal (a three-point turn)
	float backUpDist = 0.0f;
	bool turnsWide = false;          ///< MO5: more turn radius than turn rate (the naval giants): astern at any speed, slower in turns
	/// MOV-PAR M-11, customParams supcom_max_steer_force (map units per second squared; default the def's acceleration): each frame
	/// the sideways part of the last step shrinks by at most this (elmos per frame per frame here), so the unit slides in turns
	float steerForce = 0.0f;
	bool closedInStep = false; ///< it drives out from between standing units all round it (Core::Move::ClosedIn), until it is off them
	bool linedUp = false;   ///< the last step went sideways onto the line of a gap (CarriesSide)
	/// MOV-PAR M-11, customParams supcom_turn_facing_rate (deg/s, hover units; 0 off): the body yaws at this rate (heading units
	/// per frame here) while the path direction (travelHeading) turns at the def's turn rate
	float facingRate = 0.0f;
	int travelHeading = 0;           ///< MOV-PAR M-11: the path direction of a unit with a facing rate (heading units)
	float goalRadiusParam = -1.0f;  ///< customParams supcom_goal_radius (elmos; <0: stock): a plain move order's arrival radius
	// SupComGapQueue (not saved: a load restarts the queue): the gap's key (its square), point and axis; the frame the
	// unit joined its queue; the gap passed on this order; the nearest it came and when; the room behind the unit ahead
	int gqKey = -1;
	int gqDoneKey = -1;
	int gqFrame = -1;
	int gqBestFrame = 0;
	float gqBest = 0.0f;
	float gqRoom = 0.0f;
	float3 gqPos;
	float3 gqDir;
	float gqWidth = 0.0f;        ///< a gap between structures: the room each queued unit takes along it; 0 for a gap in the terrain
	float gqDepth = 0.0f;        ///< a gap between structures: half its length along gqDir
	bool gqAhead = false;        ///< a unit ahead in the queue: gqRoom applies
	bool gqHeld = false;         ///< braking or at rest for the queue (set in the parallel update)
	bool gqPlugged = false;      ///< an idle unit of the own ally team stands in the gap
	bool gqOpposed = false;      ///< a gap in the terrain: a mover the other way is on its way through it (PTH-002-B)
	bool gqAside = false;        ///< waits for the other side beside the lane, at gqStand (PTH-002-B)
	float3 gqStand;
	bool laneOn = false;         ///< meets another group in a corridor: keeps to the line through lanePt along laneDir (PTH-002-E)
	float3 lanePt;
	float3 laneDir;
	// PTH-002 v8 R9, two movers crossing: the unit this one gives way to (-1: none) and the speed it is held to (<0: none)
	int crossYieldTo = -1;
	float crossCap = -1.0f;
	int headOnTo = -1;           ///< MO3: the nearest unit that comes the other way and that this one steps aside for, seen from far off (-1: none)
	int standerPlanned = -1;     ///< MO2a: the standing unit last planned round on the way, and when
	int standerPlannedFrame = 0;
	unsigned int smoothPathID = 0;
	int smoothFrame = -1;
	float3 smoothTarget;
	float3 smoothNext;           ///< the path point after it (y -1: it is the last)
	float3 smoothGoal;           ///< the goal it was chosen for
	float smoothReach = 0.0f;    ///< how far it was when chosen (0: none in reach, the engine's waypoint)
	float footprintX = 0.0f;     ///< elmos, along the unit's right axis
	float footprintZ = 0.0f;     ///< elmos, along the unit's forward axis
	bool sinkLower = false;
	float hoverHeight = 0.0f;    ///< elmos above the corner references (hover units, MOV-010)
	float waterSpeedFactor = 1.0f; ///< top speed multiplier on the sea floor or on water (MOV-009 R7)
	float floorClearance = 0.0f; ///< elmos a submarine stays above the floor (MOV-011 R7)
	float seabedSwitchDepth = 0.0f; ///< elmos of water under the unit at which Land becomes Seabed (MOV-009 R8; 0 = water line)
	bool onSeabed = false;       ///< the Seabed layer, with seabedSwitchDepth > 0 (kept between frames for the hysteresis)

	// state
	float scSpeed = 0.0f;        ///< instantaneous speed along the motion direction (elmos per frame, >= 0)
	int scPhase = PHASE_REST;
	int scDir = 1;               ///< +1 forwards, -1 backwards
	bool scBraking = false;      ///< braking committed for the current order
	bool scStopNow = false;      ///< stop order: brake at once
	bool scRestart = false;      ///< the last step was blocked
	bool onTerrain = false;      ///< the last snap set it on the land itself: no water, hover height or raised platform (GroundStance)
	int onDeck = -1;             ///< the last snap found a raised platform of this unit under it
	float contactLift = 0.0f;    ///< elmos above the surface under the centre, set by AdjustPosToWaterLine
	int scBlockedFrames = 0;     ///< consecutive frames with the wanted step refused
	int scStructFrames = 0;      ///< consecutive frames with the wanted step refused by a structure (Q100)
	int scHandoverFrames = 0;    ///< frames left of the engine's own ground movement after such a block
	float3 scBlockPos;           ///< where the last step was refused (SupComBlockMemory)
	float3 roomPos;         // KT1 hook: playtest bug 32, Core/Move/StructureRoom.h RoomWait
	int roomSince = -1, roomSeen = -1;
	bool roomOff = false;
	float3 wallPos;         // KT1 hook: arty-stands-in-base, the same count for a long chassis at a wall
	int wallSince = -1, wallSeen = -1;
	bool wallOff = false;
	float3 scPushBack;           ///< the push of the last blocked step (MOV-021 R1) or of an overlap, a step's speed that dies away as the original's (PushCap.h)
	int scRestSince = 0x7fffffff; ///< the step it became idle (HoldsAgainstPush), Core::Move::NOT_RESTED while it is not
	int scPushStep = -1;         ///< steps since that blocked step, an overlap's being the last of the tick; -1: not pushed
	bool scPushOverlap = false;  ///< M21P: pushed by another unit, not back from an obstacle
	float3 scPushNext;           ///< M21P: the overlap push for the end of this tick (overlapPush[1])
	float scPushNextKeep = 1.0f;
	void TakeOverlapPush();      ///< M21P: after the collision pass
	void PushTickEnd();          ///< after a step of the push: at the end of a tick, a slow one is over
	float3 scSlideGoal;          ///< the goal the slide side below belongs to (pathing fix 15)
	int scSlideSide = 0;         ///< side of the last slide round a standing unit for that goal: 1, -1, or 0 for none yet
	float3 scSlideAt;            ///< the standing unit last touched, for ForgetSlideSide
	float scSlideHalf = 0.0f;    ///< half its footprint; 0: none yet
	float scPushLen = 0.0f;      ///< length of last frame's collision push, after the cap (MOV-021 R4 pushed state)
	float3 scHandoverFrom;       ///< where that handover began
	int scYieldFrames = 0;       ///< consecutive frames in contact with the same idle unit in front
	int scYieldUnit = -1;        ///< that unit's id
	bool scYielding = false;     ///< moving out of the way (no order of its own)
	// SupComYieldReturn (PTH-002 R3a, pending): where an idle unit stood before it first made way, the unit it made way for, and the return
	float3 yieldHome;
	int yieldMover = -1;         ///< the last mover this unit made way for (-1: none, no home)
	int yieldSettleFrames = 0;   ///< frames the mover has been settled
	bool yieldReturning = false; ///< driving back to its place
	bool yieldInternal = false;  ///< a start from the yield code (not a new order)
	bool headingFree = false;    ///< hover unit following its route without turning (MOV-005 R7, set from Lua)
	KT1::Core::Recoil::Tilt recoilTilt;   ///< recoil hull wobble (03-068; saved, stepped only on the water, SnapToLayer, and once on entering it: 03-089)

	// 03-023 priority: the role (frm_role, else armed front / unarmed support, as KT1Formations::Start) and the live
	// formation facts fed by KT1Formations::Lags every lag period (the role is derived again after a load; the facts are saved)
	std::uint8_t priorityRole = static_cast<std::uint8_t>(KT1::Core::Move::Role::Other);
	int priorityGroup = 0;
	int priorityLead = 0;
	int priorityOrder = 0;
	float priorityDistance = 0.0f;
	KT1::Core::Move::HoverLean::State hoverLean;   ///< hover lean + wobble (03-064; saved, stepped in AdjustCornersToWaterLine, hover only)
	float hoverLeanSlope = 0.0f;         ///< supcom_banking_slope; 0 = no lean (03-064, saved)
	float hoverLeanWobbleFactor = 0.0f;  ///< supcom_wobble_factor; 0 = wobble target stays 0 (03-064, saved)
	float hoverLeanWobbleSpeed = 0.0f;   ///< supcom_wobble_speed; 0 = wobble velocity stays 0 (03-064, saved)
	float hoverLeanMaxAccel = 0.0f;      ///< the def's maxAcc; <= 0 = no lean (03-064, saved)

	// SupComRouteFollow state (saved)
	std::vector<float3> rfPts;   ///< the route being followed (start to end)
	std::vector<int> rfScript;   ///< test hook: scripted search results (not saved: tests only)
	float3 rfAim;                ///< the aim point
	float3 rfStillPos;           ///< where the unit was when its position last changed
	float3 rfShortFor;           ///< R6/R10: the old route's next point a short route was followed for
	unsigned int rfPathID = 0;   ///< the engine path the points were read from
	int rfScriptPos = 0;
	int rfNext = 0;              ///< index of the next route point (not passed)
	int rfAimIdx = -1;           ///< index of the aim point (-1: none chosen)
	float rfAimDist = 0.0f;      ///< distance to the aim point when it was chosen
	int rfRecheckFrame = 0;      ///< next periodic line test
	int rfStillFrame = 0;        ///< frame of the last change of position
	int rfEngineWait = -1;       ///< the order's first route is the engine's queued search: wait for its points until this frame (-1: none)
	int rfWaitUntil = -1;        ///< R5/R9: a pending search after a wait (-1: none)
	int rfWaits = 0;             ///< R5/R9: waits used in this round
	int rfRounds = 0;            ///< R5/R9: rounds used in this order
	int rfRequests = 0;          ///< searches made in this order (cases read it)
	bool rfActive = false;       ///< the follower holds this order
	bool rfFresh = false;        ///< R2: a new route: aim at its next point
	bool rfShortSeen = false;    ///< R6/R10: one short route followed for rfShortFor
	bool rfLastWaited = false;   ///< R4: the wait before a search at an occupied last point was taken
	bool rfWaitShort = false;    ///< R6/R10: the pending wait came from a short route at a point not free

	// stay-in-water toggle (03-120): while stayInWater the water-only move def (supcom_water_movedef) drives in
	// place of the primary amphibious one; capable only when both custom params are set, the water def resolves
	// and its footprint matches the primary's; on at completion for human-controlled hulls in water
	bool stayInWater = false;
	bool stayInWaterCapable = false;
	MoveDef* amphibMoveDef = nullptr;   ///< the primary (amphibious) move def
	MoveDef* waterMoveDef = nullptr;    ///< the water-only move def

	// submarine (MOV-011): depth below the water surface, moving between depthFrom and depthTo along a smooth curve
	bool submarine = false;
	bool subOrdered = false;     ///< the last dive order: true = submerged, false = surfaced
	float diveDepth = 0.0f;      ///< elmos below the surface when submerged
	float subSpeedMult = 1.0f;   ///< 03-121: top-speed fraction from Down until Top (supcom_sub_speed_mult)
	// 03-070, 03-075: timed layer transition (saved)
	int layerTransFrames = 0;      ///< supcom_layer_transition_time in frames; 0 = snap
	float layerChangeOffset = 0.0f;///< supcom_layer_change_offset: the flip point's shift from the water surface (elmos)
	int layerTransWet = -1;        ///< the last layer (1 wet, 0 dry, -1 not yet seen)
	int layerTransStart = -1;      ///< frame the running transition started (-1 = none)
	float layerTransFromY = 0.0f;  ///< height when it started
	float3 layerTransFromUp = UpVector; ///< up vector when it started
	float liftDepth = -1.0f;     ///< recheck 03-119 #1: dive depth carried after a shallow-floor lift (elmos; < 0 = none)
	float diveFrames = 0.0f;     ///< frames for a full dive or surfacing
	float depthFrom = 0.0f;
	unsigned int subCatSurface = 0, subCatUnder = 0; ///< KT1 N1: category bits (looked up once, not saved)
	bool subCatInit = false;
	int partFrom = 0;            ///< the frame from which others take it for dived or up as ordered (SubDive::DownFor)
	bool diveFromSub = false;    ///< the transition left from the Sub layer (kept across a reversal)
	float depthTo = 0.0f;
	float depthFrames = 0.0f;    ///< frames for the current transition
	int depthStartFrame = 0;

	// direct steering cache
	float3 directGoal;
	int directCheckFrame = 0;
	bool directClear = false;

	// formation follower (FRM-006)
	void StartFollowing(const float3& goal, float radius);
	float3 SteerGoal() const { return (FollowingLeader()? followAim: static_cast<float3>(goalPos)); }

	bool followOn = false;       ///< the current move started as a follower's
	bool followFinal = false;    ///< to its own final slot instead of the moving place
	bool followOwn = false;      ///< a start of its own path is running (never set between calls, not saved)
	float3 followAim;            ///< the place, moved by the formation rule
};
