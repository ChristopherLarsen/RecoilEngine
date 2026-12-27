/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#pragma once

#include "HoverAirMoveType.h"
#include "Sim/Misc/GlobalConstants.h"

struct UnitDef;

/**
 * @brief Aircraft movement with continuous-time rules.
 *
 * Selected per unit with the unit-definition custom parameter `supcom_air = "1"`, for winged and hovering
 * aircraft alike (`supcom_air_winged`). The landed state, take-off triggers, collisions and command hooks are
 * the base class's; this class replaces the flight itself:
 *
 *  - hovering aircraft close in on their top speed exponentially (`supcom_air_speed_response`, per second) and
 *    brake towards a goal the same way, never above the top speed;
 *  - winged aircraft fly forwards all the time, their speed rising monotonically to the top speed and reaching
 *    90 % of it `supcom_air_rise_90` seconds after take-off; they circle an idle goal;
 *  - the height moves towards the higher of the terrain and the water surface plus the cruise height
 *    (`cruiseAltitude`), never below that reference. A winged takeoff rises to a peak rate and tapers off.
 *    Other changes are capped at `supcom_air_climb_rate` (elmos per second);
 *  - an aircraft set crashing falls ballistically (`supcom_air_fall_gravity`, elmos per second squared) with the
 *    horizontal velocity it had, tumbling at `supcom_air_tumble_rate` (degrees per second), and is destroyed
 *    when it reaches the ground;
 *  - an idle aircraft that may land waits `supcom_air_idle_land_delay` seconds; once within
 *    `supcom_air_start_turn_distance` of its idle point it lands there if it can, else at the nearest free spot around it that
 *    no other aircraft is lowering onto (DS-000210); with none it waits the delay again and retries (never into water it
 *    cannot float on). It lowers at `supcom_air_land_descent` (MOV-PAR M-1;
 *    0: exponentially at `supcom_air_land_decay`, optionally holding `supcom_air_land_hold_height` for
 *    `supcom_air_land_hold_time` seconds), a winged aircraft slowing onto the point as it lowers, and lands under
 *    0.1 map units above the ground. Winged aircraft make no passes while idle (MOV-PAR M-1);
 *  - attacking, a winged aircraft re-aims at its target's current position every frame and makes passes: it
 *    overshoots, runs out to `supcom_air_pass_overflight` (elmos; else `supcom_air_pass_swing`) and turns back; it banks with its turn rate, up to
 *    `supcom_air_max_bank` degrees (presentation);
 *  - attacking, an aircraft flies at the target's cruise height against an aircraft (never below about half its own);
 *    against a ground target it dips to `supcom_air_attack_height` (elmos; absent: the cruise height) only in the
 *    aligned combat state (MOV-013 v4); a scripted elevation (Unit:SetElevation) moves the cruise lane only;
 *  - attacking, a winged aircraft inbound to its aim point lowers by `supcom_air_attack_dip` (elmos) below the cruise
 *    height over the last 1.5 s of flight before it (bomb runs);
 *  - a hovering aircraft taking off from the ground climbs to the cruise height raised by `supcom_air_takeoff_overshoot`
 *    (a fraction of it) and then settles back to the cruise height;
 *  - a transport under a load or unload order lowers at no more than `supcom_air_transport_descent` (elmos per
 *    second) and loads and unloads holding `supcom_air_load_height` (elmos) above the ground (TransportHeight);
 *  - an idle transport whose game sets `supcomTransportHoverHeight` (elmos; the Carry rule does this while it loads or
 *    carries cargo) holds that height instead of touching down, and lowers on once the game clears it.
 *
 * Speeds and heights are integrated exactly over each simulation frame.
 */
class CSupComAirMoveType : public CHoverAirMoveType
{
	CR_DECLARE_DERIVED(CSupComAirMoveType)

public:
	CSupComAirMoveType(CUnit* owner);
	~CSupComAirMoveType() override;

	static bool IsWantedBy(const UnitDef* ud);
	// MOV-016 R10/R11: flying units cross aircraft and ground objects. A parked hull still blocks touchdown.
	static bool AirPassThrough(const CUnit* owner, const CUnit* other);

	bool Update() override;
	void StartMoving(float3 pos, float goalRadius) override;
	void StartMoving(float3 pos, float goalRadius, float speed) override { StartMoving(pos, goalRadius); }
	void StopMoving(bool callScript = false, bool hardStop = false, bool cancelRaw = false) override;
	void KeepPointingTo(float3 pos, float distance, bool aggressive) override;
	// RECHECK 04-008 #2: arrival tolerance, PARITY: CAiSteeringImpl ai_SteeringAirTolerance 4.0 elmos (Hover's 64 elmos stopped far short)
	float GetGoalRadius(float s = 0.0f) const override { return 4.0f; }
	// KT1-WRAP-1414 (L20208 air): through a queued travel point, reached within a second of top speed (PARITY: AtTarget)
	bool IsAtGoal() const override;
	bool HoversInPlace() const override;

	/// formation follower (FRM-006): steers to a place the formation rule moves; the goal stays its own final slot
	bool FollowingLeader() const { return followOn && !followFinal && progressState == Active; }
	bool StartedAsFollower() const { return followOn && progressState == Active; }
	/// `aim` is on the map (the formation rule clamps it)
	void SetFollowAim(const float3& aim) { followAim = aim * XZVector; followFinal = false; }
	void FollowToSlot() { followFinal = true; }

	/// Lua (Spring.MoveCtrl.SetGunshipMoveTypeData): supcomRise90 (winged: seconds to 90 % of the top speed),
	/// supcomSpeedResponse (hovering: speed response per second) and supcomClimbRate (elmos per second), so the game
	/// can change them at run time (SPC-012 R10: an empty aircraft accelerates and climbs slower); every other key
	/// goes to the base class
	bool SetMemberValue(unsigned int memberHash, void* memberValue) override;
	float GetRise90() const;
	float GetClimbRate() const { return climbRate * GAME_SPEED; }
	float GetSpeedResponse() const { return speedResponse * GAME_SPEED; }
	/// Lua supcomLuaAttackGoal (default false): while attacking a unit, keep the goal the command AI or Lua gives
	/// (a Lua orbit, CMB-019 R2) instead of steering at the target itself
	bool GetLuaAttackGoal() const { return luaAttackGoal; }
	/// the combat state, by name (MOV-016 R4, R4b; for tests and traces)
	const char* GetCombatStateName() const;
	/// customParams supcom_air_combat_turn_rate, Lua supcomCombatTurnRate (degrees per second; 0: none): the turn rate
	/// while the aircraft has an attack target (MOV-016 v5 R3), in place of the unit def's
	float GetCombatTurnRate() const { return combatTurnRate * GAME_SPEED * 360.0f / SPRING_CIRCLE_DIVS; }

	/// the height a transport loads and unloads at over pos: the reference plus the load height, or the
	/// command AI's own height when no load height is set
	float TransportHeight(const float3& pos, float engineHeight) const;
	/// DS-000124: launched from a carrier's deck: airborne at once, at its top speed along its heading
	void LaunchAt();
	/// after StartMoving with no order in the queue: the goal stands until the next one, a stop or an order (RR-12)
	void KeepRuleGoal() { ruleGoal = true; }
	/// true when a load height is set: the transport docks only once it holds that height
	bool HoldsLoadHeight() const { return (loadHeight > 0.0f); }
	/// MOV-014: a falling wreck struck a shield surface: reflect the fall velocity about the surface outward
	/// normal, keeping the retain share of it, and set the wreck on the surface point; the fall continues there
	void BounceFall(const float3& surfacePos, const float3& normal, float retain);

	/// where this carrier's bombs are meant to land: ahead of a unit by bombLead seconds; without that, the given place
	static float3 BombAim(const CUnit* carrier, const CUnit* target, const float3& aimPos);

private:
	enum IdleStage {
		IDLE_NONE    = 0, // under an order
		IDLE_WAIT    = 1, // arrived, waiting for the landing delay
		IDLE_LOWER   = 2, // lowering exponentially
		IDLE_HOLD    = 3, // holding the hold height
		IDLE_LOWER2  = 4, // lowering again after the hold
	};

	/// MOV-PAR M-5, M-6 (parity plan 3): the states of a winged aircraft engaging a target (the original's air combat states)
	enum CombatState {
		ACS_NONE        = 0, // not engaging (beyond the engage distance, or no target): plain steering
		ACS_COMBAT      = 1, // aligned with the target: straight at it at top speed
		ACS_NORMAL_TURN = 2, // tail chase of an aircraft flying the same way: at its distance per second, min speed to top
		ACS_TURN        = 3, // random turn phase at min speed (aligned already within 90 degrees)
		ACS_TURN_B      = 4, // random turn phase at min speed
		ACS_REALIGN     = 5, // random turn phase at top speed
		ACS_BREAK_OFF   = 6, // straight on along the heading at top speed for a random time
		ACS_RETURN      = 7, // outside the map against an aircraft: back towards the map centre
	};

	void UpdateIdle();
	/// DS-000210: the aircraft can land at p and no other aircraft, however far off, is on its way down to it
	bool LandingSpotFree(const float3& p) const;
	/// DS-000210: p, or when it is taken the nearest free spot around it, becomes the spot to land on; false: nowhere
	bool ChooseLandingSpot(const float3& p);
	void UpdateFlight();
	/// MOV-PAR M-5, M-6: steer by the combat states towards tpos (target: the attacked unit, or null for a ground point);
	/// sets the wanted heading and lowers topSpeed; false when the states do not apply (beyond the engage distance)
	bool UpdateCombat(const float3& tpos, const CUnit* target, float& topSpeed);
	float LeastSpeed() const;
	bool StartsGlide(float goalDist);
	void ResetCombat();
	void UpdateFall();
	void UpdateSpin();
	/// height above the ground during the idle lowering (elmos)
	float UpdateIdleHeight();
	float ReferenceHeight(float x, float z) const;
	/// MOV-013 v4: the cruise lane the aircraft flies, a script elevation in place of the def's, plus the per-unit jitter
	float EffectiveCruise() const;
	void ApplyStep(const float3& step);
	void UpdateBank(short oldHeading);
	void SpringHeading();        ///< N49: a hovering aircraft's turn (kTurn above 0)
	void UpdateHoverBank();      ///< 03-065 #2: non-winged velocity-change bank
	const CUnit* AttackTarget() const;
	/// how far the target gets in this many seconds, on the ground plane
	static float3 Lead(const CUnit* target, float seconds);
	/// the lead of this aircraft's attack run on the target
	float3 LeadOf(const CUnit* target) const;
	/// MOV-016 v10: the fighter-bomber bomb pass is on (a fighter-bomber attack on a non-air unit, front order not a move)
	bool BomberActive() const;
	bool InTransportOrder() const;
	bool InAttackOrder() const;
	bool InTravelOrder() const;     ///< the front order travels to a point: no attack, no guard, no break-off leg
	bool InInternalMove() const;

	/// a horizontal step rounded towards zero onto the float grid around position p
	static float GridStepDown(float p, float d);

private:
	// per-unit values, engine units (elmos, frames)
	bool winged = false;
	/// MOV-012 v7: the blueprint's KMove (customParams supcom_air_kmove; default near the original's 1)
	float kMove = 1.05f;
	/// MOV-012 v7: the blueprint's KMoveDamping (customParams supcom_air_kmove_damping; default near the original's 1)
	float kMoveDamping = 1.05f;
	/// N49, customParams supcom_air_kturn (1/s^2; 0: the def's constant turn rate), supcom_air_kturn_damping (1/s) and
	/// supcom_air_circling_turn_mult: the blueprint's KTurn, KTurnDamping and CirclingTurnMult (hovering)
	float kTurn = 0.0f, kTurnDamping = 1.0f, circlingTurnMult = 3.0f;
	/// MOV-012 v7: the def's TARGETCHASER category: the damping factor is exactly 1
	bool targetChaser = false;
	float attackFaceX = -1.0f, attackFaceZ = -1.0f;   ///< supcomAttackFaceX/Z: with luaAttackGoal, the point the nose is kept on (below 0: the way it flies)
	bool luaAttackGoal = false;
	float speedResponse = 0.0f;  ///< per frame (hovering)
	float riseRate = 0.0f;       ///< per frame (winged: ln 10 / rise_90)
	float climbRate = 0.0f;      ///< elmos per frame
	float fallGravity = 0.0f;    ///< elmos per frame squared
	float tumbleRate = 0.0f;     ///< heading units per frame
	/// MOV-014 v4 R5, customParams supcom_air_tumble_accel_max (0: tumbleRate alone): the spin of a killed aircraft
	float tumbleAccelMax = 0.0f; ///< radians per frame squared
	float3 spinRate;             ///< radians per frame about the body's right, up and front axes (falling)
	float3 spinAccel;            ///< drawn once, at death
	float3 lastRight, lastUp, lastFront; ///< the body axes one frame ago (the turning kept at death)
	float combatTurnRate = 0.0f; ///< heading units per frame while attacking; 0 = the unit def's turn rate
	float idleLandDelay = -1.0f; ///< frames; < 0 never lands when idle
	float landDecay = 0.0f;      ///< per frame
	float landHoldHeight = 0.0f; ///< elmos; 0 no hold
	float landHoldFrames = 0.0f;
	float cruiseHeight = 0.0f;   ///< the def's cruise lane, elmos above the reference
	/// MOV-013 v4, Lua Unit:SetElevation: the script's cruise lane in place of the def's; < 0 = none
	float scriptElevation = -1.0f;
	/// MOV-013 v4: the per-unit cruise lane offset of up to about a map unit either way (one synced draw per aircraft)
	float jitterOffset = 0.0f;
	float passSwing = 0.0f;      ///< elmos; 0 = plain steering (winged)
	float maxBank = 0.0f;        ///< radians (winged, presentation)
	float bankFactor = 0.0f;     ///< supcom_air_bank_factor; 0 = level (non-winged, 03-065, saved), maxBank instead (winged)
	float bankSlope = 0.0f;      ///< the displayed lean of a winged aircraft, as a tangent (MOV-016 v12 R3b)
	float3 bankLastSpeed;        ///< last frame's velocity for the bank (03-065, saved)
	bool bankForward = true;     ///< KT1 hook: AirMove (03-065, a_pfwd)
	float transportDescent = 0.0f; ///< elmos per frame; 0 = the climb rate
	float loadHeight = 0.0f;     ///< elmos above the reference while loading and unloading; 0 = the command AI's
	float transportHoverHeight = 0.0f; ///< elmos above the reference the idle lowering holds instead of landing (a loading or loaded transport); 0 = land
	/// customParams supcom_air_early_descent: lower to the load height from a transport order on (during the approach)
	bool earlyDescent = false;
	/// customParams supcom_air_pickup_cmd: a game command id that counts as a transport order (0: none)
	int pickupCmd = 0;
	/// customParams supcom_air_attack_dip (elmos; 0: none): winged, inbound on an attack order, this far below the cruise height
	float attackDip = 0.0f;
	/// MOV-013 v4, customParams supcom_air_attack_height (elmos above the reference; absent or 0: the cruise height):
	/// the height an aligned attack run on a ground target flies at (the original's AttackElevation)
	float attackHeight = 0.0f;
	/// customParams supcom_air_takeoff_overshoot (fraction of the cruise height; 0: none): hovering take-off peak
	float takeoffOvershoot = 0.0f;
	/// customParams supcom_air_pass_overflight (elmos; 0: the pass swing): how far past the aim point a pass runs out
	/// before turning back, where it differs from the break-off distance
	float passRun = 0.0f;
	/// customParams supcom_air_pass_random_mult (>= 1; 1: none, MOV-016 v5 R4): each pass runs out to its distance times a factor
	/// drawn from the synced generator between 1 and this (the occasional wider break-off, in place of mov_air_pass's move leg)
	float passRandomMult = 1.0f;
	float passFactor = 1.0f;     ///< this pass's factor
	/// Lua supcomOrbitRadius (elmos; 0: off): a winged aircraft with no attack target circles its goal at this radius instead of passes
	float orbitRadius = 0.0f;
	/// MOV-PAR M-1, customParams supcom_air_land_descent (elmos per second; default LAND_DESCENT_FLOOR; 0: the exponential
	/// lowering at supcom_air_land_decay): the idle descent wants half the height left per tenth of a second, never slower than
	/// this floor and never faster than the climb rate (or the floor, if that is higher); stored per frame
	float landDescent = 0.0f;
	/// MOV-PAR M-1, customParams supcom_air_start_turn_distance (elmos; default 3 x the footprint depth): an idle aircraft
	/// starts its landing only within this distance of its idle point (a winged one circles back to it until then)
	float startTurnDist = 0.0f;
	short pointHeading = 0;      ///< the way to the last point ordered from further than startTurnDist; near its point the nose turns there
	float glideFrom = 0.0f;      ///< winged: the way to the landing spot when the glide began (elmos)
	/// MOV-PAR M-5, M-6 combat values (customParams; defaults near the original's, by role: fighter = every weapon air-only):
	/// supcom_air_min_speed_share (fighter 0.66, else 1): the speed in the combat turn phases, share of the top speed
	float minSpeedShare = 1.0f;
	/// supcom_air_break_off_trigger (map units; fighter 14.7, else 19.6): in combat, closer than this (3D) breaks off
	float breakOffTrigger = 0.0f;
	/// supcom_air_break_off_distance (map units; fighter 9.8, else 31.4): the break-off flies at least this far straight on
	float breakOffDist = 0.0f;
	/// supcom_air_break_off_random_mult (>= 1; 1.48): the break-off length is drawn between 1 and this times its distance
	float breakOffMult = 1.0f;
	/// supcom_air_engage_distance (map units; 50, WINGED_ENGAGE_DISTANCE): the combat states run only within this distance (on the ground plane) of the target
	float engageDist = 0.0f;
	/// supcom_air_run_range (map units; 0): against the ground the run starts at this distance already when it is the longer one (MO8b)
	float runRange = 0.0f;
	/// supcom_air_break_off_near_new (0/1; fighter 0, else 1): a new target already closer than the break-off distance breaks off first
	bool breakOffNearNew = false;
	/// MOV-016 v10 bomb pass (customParams, set in the constructor): while on, the top speed flies at bomberSpeedShare of it and the
	/// break-off trigger and distance run at bomberTriggerMult and bomberDistMult times their bases, so the passes line up
	float bomberSpeedShare = 1.0f;   ///< supcom_air_bomber_speed_share (0.67; 0.05-1, 1 disables the pass)
	float bomberTriggerMult = 1.0f;  ///< supcom_air_bomber_trigger_mult (2.05)
	float bomberDistMult = 1.0f;     ///< supcom_air_bomber_distance_mult (2.95)
	bool fighterBomber = false;      ///< winged with both an air-only weapon and a ground weapon, and the pass enabled
	/// customParams supcom_air_bomb_lead_s (seconds; 3 on a winged aircraft with a bomb, else 0): the attack run, the release and the
	/// bomb aim this far ahead of a moving target that does not fly; everything else leads its target by one second (MOV-016 R2)
	float bombLead = 0.0f;
	float turnStep = 0.0f;       ///< the turn of the last frame (radians, growing with the heading)

	// state
	int combatState = ACS_NONE;
	int combatUntil = -1;        ///< frame the current timed combat state ends
	int turnFrames = 0;          ///< frames spent in the turn phases since the last break-off
	/// customParams supcom_air_sustained_turn_s, in frames: this long in turn-back modes starts a break-off (MOV-016 R4)
	int sustainedTurn = 0;
	float groundRef = -1.0f;     ///< the ground its height is measured from, on its way to the highest point of its map block (elmos); < 0 not set yet
	float combatHeight = -1.0f;  ///< wanted height while engaging an aircraft (elmos above the reference); < 0 none
	float turnSpeed = 0.0f;      ///< N49: radians per second, growing with the heading
	float turnAccel = 0.0f;      ///< N49: radians per second squared, read every TURN_TICK_S and held between
	float horSpeed = 0.0f;       ///< horizontal speed (elmos per frame)
	int idleStage = IDLE_NONE;
	int idleFrame = 0;           ///< frame the current idle stage started
	bool ruleGoal = false;       ///< goalPos is a rule's, with no order in the queue: flown to while idle (KeepRuleGoal)
	float idleHeight = 0.0f;     ///< height above the ground when the current lowering stage started
	bool landAtSpot = false;     ///< DS-000210: land on landSpot itself, not where the aircraft happens to stop
	float3 landSpot;             ///< the ground kept for this landing (from the start of the lowering, or once landAtSpot)
	bool hoverHold = false;      ///< the lowering was held at transportHoverHeight; it resumes from the held height when that clears
	bool falling = false;
	bool fallLanded = false;     ///< the fall touched the ground: no further movement (recheck 03-026)
	bool takeoffPeak = false;    ///< climbing to the take-off overshoot height
	float takeoffRun = 0.0f;     ///< frames left of the take-off curve (MOV-012 R4); after them, and in the air, the speed grows by KMove
	bool gainsByKMove = false;   ///< its definition states its KMove; without it the take-off's rate holds all the time
	float liftPhase = -1.0f;     ///< MOV-013 v4: winged takeoff reference tick, negative outside lift-off
	bool passOut = false;        ///< past the target, running out before turning back
	bool passLeg = false;           ///< flying an internal (game-inserted) move leg: supcom_air_pass_speed_factor applies, then passTurn
	bool passTurn = false;          ///< turning back after a run-out (supcom_air_pass_speed_factor applies)
	float passSpeedFactor = 1.0f;   ///< customParams supcom_air_pass_speed_factor: speed on the run-out and turn back, fraction of top speed
	float lastAimDist = 0.0f;
	float3 fallVelocity;         ///< elmos per frame

	// formation follower (FRM-006)
	bool followOn = false;       ///< the current move started as a follower's
	bool followFinal = false;    ///< to its own final slot instead of the moving place
	float3 followAim;            ///< the place, moved by the formation rule
};
