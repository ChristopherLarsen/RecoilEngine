/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "Sim/MoveTypes/SupComMoveTimers.h"
#include "Game/KT1/Core/AirAttack/AirAttackState.h" // KT1 hook: AirAttack (MOV-016 v10 bomb pass)
#include "Game/KT1/Core/Move/ElevationControl.h" // KT1 hook: elevation control (MOV-013 v4)
#include "Game/KT1/Core/Move/Arrival.h" // KT1 hook: speed through queued points (03-101)
#include "Game/KT1/Core/Carry/CarryState.h" // KT1 hook: Carry (MOV-015 v5 transport hover)
#include "Game/KT1/Core/AirMove/BankTarget.h" // KT1 hook: AirMove (MOV-016 v12 R3a)
#include "Game/KT1/Core/AirMove/BreakOff.h"
#include "Game/KT1/Core/AirMove/FallTumble.h" // KT1 hook: AirMove (MOV-014 v4 R5)
#include "Game/KT1/Core/AirMove/AirDamping.h" // KT1 hook: AirMove (MOV-012 v7 speed damping)
#include "Game/KT1/Core/AirMove/HoverBank.h" // KT1 hook: AirMove (03-065)
#include "Game/KT1/Core/AirMove/IdleLanding.h" // KT1 hook: AirMove (03-013)
#include "Game/KT1/Core/AirMove/KeepFlying.h" // KT1 hook: AirMove (playtest bug 39, a plane never stands still in the air)
#include "Game/KT1/Core/AirMove/TurnSpring.h" // KT1 hook: AirMove (N49, a hovering aircraft's turn)
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/AirMove/TargetLead.h" // KT1 hook: AirMove (MOV-016 R2, aim ahead of a moving target)
#include "Game/KT1/Core/AirMove/PassThrough.h" // KT1 hook: AirMove (KT1-WRAP-1414 air Patrol)
#include "Game/KT1/Core/AirMove/WingedTakeoff.h" // KT1 hook: AirMove (MOV-013 v4)
#include "Game/KT1/Core/AirMove/WingedApproach.h" // KT1 hook: AirMove (MO3, MO8d: it comes to rest on its point)
#include "Game/KT1/Rules/Formations/FormationsApi.h" // KT1 hook: FRM-006 formation followers
#include "Game/KT1/Rules/Rally/RallyApi.h" // KT1 hook: Rally (a new plane gets clear of its factory)
#include "Game/KT1/Rules/Tiers/KT1Tiers.h" // KT1 hook: Tiers
#include "Game/KT1/Core/AirMove/HeightBlocks.h" // KT1 hook: AirMove (parity row MO8)
#include "SupComAirMoveType.h"
#include "SupComAirRest.h" // supcom
#include "SupComHalfRate.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <vector>

#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Map/SupComHeightBlocks.h" // supcom
#include "Sim/Misc/CategoryHandler.h"
#include "Sim/Weapons/WeaponDef.h"
#include "System/Config/ConfigHandler.h"
#include "System/SupComSimSwitch.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "System/SpringMath.h"

#include "System/Misc/TracyDefs.h"
#include "System/SpringHash.h"

// the per-frame approach rate to the top speed that reaches 90 % of it in rise90 seconds
static float RiseRate(float rise90)
{
	return (math::log(10.0f) / std::max(1.0f / GAME_SPEED, rise90) / GAME_SPEED);
}

// the per-frame approach rate that closes this share of the gap in the original's tick of 0.1 s
static float ShareRate(float share)
{
	return (-math::log(1.0f - share) * 10.0f / GAME_SPEED);
}

CR_BIND_DERIVED(CSupComAirMoveType, CHoverAirMoveType, (nullptr))
CR_REG_METADATA(CSupComAirMoveType, (
	CR_MEMBER(winged),
	CR_MEMBER(kMove),
	CR_MEMBER(kMoveDamping),
	CR_MEMBER(targetChaser),
	CR_MEMBER(speedResponse),
	CR_MEMBER(attackFaceX),
	CR_MEMBER(attackFaceZ),
	CR_MEMBER(luaAttackGoal),
	CR_MEMBER(riseRate),
	CR_MEMBER(climbRate),
	CR_MEMBER(fallGravity),
	CR_MEMBER(tumbleRate),
	CR_MEMBER(combatTurnRate),
	CR_MEMBER(idleLandDelay),
	CR_MEMBER(landDecay),
	CR_MEMBER(landHoldHeight),
	CR_MEMBER(landHoldFrames),
	CR_MEMBER(cruiseHeight),
	CR_MEMBER(scriptElevation),
	CR_MEMBER(jitterOffset),
	CR_MEMBER(passSwing),
	CR_MEMBER(maxBank),
	CR_MEMBER(transportDescent),
	CR_MEMBER(loadHeight),
	CR_MEMBER(transportHoverHeight),
	CR_MEMBER(earlyDescent),
	CR_MEMBER(orbitRadius),
	CR_MEMBER(pickupCmd),
	CR_MEMBER(attackDip),
	CR_MEMBER(attackHeight),
	CR_MEMBER(takeoffOvershoot),
	CR_MEMBER(takeoffPeak),
	CR_MEMBER(liftPhase),
	CR_MEMBER(takeoffRun),
	CR_MEMBER(gainsByKMove),
	CR_MEMBER(passRun),
	CR_MEMBER(passRandomMult),
	CR_MEMBER(landDescent),
	CR_MEMBER(startTurnDist),
	CR_MEMBER(pointHeading),
	CR_MEMBER(glideFrom),
	CR_MEMBER(passFactor),
	CR_MEMBER(minSpeedShare),
	CR_MEMBER(breakOffTrigger),
	CR_MEMBER(breakOffDist),
	CR_MEMBER(breakOffMult),
	CR_MEMBER(engageDist),
	CR_MEMBER(runRange),
	CR_MEMBER(breakOffNearNew),
	CR_MEMBER(bomberSpeedShare),
	CR_MEMBER(bomberTriggerMult),
	CR_MEMBER(bomberDistMult),
	CR_MEMBER(fighterBomber),
	CR_MEMBER(bombLead),
	CR_MEMBER(turnStep),
	CR_MEMBER(kTurn),
	CR_MEMBER(kTurnDamping),
	CR_MEMBER(circlingTurnMult),
	CR_MEMBER(turnSpeed),
	CR_MEMBER(turnAccel),
	CR_MEMBER(combatState),
	CR_MEMBER(combatUntil),
	CR_MEMBER(turnFrames),
	CR_MEMBER(groundRef),
	CR_MEMBER(combatHeight),

	CR_MEMBER(horSpeed),
	CR_MEMBER(idleStage),
	CR_MEMBER(idleFrame),
	CR_MEMBER(ruleGoal),
	CR_MEMBER(idleHeight),
	CR_MEMBER(hoverHold),
	CR_MEMBER(falling),
	CR_MEMBER(fallLanded),
	CR_MEMBER(fallVelocity),
	CR_MEMBER(passOut),
	CR_MEMBER(passLeg),
	CR_MEMBER(passTurn),
	CR_MEMBER(passSpeedFactor),
	CR_MEMBER(lastAimDist),
	// 03-065 #2: appended so the members above keep their saved places
	CR_MEMBER(bankFactor),
	CR_MEMBER(bankLastSpeed),
	CR_MEMBER(bankForward),
	CR_MEMBER(landAtSpot),
	CR_MEMBER(landSpot),
	CR_MEMBER(followOn),
	CR_MEMBER(followFinal),
	CR_MEMBER(followAim),
	CR_MEMBER(bankSlope),
	CR_MEMBER(tumbleAccelMax),
	CR_MEMBER(spinRate),
	CR_MEMBER(spinAccel),
	CR_MEMBER(lastRight),
	CR_MEMBER(lastUp),
	CR_MEMBER(lastFront),
	CR_MEMBER(sustainedTurn),

	CR_PREALLOC(GetPreallocContainer)
))

// an idle aircraft lands once it is lower than this above the ground (0.1 map units)
static constexpr float LAND_HEIGHT = 0.1f * SQUARE_SIZE;
// MOV-PAR M-1 (parity plan 3): the slowest idle descent, elmos per second (about 2.4 map units per second; near the original's floor)
static constexpr float LAND_DESCENT_FLOOR = 2.4f * SQUARE_SIZE;
// MOV-PAR M-1: the idle descent wants this share of the height left per tenth of a second (near the original's half)
static constexpr float LAND_DESCENT_SHARE = 0.49f;
// MOV-PAR M-1: the default start-turn distance, in footprint depths (near the original's 3)
static constexpr float START_TURN_DEPTHS = 2.9f;

// MOV-PAR M-5, M-6 (parity plan 3): the combat states of a winged attacker (values near the original's, never equal)
CONFIG(bool, SupComAirCombat).defaultValue(true).description("supcom: winged aircraft engage by the parity combat states (MOV-PAR M-5, M-6: combat, tail chase, random turn phases, break-off, return to the map) in place of the fixed pass; 0 keeps the passes.");
static bool AirCombatOn() { static const SupComSimSwitch::Switch on{"SupComAirCombat", true}; return on; }
// aligned with the target within about 30 degrees
static constexpr float COMBAT_ALIGN_COS = 0.866f;
// continuous turning this long breaks off (frames; about 9.8 s)
static constexpr float SUSTAINED_TURN_S = 9.8f;
// a random turn phase lasts between these (frames; about 2.95 to 5.9 s)
static constexpr int TURN_PHASE_MIN = int(2.95f * GAME_SPEED);
static constexpr int TURN_PHASE_MAX = int(5.9f * GAME_SPEED);
// back from outside the map until this far inside it (elmos; about 4.9 map units)
static constexpr float RETURN_MARGIN = 4.9f * SQUARE_SIZE;
// the per-unit cruise height offset, up to this either way (elmos; about 0.98 map units)
static constexpr float CRUISE_JITTER = 0.98f * SQUARE_SIZE;
// terrain look-ahead: this many seconds of flight at top speed
static constexpr float LOOK_AHEAD_SECONDS = 5.0f;   // PARITY: CUnitMotion.cpp:4018

// a fighter: every weapon targets aircraft only (the roster's air-only category)
static bool AirOnlyWeapons(const UnitDef* ud)
{
	if (ud->weapons.empty())
		return false;

	for (const UnitDefWeapon& w: ud->weapons) {
		const std::vector<std::string> cats = CCategoryHandler::Instance()->GetCategoryNames(w.onlyTargetCat);

		if (cats.empty())
			return false;

		for (const std::string& c: cats) {
			if (c != "air" && c != "AIR")
				return false;
		}
	}

	return true;
}

// MOV-016 v10: a fighter-bomber carries weapons that between them hit air and the ground. PARITY:03-118 the baked fighter-bomber's
// weapons are "AIR SURFACE", so a weapon counts toward both sides by any of its categories (an all-air weapon was required: never true)
static bool DropsBombs(const UnitDef* ud)
{
	for (const UnitDefWeapon& w: ud->weapons) {
		if (w.def != nullptr && w.def->type == "AircraftBomb")
			return true;
	}

	return false;
}

static bool HasAirAndGroundWeapons(const UnitDef* ud)
{
	bool air = false;
	bool ground = false;

	for (const UnitDefWeapon& w: ud->weapons) {
		if (w.def == nullptr)
			continue;

		for (const std::string& c: CCategoryHandler::Instance()->GetCategoryNames(w.onlyTargetCat)) {
			if (c == "air" || c == "AIR")
				air = true;
			else
				ground = true;
		}
	}

	return (air && ground);
}

static float CustomParam(const UnitDef* ud, const char* key, float def)
{
	const auto it = ud->customParams.find(key);

	if (it == ud->customParams.end() || it->second.empty())
		return def;

	return std::strtof(it->second.c_str(), nullptr);
}


bool CSupComAirMoveType::IsWantedBy(const UnitDef* ud)
{
	const auto it = ud->customParams.find("supcom_air");
	return (it != ud->customParams.end() && it->second == "1");
}

// recheck 03-097: a def without supcom_air_fall_gravity still falls (the original applies one global gravity to every
// crashing unit); a value of 0 no longer leaves a crashing aircraft hanging, unkillable.
// PARITY:G0-MOVE [air] (MOV-014) 4.9 map units/s^2 x REQ OUT-0001 8 elmos per map unit = 39.2 elmos/s^2
static constexpr float FALL_GRAVITY_DEFAULT = 4.9f * 8.0f;

// Every aircraft there is, for the landing spots they hold. Not saved: each registers itself, a loaded one too; its order never matters
static std::vector<const CSupComAirMoveType*> allAircraft;

CSupComAirMoveType::~CSupComAirMoveType()
{
	const auto it = std::find(allAircraft.begin(), allAircraft.end(), this);
	if (it == allAircraft.end())
		return;
	*it = allAircraft.back();
	allAircraft.pop_back();
}

CSupComAirMoveType::CSupComAirMoveType(CUnit* owner): CHoverAirMoveType(owner)
{
	allAircraft.push_back(this);

	// creg
	if (owner == nullptr)
		return;

	const UnitDef* ud = owner->unitDef;

	winged = (CustomParam(ud, "supcom_air_winged", 0.0f) != 0.0f);

	// MOV-012 v7: the blueprint's air damping, and the TARGETCHASER category that bypasses it
	kMove = std::max(0.0f, CustomParam(ud, "supcom_air_kmove", KT1::Core::AirMove::DEFAULT_KMOVE));
	gainsByKMove = winged && CustomParam(ud, "supcom_air_kmove", 0.0f) > 0.0f;
	kMoveDamping = std::max(0.0f, CustomParam(ud, "supcom_air_kmove_damping", KT1::Core::AirMove::DEFAULT_KMOVE_DAMPING));
	// N49: the blueprint's turning spring
	kTurn = winged? 0.0f: std::max(0.0f, CustomParam(ud, "supcom_air_kturn", 0.0f));
	kTurnDamping = std::max(0.0f, CustomParam(ud, "supcom_air_kturn_damping", 1.0f));
	circlingTurnMult = std::max(0.0f, CustomParam(ud, "supcom_air_circling_turn_mult", KT1::Core::AirMove::DEFAULT_CIRCLING_TURN_MULT));
	targetChaser = (ud->category & CCategoryHandler::Instance()->GetCategory("TARGETCHASER")) != 0;

	// per second -> per frame
	speedResponse = std::max(0.0f, CustomParam(ud, "supcom_air_speed_response", 3.0f)) / GAME_SPEED;   // PLACEHOLDER default: 0 never lifts the speed off rest (recheck 03-027)
	riseRate = RiseRate(CustomParam(ud, "supcom_air_rise_90", 1.0f));
	climbRate = std::max(0.0f, CustomParam(ud, "supcom_air_climb_rate", 0.0f)) / GAME_SPEED;
	fallGravity = (CustomParam(ud, "supcom_air_fall_gravity", FALL_GRAVITY_DEFAULT) > 0.0f? CustomParam(ud, "supcom_air_fall_gravity", FALL_GRAVITY_DEFAULT): FALL_GRAVITY_DEFAULT) / (GAME_SPEED * GAME_SPEED);
	tumbleRate = CustomParam(ud, "supcom_air_tumble_rate", 0.0f) / GAME_SPEED * SPRING_CIRCLE_DIVS / 360.0f;
	tumbleAccelMax = std::max(0.0f, CustomParam(ud, "supcom_air_tumble_accel_max", 0.0f)) * math::DEG_TO_RAD / (GAME_SPEED * GAME_SPEED);
	combatTurnRate = std::max(0.0f, CustomParam(ud, "supcom_air_combat_turn_rate", 0.0f)) / GAME_SPEED * SPRING_CIRCLE_DIVS / 360.0f;

	const float delay = CustomParam(ud, "supcom_air_idle_land_delay", -1.0f);
	idleLandDelay = (delay < 0.0f)? -1.0f: (delay * GAME_SPEED);
	landDecay = std::max(0.0f, CustomParam(ud, "supcom_air_land_decay", 0.0f)) / GAME_SPEED;
	landHoldHeight = std::max(0.0f, CustomParam(ud, "supcom_air_land_hold_height", 0.0f));
	landHoldFrames = std::max(0.0f, CustomParam(ud, "supcom_air_land_hold_time", 0.0f)) * GAME_SPEED;
	landDescent = std::max(0.0f, CustomParam(ud, "supcom_air_land_descent", LAND_DESCENT_FLOOR)) / GAME_SPEED;
	pointHeading = wantedHeading;
	startTurnDist = CustomParam(ud, "supcom_air_start_turn_distance", -1.0f);
	if (startTurnDist < 0.0f)
		// the def's footprint depth (footprintz; zsize is in heightmap squares, SPRING_FOOTPRINT_SCALE per footprint unit)
		startTurnDist = START_TURN_DEPTHS * std::max(1.0f, float(ud->zsize) / SPRING_FOOTPRINT_SCALE) * SQUARE_SIZE;

	passSwing = std::max(0.0f, CustomParam(ud, "supcom_air_pass_swing", 0.0f));
	maxBank = std::max(0.0f, CustomParam(ud, "supcom_air_max_bank", 0.0f)) * math::DEG_TO_RAD;
	// 03-065 #2: the non-winged velocity-change bank's scale (0 = flies level, as before)
	bankFactor = std::max(0.0f, CustomParam(ud, "supcom_air_bank_factor", 0.0f));
	if (!winged && bankFactor > 0.0f) {
		const auto desc = ud->customParams.find("pm_desc");
		if (desc != ud->customParams.end()) bankForward = KT1::Core::AirMove::BankForward(desc->second);
	}
	transportDescent = std::max(0.0f, CustomParam(ud, "supcom_air_transport_descent", 0.0f)) / GAME_SPEED;
	loadHeight = std::max(0.0f, CustomParam(ud, "supcom_air_load_height", 0.0f));
	earlyDescent = (CustomParam(ud, "supcom_air_early_descent", 0.0f) != 0.0f);
	pickupCmd = int(CustomParam(ud, "supcom_air_pickup_cmd", 0.0f));
	attackDip = std::max(0.0f, CustomParam(ud, "supcom_air_attack_dip", 0.0f));
	// MOV-013 v4: the aligned ground attack height (customParams supcom_air_attack_height; absent or 0: no dip)
	attackHeight = CustomParam(ud, "supcom_air_attack_height", 0.0f);
	if (attackHeight <= 0.0f)
		attackHeight = ud->wantedHeight;
	passRun = std::max(0.0f, CustomParam(ud, "supcom_air_pass_overflight", 0.0f));
	passRandomMult = std::max(1.0f, CustomParam(ud, "supcom_air_pass_random_mult", 1.0f));
	passSpeedFactor = std::clamp(CustomParam(ud, "supcom_air_pass_speed_factor", 1.0f), 0.05f, 1.0f);
	takeoffOvershoot = std::max(0.0f, CustomParam(ud, "supcom_air_takeoff_overshoot", 0.0f));

	// MOV-PAR M-5, M-6: combat values by role
	const bool fighter = AirOnlyWeapons(ud);
	minSpeedShare = std::clamp(CustomParam(ud, "supcom_air_min_speed_share", fighter? 0.66f: 1.0f), 0.05f, 1.0f);
	breakOffTrigger = KT1::Core::AirMove::ResolveBreakOff(CustomParam(ud, "supcom_air_break_off_trigger", -1.0f), CustomParam(ud, "air_break_off_trigger", -1.0f), fighter? 14.7f: 19.6f, SQUARE_SIZE) * SQUARE_SIZE;   // DS-000034
	breakOffDist = KT1::Core::AirMove::ResolveBreakOff(CustomParam(ud, "supcom_air_break_off_distance", -1.0f), CustomParam(ud, "supcom_air_pass_swing", -1.0f), fighter? 9.8f: 31.4f, SQUARE_SIZE) * SQUARE_SIZE;   // DS-000034
	breakOffMult = std::max(1.0f, CustomParam(ud, "supcom_air_break_off_random_mult", 1.48f));
	sustainedTurn = int(std::max(0.0f, CustomParam(ud, "supcom_air_sustained_turn_s", SUSTAINED_TURN_S)) * GAME_SPEED);
	engageDist = std::max(0.0f, CustomParam(ud, "supcom_air_engage_distance", KT1::Core::AirAttack::WINGED_ENGAGE_DISTANCE)) * SQUARE_SIZE;
	// MO8b: the range of the first weapon that can hit the ground, where it is longer than the engage distance (the original's T3 bombers
	// have a weapon of 64 before the bomb, which ours do not, so it is a value of the def and not read from our weapons)
	runRange = std::max(0.0f, CustomParam(ud, "supcom_air_run_range", 0.0f)) * SQUARE_SIZE;
	breakOffNearNew = (CustomParam(ud, "supcom_air_break_off_near_new", fighter? 0.0f: 1.0f) != 0.0f);

	// MOV-016 v10: the fighter-bomber bomb pass (a share of 1 in the def disables it)
	bomberSpeedShare = std::clamp(CustomParam(ud, "supcom_air_bomber_speed_share", 0.67f), 0.05f, 1.0f);
	bomberTriggerMult = std::max(1.0f, CustomParam(ud, "supcom_air_bomber_trigger_mult", KT1::Core::AirMove::BOMBER_TRIGGER_MULT));
	bomberDistMult = std::max(1.0f, CustomParam(ud, "supcom_air_bomber_distance_mult", KT1::Core::AirMove::BOMBER_DISTANCE_MULT));
	fighterBomber = (winged && HasAirAndGroundWeapons(ud) && bomberSpeedShare < 1.0f);
	bombLead = std::max(0.0f, CustomParam(ud, "supcom_air_bomb_lead_s", (winged && DropsBombs(ud))? KT1::Core::AirMove::BOMB_LEAD_SECONDS: 0.0f));

	// the cruise lane as defined, plus MOV-PAR M-5: a per-unit offset of up to about a map unit either way, one synced
	// draw per aircraft (none for a cruise height too low to take it); MOV-013 v4 keeps the draw apart from the lane so
	// a script elevation can replace the def's
	cruiseHeight = ud->wantedHeight;
	// off unless a def asks for it: the original draws its offset only for a unit already marked as aircraft, which it is not yet (CUnitMotion.cpp:874-876, Unit.cpp:13389; row MO8)
	if (cruiseHeight > 2.0f * CRUISE_JITTER && CustomParam(ud, "supcom_air_cruise_jitter", 0.0f) != 0.0f)
		jitterOffset = (gsRNG.NextFloat() * 2.0f - 1.0f) * CRUISE_JITTER;
	wantedHeight = EffectiveCruise();
	orgWantedHeight = wantedHeight;
}


float CSupComAirMoveType::ReferenceHeight(float x, float z) const
{
	// the higher of the terrain and the water surface (height 0)
	return std::max(CGround::GetHeightReal(x, z), 0.0f);
}

float CSupComAirMoveType::EffectiveCruise() const
{
	// MOV-013 v4: the script lane stands in for the def's, and the per-unit jitter applies either way
	return ((scriptElevation >= 0.0f)? scriptElevation: cruiseHeight) + jitterOffset;
}

float CSupComAirMoveType::GridStepDown(float p, float d)
{
	// the step to the representable position nearest p + d, shortened by one float step if rounding
	// lengthened it, so that a capped speed is never exceeded once applied (q - p is exact: q and p are close)
	float q = p + d;

	if (math::fabs(q - p) > math::fabs(d))
		q = std::nextafter(q, p);

	return (q - p);
}

void CSupComAirMoveType::ApplyStep(const float3& step)
{
	float3 s = step;
	s.x = GridStepDown(owner->pos.x, s.x);
	s.z = GridStepDown(owner->pos.z, s.z);

	owner->SetVelocityAndSpeed(s);
	owner->Move(s, true);
}


// MOV-015 K/M/N: the orders rule's waypoint step (CMD 39401, DESIGN: KT1 Core::Orders::CUSTOM_WAYPOINT, inserted as an
// internal order when a move ends short of its point) is the tail of the finished order, not a new order: a queue holding
// only that step counts as empty for the idle wait, so the idle-land clock starts when the player's order ends
static bool QueueIdle(const CUnit* u)
{
	const auto& q = u->commandAI->commandQue;
	if (q.empty())
		return true;
	return (q.size() == 1 && q.front().GetID() == 39401 && q.front().IsInternalOrder());
}

void CSupComAirMoveType::StartMoving(float3 pos, float goalRadius)
{
	CHoverAirMoveType::StartMoving(pos, goalRadius);
	ruleGoal = false;

	// KT1 hook (FRM-006): in a formation move only the leader flies its own way
	followOn = KT1::FormationMoves::FollowsLeader(owner, pos);
	followFinal = false;
	followAim = pos * XZVector;

	// KT1 hook: the way it sets out on (Core/AirMove/WingedApproach.h)
	if (const float3 way = (pos - owner->pos) * XZVector; KT1::Core::AirMove::NoseToPoint(way.Length2D(), startTurnDist))
		pointHeading = GetHeadingFromVector(way.x, way.z);

	// an order in the queue cancels waiting, lowering and holding (UpdateIdle); the command AI also re-issues
	// the finished goal once after its stop, which must not cancel the idle wait
	if (!QueueIdle(owner)) {
		idleStage = IDLE_NONE;
		hoverHold = false;
	}

	// attacking a unit, the steering target is the unit itself, not the command AI's snapshot of its position
	// (unless the game steers the attack itself: supcomLuaAttackGoal)
	if (const CUnit* target = AttackTarget(); target != nullptr && !luaAttackGoal)
		goalPos = target->pos * XZVector;

	wantedHeight = EffectiveCruise();
}

void CSupComAirMoveType::KeepPointingTo(float3 pos, float distance, bool aggressive)
{
	// attack: keep flying at the target (the base class would hold position instead)
	wantToStop = false;

	// the game steering the attack itself (supcomLuaAttackGoal) keeps its own goal
	if (!luaAttackGoal) {
		goalPos = pos * XZVector;

		if (const CUnit* target = AttackTarget())
			goalPos = target->pos * XZVector;
	}

	wantedHeight = EffectiveCruise();
	progressState = AMoveType::Active;

	if (aircraftState == AIRCRAFT_LANDED || aircraftState == AIRCRAFT_LANDING)
		SetState(AIRCRAFT_TAKEOFF);
}

void CSupComAirMoveType::StopMoving(bool callScript, bool hardStop, bool cancelRaw)
{
	CHoverAirMoveType::StopMoving(callScript, hardStop, cancelRaw);
	ruleGoal = false;

	// the stop is handled here, not by the base class's stop state changes; arrival is the moment the
	// command queue empties (UpdateIdle)
	wantToStop = false;
}

void CSupComAirMoveType::LaunchAt()
{
	// by way of the take-off, which unblocks its ground and marks it airborne
	if (aircraftState == AIRCRAFT_LANDED)
		SetState(AIRCRAFT_TAKEOFF);
	SetState(AIRCRAFT_FLYING);

	idleStage = IDLE_NONE;
	hoverHold = false;
	liftPhase = -1.0f;
	horSpeed = maxSpeed;
	wantedHeading = owner->heading;
	wantedHeight = EffectiveCruise();
}

void CSupComAirMoveType::UpdateIdle()
{
	if (aircraftState == AIRCRAFT_LANDED || aircraftState == AIRCRAFT_CRASHING)
		return;

	const bool queueIdle = QueueIdle(owner);
	const bool veto = idleStage >= IDLE_LOWER && !KT1::Core::AirMove::MayDescend(idleLandDelay, autoLand, dontLand, transportHoverHeight > 0.0f);
	if (!queueIdle || veto) {
		// A new order or a change of landing policy cancels lowering immediately.
		if (idleStage != IDLE_NONE && aircraftState == AIRCRAFT_LANDING)
			SetState(AIRCRAFT_FLYING);

		hoverHold = false;
		if (winged) landAtSpot = false;
		ruleGoal = ruleGoal && queueIdle;
		idleStage = queueIdle ? IDLE_WAIT : IDLE_NONE;
		if (queueIdle) idleFrame = gs->frameNum;
		return;
	}

	if (idleStage != IDLE_NONE)
		return;

	// Docking may force the transport's heading, which bypasses CanLandAt.
	// Once the order ends, idle landings must check the footprint normally.
	forceHeading = false;
	landAtSpot = false;
	// arrived: hover in place, or circle the point (winged); the queue emptied during the last frame
	idleStage = IDLE_WAIT;
	idleFrame = gs->frameNum - 1;
	// MOV-PAR M-1: no passes while idle (a pass in progress ends; the aircraft turns back to its idle point)
	passOut = false;
	passTurn = false;
	// the waypoint step still steers to its point
	// a plane that has just come to its point circles that point (Core/AirMove/KeepFlying.h)
	if (owner->commandAI->commandQue.empty() && !ruleGoal && !(winged && owner->pos.distance2D(goalPos) <= LeastSpeed() * GAME_SPEED))
		goalPos = owner->pos * XZVector;
}

/// winged: the least speed it flies at in the air, elmos a step
float CSupComAirMoveType::LeastSpeed() const
{
	return maxSpeed * minSpeedShare;
}

/// winged: on to its spot, once it may land. True on the step it starts down
bool CSupComAirMoveType::StartsGlide(float goalDist)
{
	namespace AM = KT1::Core::AirMove;
	if ((gs->frameNum - idleFrame) < idleLandDelay)
		return false;

	const auto again = [&] {   // no room anywhere near, or water it cannot float on: it circles on and looks again after the delay (a second at least)
		landAtSpot = false;
		idleFrame = gs->frameNum + std::max(0, GAME_SPEED - int(idleLandDelay));
		return false;
	};
	if (!landAtSpot) {
		if (!ChooseLandingSpot(goalPos))
			return again();
		landAtSpot = true;
		return false;       // it flies there from the next step
	}
	const float3 way = (landSpot - owner->pos) * XZVector;
	if (!AM::GlideStarts(goalDist, (goalDist > 0.0f)? GetVectorFromHeading(owner->heading).dot(way) / goalDist: 1.0f, LeastSpeed() * GAME_SPEED * AM::GLIDE_SECONDS))
		return false;
	if (!LandingSpotFree(landSpot))
		return again();
	return true;
}

bool CSupComAirMoveType::LandingSpotFree(const float3& p) const
{
	if (!CanLandAt(p, transportHoverHeight > 0.0f))   // a transport that keeps its cargo lowers to its hover height: the veto on landing (set by its cargo) does not count (pr-move-47)
		return false;

	const float hx = owner->xsize * SQUARE_SIZE * 0.5f, hz = owner->zsize * SQUARE_SIZE * 0.5f;

	// PARITY: CUnitMotion.cpp:3925-3933: the spot is reserved as soon as it is chosen, however far off the aircraft still is
	for (const CSupComAirMoveType* air: allAircraft) {
		if (air == this || !(air->idleStage >= IDLE_LOWER || (air->idleStage == IDLE_WAIT && air->landAtSpot)))
			continue;
		const CUnit* u = air->owner;
		if (u == nullptr || u->isDead || u->moveType != air || air->aircraftState == AIRCRAFT_LANDED || air->aircraftState == AIRCRAFT_CRASHING)
			continue;
		if (KT1::Core::AirMove::SpotsOverlap(p.x, p.z, hx, hz, air->landSpot.x, air->landSpot.z, u->xsize * SQUARE_SIZE * 0.5f, u->zsize * SQUARE_SIZE * 0.5f))
			return false;
	}
	return true;
}

bool CSupComAirMoveType::ChooseLandingSpot(const float3& p)
{
	if (LandingSpotFree(p)) {
		landSpot = p * XZVector;
		return true;
	}
	if (!CanLand(false) && !(transportHoverHeight > 0.0f && autoLand))
		return false;

	const float side = std::max(owner->xsize, owner->zsize) * SQUARE_SIZE;
	float3 spot = p * XZVector;
	const auto free = [&](float x, float z) {
		return x >= side && z >= side && x <= float3::maxxpos - side && z <= float3::maxzpos - side && LandingSpotFree({x, 0.0f, z});
	};
	if (!KT1::Core::AirMove::FindLandingSpot(spot.x, spot.z, owner->pos.x, owner->pos.z, side, free))
		return false;

	landSpot = spot;
	landAtSpot = true;
	return true;
}


bool CSupComAirMoveType::Update()
{
	RECOIL_DETAILED_TRACY_ZONE;

	// attached units take off when released
	AAirMoveType::Update();

	if (owner->beingBuilt)
		return false;

	if (aircraftState != AIRCRAFT_LANDED)
		SupComHalfRate::Moved(owner);   // PRF-002 cases: flying and hovering aircraft update every tick (R6)

	switch (aircraftState) {
		case AIRCRAFT_LANDED: {
			// no air movement on the ground
			horSpeed = 0.0f;
			turnSpeed = turnAccel = 0.0f;
			// idle half rate (PRF-002 v1, SupComHalfRate.h): an aircraft at rest on the ground (no speed, standing at the ground
			// height) re-settles on every other tick (tick + id even); the settle at rest moves it by zero and recomputes the same
			// direction vectors (two Move calls and UpdateDirVectors per aircraft per tick)
			if (KT1::Tiers::Asleep(owner)) return false; // KT1 hook: Tiers
			if (SupComHalfRate::LandedRest(owner))
				return false;
			// the settle step at a fixed point changes nothing (SupComAirRest.h; SIM-CUTS-RANKED #6)
			if (SupComAirRest::Skip(owner))
				return false;
			UpdateLanded();
			SupComAirRest::Record(owner);
			return false;
		}
		case AIRCRAFT_CRASHING: {
			// a fall that has touched the ground no longer moves the unit (recheck 03-026)
			const bool wasLanded = fallLanded;
			UpdateFall();
			return !wasLanded;
		}
		case AIRCRAFT_TAKEOFF: {
			// a hovering aircraft leaving the ground climbs past the cruise height first (supcom_air_takeoff_overshoot)
			takeoffPeak = (!winged && takeoffOvershoot > 0.0f);
			// An order interrupting a descent can also enter TAKEOFF while airborne.
			liftPhase = winged && owner->pos.y <= ReferenceHeight(owner->pos.x, owner->pos.z) + LAND_HEIGHT ? 0.0f : -1.0f;
			if (liftPhase == 0.0f)
				takeoffRun = GetRise90() * GAME_SPEED;
			SetState(AIRCRAFT_FLYING);
			SupComMoveTimers::Section st(SupComMoveTimers::AFlight);
			UpdateIdle();
			UpdateFlight();
		} break;
		default: {
			SupComMoveTimers::Section st(SupComMoveTimers::AFlight);
			UpdateIdle();
			UpdateFlight();
		} break;
	}

	if (aircraftState == AIRCRAFT_LANDED)
		return true;

	const short oldHeading = owner->heading;
	lastRight = owner->rightdir;
	lastUp = owner->updir;
	lastFront = owner->frontdir;

	{
	SupComMoveTimers::Section st(SupComMoveTimers::AHeading);
	// with an attack target the combat turn rate limits the turn, in the combat-turn phase only (MOV-016 v5 R3, v11 D; recheck 03-016)
	if (combatTurnRate > 0.0f && combatState == ACS_TURN && AttackTarget() != nullptr) {
		const float defTurnRate = turnRate;
		turnRate = combatTurnRate;
		UpdateHeading();
		turnRate = defTurnRate;
	} else if (kTurn > 0.0f && !forceHeading) {
		SpringHeading();
	} else {
		UpdateHeading();
		turnSpeed = turnAccel = 0.0f;
	}

	turnStep = short(owner->heading - oldHeading) * (math::TWOPI / SPRING_CIRCLE_DIVS);

	if (winged)
		UpdateBank(oldHeading);
	else if (bankFactor > 0.0f)
		UpdateHoverBank();
	}

	SupComMoveTimers::Section st(SupComMoveTimers::ACollisions);
	return HandleCollisions(collide);
}

/// N49, PARITY: the original's hovering aircraft turn by a damped spring (Core/AirMove/TurnSpring.h)
void CSupComAirMoveType::SpringHeading()
{
	constexpr float RADIANS = math::TWOPI / SPRING_CIRCLE_DIVS;

	if (gs->frameNum % KT1::Core::Rate::Every(KT1::Core::AirMove::TURN_TICK_S) == 0) {
		const float error = short(wantedHeading - owner->heading) * RADIANS;
		// PARITY: CUnitMotion.cpp:3450-3458: round an attack target or a builder's job alike. An empty tank does not slow the turn
		// (SetTurnMult is read by the path spline only, ai/CAiPathSpline.cpp:105-150)
		const bool circling = luaAttackGoal && attackFaceX >= 0.0f;
		turnAccel = KT1::Core::AirMove::TurnAccel(error, turnSpeed, kTurn * (circling? circlingTurnMult: 1.0f), kTurnDamping);
	}

	const float turn = KT1::Core::AirMove::StepTurn(turnSpeed, turnAccel, INV_GAME_SPEED);
	owner->AddHeading(short(math::floor(turn / RADIANS + 0.5f)), owner->IsOnGround(), false, 0.0f);
}

float CSupComAirMoveType::GetRise90() const
{
	return (math::log(10.0f) / std::max(1e-6f, riseRate * GAME_SPEED));
}

bool CSupComAirMoveType::SetMemberValue(unsigned int memberHash, void* memberValue)
{
	static const unsigned int rise90Hash = spring::LiteHash("supcomRise90", 12, 0);
	static const unsigned int climbRateHash = spring::LiteHash("supcomClimbRate", 15, 0);
	static const unsigned int speedResponseHash = spring::LiteHash("supcomSpeedResponse", 19, 0);
	static const unsigned int luaAttackGoalHash = spring::LiteHash("supcomLuaAttackGoal", 19, 0);
	static const unsigned int combatTurnRateHash = spring::LiteHash("supcomCombatTurnRate", 20, 0);
	static const unsigned int orbitRadiusHash = spring::LiteHash("supcomOrbitRadius", 17, 0);
	static const unsigned int idleLandDelayHash = spring::LiteHash("supcomIdleLandDelay", 19, 0);
	static const unsigned int wantedHeightHash = spring::LiteHash("wantedHeight", 12, 0);
	static const unsigned int transportHoverHeightHash = spring::LiteHash("supcomTransportHoverHeight", 26, 0);

	static const unsigned int attackFaceXHash = spring::LiteHash("supcomAttackFaceX", 17, 0);
	static const unsigned int attackFaceZHash = spring::LiteHash("supcomAttackFaceZ", 17, 0);

	if (memberHash == attackFaceXHash) {
		attackFaceX = *reinterpret_cast<float*>(memberValue);
		return true;
	}
	if (memberHash == attackFaceZHash) {
		attackFaceZ = *reinterpret_cast<float*>(memberValue);
		return true;
	}
	if (memberHash == luaAttackGoalHash) {
		// Lua passes a boolean as bool*, a number as float*; the key is boolean
		luaAttackGoal = *reinterpret_cast<bool*>(memberValue);
		return true;
	}
	if (memberHash == idleLandDelayHash) {
		// seconds idle before landing (the IDLE_WAIT delay); < 0 never lands idle (customParams supcom_air_idle_land_delay at creation)
		const float d = *reinterpret_cast<float*>(memberValue);
		idleLandDelay = (d < 0.0f)? -1.0f: (d * GAME_SPEED);
		// set at runtime on an aircraft already idle longer than the new delay: the lowering starts now, from the current
		// height (MOV-015 v4 R3, empty tank), not as if it had begun at idle start + delay
		if (idleLandDelay >= 0.0f && idleStage == IDLE_WAIT && (gs->frameNum - idleFrame) >= idleLandDelay)
			idleFrame = gs->frameNum - int(idleLandDelay);
		return true;
	}
	if (memberHash == transportHoverHeightHash) {
		// MOV-015 v5: elmos above the reference the idle lowering holds instead of landing (CustomParams supcom_air_transport_hover_height,
		// pushed by the Carry rule while a transport loads or carries cargo); 0 lands as usual
		transportHoverHeight = std::max(0.0f, *reinterpret_cast<float*>(memberValue));
		return true;
	}
	if (memberHash == orbitRadiusHash) {
		orbitRadius = std::max(0.0f, *reinterpret_cast<float*>(memberValue));
		return true;
	}
	if (memberHash == combatTurnRateHash) {
		combatTurnRate = std::max(0.0f, *reinterpret_cast<float*>(memberValue)) / GAME_SPEED * SPRING_CIRCLE_DIVS / 360.0f;
		return true;
	}
	if (memberHash == speedResponseHash) {
		speedResponse = std::max(0.0f, *reinterpret_cast<float*>(memberValue)) / GAME_SPEED;
		return true;
	}
	if (memberHash == rise90Hash) {
		riseRate = RiseRate(*reinterpret_cast<float*>(memberValue));
		return true;
	}
	if (memberHash == climbRateHash) {
		climbRate = std::max(0.0f, *reinterpret_cast<float*>(memberValue)) / GAME_SPEED;
		return true;
	}
	if (memberHash == wantedHeightHash) {
		// MOV-013 v4, Lua Unit:SetElevation: the value is the script's cruise lane in place of the def's, not the
		// height itself (the per-unit jitter still applies, and the combat heights keep reading the def's lanes)
		scriptElevation = *reinterpret_cast<float*>(memberValue);
		wantedHeight = EffectiveCruise();
		// the base class restores this snapshot on a stop or take-off: keep it on the script lane
		orgWantedHeight = wantedHeight;
		return true;
	}

	return CHoverAirMoveType::SetMemberValue(memberHash, memberValue);
}

void CSupComAirMoveType::UpdateFlight()
{
	const float3& pos = owner->pos;
	const bool idle = (idleStage != IDLE_NONE);
	const float prevHorSpeed = horSpeed;

	float topSpeed = maxSpeed;

	if (maxWantedSpeed > 0.0f)
		topSpeed = std::min(topSpeed, maxWantedSpeed);

	// a group's pace never takes a plane below its least speed (Core/AirMove/KeepFlying.h)
	if (winged)
		topSpeed = std::max(topSpeed, LeastSpeed());

	// DS-000210: the free spot found for this landing, whatever point the command AI re-issues meanwhile
	const bool toSpot = idle && landAtSpot;
	if (toSpot)
		goalPos = landSpot;

	// FRM-006: a follower flies to the place that moves with its leader
	const bool follows = !idle && FollowingLeader() && AttackTarget() == nullptr;
	const float3 toGoal = ((follows? followAim: static_cast<float3>(goalPos)) - pos) * XZVector;
	const float goalDist = toGoal.Length2D();

	// supcomOrbitRadius: slow enough that the turning circle fits the orbit (speed <= turn rate x radius)
	if (winged && orbitRadius > 0.0f && AttackTarget() == nullptr)
		topSpeed = std::min(topSpeed, std::max(0.1f, turnRate * math::TWOPI / SPRING_CIRCLE_DIVS * orbitRadius));

	float3 dir;
	bool reachPoint = false;

	if (winged) {
		// attacking a unit: aim at its current position, refreshed every frame
		if (const CUnit* target = AttackTarget())
			goalPos = target->pos * XZVector;

		const float3 toAim = ((follows? followAim: static_cast<float3>(goalPos)) - pos) * XZVector;
		const float aimDist = toAim.Length2D();

		// MOV-PAR M-5, M-6: engaging a unit or a ground point, the combat states steer (in place of the passes)
		bool combat = false;

		if (AirCombatOn() && !idle && !luaAttackGoal && orbitRadius <= 0.0f && InAttackOrder()) {
			const CUnit* target = AttackTarget();
			const float3 tpos = (target != nullptr)? target->pos: float3(goalPos.x, ReferenceHeight(goalPos.x, goalPos.z), goalPos.z);
			combat = UpdateCombat(tpos, target, topSpeed);
		} else {
			ResetCombat();
		}

		if (combat) {
			passOut = false;
			passTurn = false;
		}

		// KT1 hook: MO3, MO8d. On its way to a point, not at a target and not after a leader, it slows onto it (Core/AirMove/WingedApproach.h)
		const bool settles = !combat && !follows && AttackTarget() == nullptr && !luaAttackGoal && orbitRadius <= 0.0f && (idle || InTravelOrder());
		if (settles) {
			passOut = false;
			passTurn = false;
		}

		// passes: overshoot the aim point, run straight out to the swing distance, then turn back (never while idle: MOV-PAR M-1)
		if (passSwing > 0.0f && !idle && !combat && !settles && !follows) {
			if (passOut) {
				passOut = (aimDist < ((passRun > 0.0f)? passRun: passSwing) * passFactor);
				passTurn = !passOut;
			} else if ((aimDist < passSwing * 0.25f || aimDist < passRun) && aimDist > lastAimDist) {
				// moving away inside the overflight distance (supcom_air_pass_overflight) also runs out: a pass the game
				// lengthened with a move leg (mov_air_pass) resumes the attack outbound and holds its line to that distance
				passOut = true;
				// supcom_air_pass_random_mult: this pass's run-out factor, one synced draw per pass (no draw when it is 1)
				passFactor = (passRandomMult > 1.0f)? (1.0f + (passRandomMult - 1.0f) * gsRNG.NextFloat()): 1.0f;
			}
		}

		lastAimDist = aimDist;

		// supcom_air_pass_speed_factor: the run-out and the turn back fly at this fraction of the top speed, until the
		// heading is back within 20 degrees of the aim (a smaller turning circle: radius = speed / turn rate)
		// an internal move leg (a break-off the game inserted, e.g. mov_air_pass) counts as the run-out: the factor applies on
		// it, and the turn back after it is a pass turn
		const bool internalLeg = (passSpeedFactor < 1.0f && InInternalMove() && !combat);
		if (passLeg && !internalLeg)
			passTurn = true;
		passLeg = internalLeg;

		if (!passLeg && passTurn && (passSwing <= 0.0f || aimDist <= 1.0f || std::abs(short(GetHeadingFromVector(toAim.x, toAim.z) - owner->heading)) < short(SPRING_CIRCLE_DIVS / 18)))
			passTurn = false;
		if ((passOut || passLeg || passTurn) && passSpeedFactor < 1.0f)
			topSpeed *= passSpeedFactor;

		// MOV-016 v10: a fighter-bomber lining up on a ground or naval target flies the pass at the bomber share of the top speed
		topSpeed = KT1::Core::AirAttack::BomberScale(topSpeed, bomberSpeedShare, BomberActive());
		// PARITY: faf-re CUnitMotion.cpp:3601, 3783: the share is of its top speed, never of its least
		if (orbitRadius <= 0.0f)
			topSpeed = std::max(topSpeed, LeastSpeed());

		// always forwards along the heading, turning towards the goal (round it when idle)
		if (orbitRadius > 0.0f && AttackTarget() == nullptr && aimDist > 1.0f) {
			// supcomOrbitRadius (set from Lua, e.g. an aircraft waiting to be stored): hold a circle of that radius round the
			// goal instead of passes; the steer mixes the tangent with the radial error (as tight as the turn rate allows)
			passOut = false;
			const float3 radial = toAim / aimDist;
			const float3 tangent = float3(-radial.z, 0.0f, radial.x);
			const float k = std::clamp((aimDist - orbitRadius) / orbitRadius * 2.0f, -1.0f, 3.0f);
			const float3 want = tangent + radial * k;
			wantedHeading = GetHeadingFromVector(want.x, want.z);
		} else if (!combat && !passOut && aimDist > 1.0f)
			wantedHeading = GetHeadingFromVector(toAim.x, toAim.z);

		// KT1 hook: it circles its point, lines up on its landing spot, or comes round again to a point inside its turning circle
		// (Core/AirMove/KeepFlying.h)
		namespace AM = KT1::Core::AirMove;
		const float turnStepMax = turnRate * (math::TWOPI / SPRING_CIRCLE_DIVS);
		if ((settles || follows) && idleStage < IDLE_LOWER) {
			const float3 nose = GetVectorFromHeading(owner->heading);
			const AM::FlatWay to{toAim.x, toAim.z}, fwd{nose.x, nose.z};
			const float least = LeastSpeed();
			const AM::FlatWay want = (idle && !toSpot)
				? AM::LoiterWay(to, aimDist, fwd, AM::LoiterRadius(least, turnStepMax))
				: AM::PointWay(to, fwd, AM::TightestTurn(std::max(least, horSpeed), turnStepMax), toSpot? least * GAME_SPEED * AM::GLIDE_SECONDS: 0.0f);
			wantedHeading = GetHeadingFromVector(want.x, want.z);
		}

		// MOV-012 R4 is the curve of a take-off; once in the air it gains speed by its KMove (measured 2026-12-25: UEA0102, UEA0103)
		const float gainRate = (takeoffRun > 0.0f || !gainsByKMove)? riseRate: ShareRate(KT1::Core::AirMove::LevelGainShare(kMove, targetChaser));
		takeoffRun = std::max(0.0f, takeoffRun - 1.0f);
		dir = GetVectorFromHeading(owner->heading);
		if (settles) {
			const float3 way = (aimDist > 0.0f)? (toAim / aimDist): ZeroVector;
			const bool through = !idle && KT1::Core::Move::SpeedThrough(owner->commandAI->commandQue, KT1::Core::Move::Ferrying(owner->id));
			const auto aim = KT1::Core::AirMove::ApproachPoint(aimDist, topSpeed, dir.dot(way), through, startTurnDist, kMove, kMoveDamping, targetChaser, GAME_SPEED);

			// it slows onto its last point to its least speed and flies on along its nose; slowing down goes at the damping's rate
			const float want = idle? LeastSpeed(): std::max(LeastSpeed(), aim.speed);
			horSpeed = want - (want - horSpeed) * math::exp(-((horSpeed < want)? gainRate: aim.rate));
		} else {
			horSpeed = topSpeed - (topSpeed - horSpeed) * math::exp(-gainRate);
		}

		// lowering to land it glides onto its spot, its nose forward, its speed falling with its height
		if (idleStage >= IDLE_LOWER) {
			const float cosine = (aimDist > 0.0f)? dir.dot(toAim) / aimDist: 1.0f;
			const float sine = (cosine > 0.0f)? math::sqrt(std::max(0.0f, 1.0f - cosine * cosine)): 1.0f;
			horSpeed = std::min(prevHorSpeed, AM::GlideSpeed(LeastSpeed(), AM::GlideShare(aimDist, glideFrom), aimDist, sine, turnStepMax));
		}
	} else {
		// MOV-012 v7: the damping factor scales the response and the braking cap (near the goal a larger factor slows
		// both); far from the goal the factor is KMove and the response is unchanged
		float response = speedResponse;

		if (!idle && kMove > 0.0f) {
			const float formationTop = GAME_SPEED * topSpeed;
			const float desiredLen = KT1::Core::AirMove::DesiredLen(goalDist, topSpeed, GAME_SPEED);
			const float factor = KT1::Core::AirMove::DampingFactor(desiredLen, formationTop, kMove, kMoveDamping, targetChaser);
			response = speedResponse * std::clamp(kMove / factor, 0.52f, 1.95f);
		}

		// exponential approach to the top speed, and to rest at the goal
		// recheck 04-008: a hovering aircraft whose only queued order is the waypoint step flies it (the step ends a cut move);
		// idling in place, it coasted to rest short of the point
		const bool holdStill = KT1::Core::AirMove::HoldsStill(idle, toSpot, owner->commandAI->commandQue.empty(), ruleGoal);
		const float target = holdStill? 0.0f: topSpeed;
		horSpeed = target - (target - horSpeed) * math::exp(-response);

		if (holdStill) {
			float3 flatSpeed = owner->speed * XZVector;
			dir = (flatSpeed.SqLength2D() > 0.0f)? flatSpeed.SafeNormalize2D(): ZeroVector;
		} else {
			if (owner->commandAI == nullptr || !KT1::Core::Move::SpeedThrough(owner->commandAI->commandQue, KT1::Core::Move::Ferrying(owner->id)))
				horSpeed = std::min(horSpeed, response * goalDist);
			reachPoint = KT1::Core::Move::ReachHoverPoint(goalDist, std::min(horSpeed, topSpeed));
			dir = (goalDist > 0.0f)? (toGoal / goalDist): ZeroVector;

			// PARITY: faf-re CUnitMotion.cpp:3385: circling, the nose stays on the target, not on the way
			if (luaAttackGoal && attackFaceX >= 0.0f && (Square(attackFaceX - pos.x) + Square(attackFaceZ - pos.z)) > 1.0f)
				wantedHeading = GetHeadingFromVector(attackFaceX - pos.x, attackFaceZ - pos.z);
			else
				wantedHeading = KT1::Core::AirMove::NoseToPoint(goalDist, startTurnDist)? GetHeadingFromVector(dir.x, dir.z): pointHeading;

			// KT1 hook: MO8c. Circling, the point runs ahead of it all the time, and it is drawn there as any aircraft is: no faster than
			// the way left a second, and it swings wide by the way it already has. Turned at once and at its top speed, as ours flew, a
			// transport went round at twice the speed and well inside its ring (PARITY: CUnitMotion.cpp:3323-3383, 2928-2962, 3548-3550)
			// SP5b: a builder drone on an order nears its point by the same law. It comes in at some speed and swings back a little; held to the
			// way left a second it crept in and began its work 2.6 s late (measured 2026-12-25: 10.7 map units in 4.0 s, UEA0001)
			const bool drone = owner->unitDef->IsMobileBuilderUnit() && !toSpot && !owner->commandAI->commandQue.empty();
			const bool through = drone && !luaAttackGoal && KT1::Core::Move::SpeedThrough(owner->commandAI->commandQue, KT1::Core::Move::Ferrying(owner->id));
			if (!idle && ((luaAttackGoal && attackFaceX >= 0.0f) || drone)) {
				const auto aim = KT1::Core::AirMove::ApproachPoint(goalDist, topSpeed, 1.0f, through, startTurnDist, kMove, kMoveDamping, targetChaser, GAME_SPEED);
				const float3 want = dir * aim.speed;
				const float3 fly = want + (owner->speed * XZVector - want) * math::exp(-aim.rate);
				horSpeed = fly.Length2D();
				dir = (horSpeed > 0.0f)? (fly / horSpeed): ZeroVector;
				reachPoint = false;
			}
		}
	}

	horSpeed = std::min(horSpeed, topSpeed);

	float3 step = reachPoint ? toGoal : dir * horSpeed;

	const float3 next = pos + step;
	const float ref = ReferenceHeight(next.x, next.z);
	float newY = pos.y;

	// idle: wait, then lower towards the ground and land
	if (idle && idleStage == IDLE_WAIT && KT1::Core::AirMove::MayDescend(idleLandDelay, autoLand, dontLand, transportHoverHeight > 0.0f) && QueueIdle(owner)) {
		if (winged) {
			if (StartsGlide(goalDist)) {
				idleStage = IDLE_LOWER;
				idleFrame = gs->frameNum;
				idleHeight = std::max(0.0f, pos.y - ref);
				glideFrom = goalDist;
				SetState(AIRCRAFT_LANDING);
			}
		} else if ((gs->frameNum - idleFrame) >= idleLandDelay &&
		    KT1::Core::AirMove::AtIdlePoint(toSpot, owner->commandAI->commandQue.empty() && !ruleGoal, goalDist, startTurnDist)) {
			if (!ChooseLandingSpot(toSpot? goalPos: pos)) {
				// MOV-PAR M-1: no room anywhere near (or water it cannot float on): wait the delay again, then retry
				// (a second at least: the search is not run every frame)
				landAtSpot = false;
				idleFrame = gs->frameNum + std::max(0, GAME_SPEED - int(idleLandDelay));
			} else if (((landSpot - pos) * XZVector).Length2D() <= startTurnDist || !landAtSpot) {
				// a free spot further off is flown to first (goalPos, from the next frame)
				// the lowering starts at the end of the delay (or once back near the point)
				idleStage = IDLE_LOWER;
				idleFrame = std::max(idleFrame + int(idleLandDelay), gs->frameNum - 1);
				idleHeight = std::max(0.0f, pos.y - ref);
				SetState(AIRCRAFT_LANDING);
			}
		}
	}

	if (idleStage >= IDLE_LOWER) {
		// a plane comes down with the way left to its spot, from the height it began at
		float h = winged? std::min(std::max(0.0f, pos.y - ref), idleHeight * KT1::Core::AirMove::GlideShare(goalDist, glideFrom)): UpdateIdleHeight();

		// MOV-015 v5: a loading or loaded transport holds its hover height instead of touching down; once that clears,
		// the lowering resumes from the height it held, not from the descent clock the hover froze
		if (transportHoverHeight > 0.0f) {
			hoverHold = true;
			h = KT1::Core::Carry::IdleTargetHeight(h, transportHoverHeight);
		} else if (hoverHold) {
			hoverHold = false;
			idleHeight = std::max(0.0f, pos.y - ref);
			idleFrame = gs->frameNum;
			h = idleHeight;
		}

		using KT1::Core::AirMove::Touchdown;
		const auto touchdown = KT1::Core::AirMove::CheckTouchdown(hoverHold || (toSpot && goalDist > GetGoalRadius()), h, LAND_HEIGHT, [&] { return CanLandAt((winged && toSpot)? landSpot: pos); });
		if (touchdown == Touchdown::Land) {
			// Touchdown discards horizontal motion. Settle on the ground at pos, not the projected next step.
			step.y = ReferenceHeight(pos.x, pos.z) - pos.y;
			ApplyStep(step * UpVector);
			owner->SetVelocityAndSpeed(ZeroVector);

			horSpeed = 0.0f;
			idleStage = IDLE_NONE;
			SetState(AIRCRAFT_LANDED);
			groundRef = -1.0f;
			return;
		}

		if (touchdown == Touchdown::Retry) {
			if (winged)
				landAtSpot = false;   // it looks for another spot
			idleStage = IDLE_WAIT;
			idleFrame = gs->frameNum;
			SetState(AIRCRAFT_FLYING);
		} else {
			newY = ref + h;
		}
	} else {
		// towards the wanted height (cruise, or the command AI's load height);
		// a transport under a load or unload order lowers at no more than its transport descent
		const bool inTransport = InTransportOrder();
		const float downRate = (transportDescent > 0.0f && inTransport)? transportDescent: climbRate;
		// supcom_air_early_descent: under a transport order the transport lowers to its load height from the order on,
		// during the approach, not only once the command AI has it over the spot
		float wh = (earlyDescent && loadHeight > 0.0f && inTransport)? std::min(wantedHeight, loadHeight): wantedHeight;

		// take-off overshoot: the raised height until it is reached, then the plain wanted height; any order but a
		// plain flight (transport, idle lowering) ends it
		if (takeoffPeak) {
			const float peak = wantedHeight * (1.0f + takeoffOvershoot);

			if (inTransport || wantedHeight != EffectiveCruise() || (pos.y - ref) >= peak - 0.5f)
				takeoffPeak = false;
			else
				wh = peak;
		}

		// attack dip: inbound on an attack order (not running out past the aim point), within 1.5 s of flight of it
		if (winged && attackDip > 0.0f && !passOut && InAttackOrder()) {
			const float aimDist = ((goalPos - pos) * XZVector).Length2D();

			if (aimDist < topSpeed * GAME_SPEED * 1.5f)
				wh = std::max(0.0f, wh - attackDip);
		}

		// MOV-PAR M-5: engaging an aircraft, its cruise height (never below about half the own)
		if (combatHeight >= 0.0f && !inTransport)
			wh = combatHeight;

		// Parity row MO8: its height counts from the highest point of the map block it is in, the block as large as 5 s of flight or the way
		// left (CUnitMotion.cpp:4017-4047). In an attack run, a gunship's circle and under a transport order it counts from the ground below.
		float aheadRef = ref;
		if (!inTransport && combatState == ACS_NONE && !luaAttackGoal) {
			namespace AM = KT1::Core::AirMove;
			const float look = std::min(goalDist, maxSpeed * GAME_SPEED * LOOK_AHEAD_SECONDS);
			const float block = SupComHeightBlocks::Highest(pos.x, pos.z, look);

			if (block - pos.y > climbRate * GAME_SPEED) {
				const float half = SupComHeightBlocks::Highest(pos.x, pos.z, look * 0.5f);
				step *= AM::HillSpeedShare(look / SQUARE_SIZE, block / SQUARE_SIZE, half / SQUARE_SIZE, pos.y / SQUARE_SIZE, climbRate * GAME_SPEED / SQUARE_SIZE);
			}
			groundRef = AM::FollowGround((groundRef < 0.0f)? ref: groundRef, block, climbRate);
			aheadRef = groundRef;
		} else if (inTransport) {
			groundRef = ref;
		}

		// MOV-013 v4 R2: only the initial ascent uses the measured lift curve.
		// Switching to a specialised height ends it, as does reaching the lane.
		if (liftPhase >= 0.0f && (idle || inTransport || InAttackOrder() || wh != EffectiveCruise() || pos.y >= ref + wh))
			liftPhase = -1.0f;
		const float upRate = KT1::Core::AirMove::WingedLift(liftPhase, wh, climbRate, GAME_SPEED);
		newY = pos.y + std::clamp((aheadRef + wh) - pos.y, -downRate, upRate);
	}

	// never below the reference height
	step.y = std::max(newY, ref) - pos.y;
	ApplyStep(step);
}

void CSupComAirMoveType::ResetCombat()
{
	combatState = ACS_NONE;
	combatUntil = -1;
	turnFrames = 0;
	combatHeight = -1.0f;

	// MOV-013 v4: outside the combat states (combat off or beyond the engage distance) a winged aircraft attacking an
	// aircraft still flies at the height it would engage it at; only the height changes, the steering is untouched
	const CUnit* target = AttackTarget();

	if (winged && target != nullptr && target->IsInAir())
		combatHeight = KT1::Core::Move::DesiredHeight(cruiseHeight, EffectiveCruise(), attackHeight, target->unitDef->wantedHeight, ACS_NONE);
}

const char* CSupComAirMoveType::GetCombatStateName() const
{
	switch (combatState) {
		case ACS_COMBAT:      return "attack";
		case ACS_NORMAL_TURN: return "tail chase";
		case ACS_TURN:        return "combat turn";
		case ACS_TURN_B:      return "slow turn";
		case ACS_REALIGN:     return "realign";
		case ACS_BREAK_OFF:   return "break off";
		case ACS_RETURN:      return "return";
		default:              return "none";
	}
}

// PARITY: faf-re CUnitMotion.cpp:1866-1883, 4076-4096: the hover event comes once the lowering has reached the held height
bool CSupComAirMoveType::HoversInPlace() const
{
	return hoverHold && idleStage >= IDLE_LOWER && (owner->pos.y - ReferenceHeight(owner->pos.x, owner->pos.z)) <= transportHoverHeight + 1.0f;
}

bool CSupComAirMoveType::UpdateCombat(const float3& tpos, const CUnit* target, float& topSpeed)
{
	const float3& pos = owner->pos;
	const int now = gs->frameNum;

	const float3 d = tpos - pos;
	const float dist = d.Length();
	const float hdist = d.Length2D();

	const bool airTarget = (target != nullptr && target->IsInAir());

	// MOV-016 v10: on the bomb pass the break-off trigger and flown distance stretch by their multiples, at the pass speed
	// (the near-new-target check below stays unscaled: the stretched distance alone would exceed the engage distance, so
	// scaling that check would break off on every approach instead of only on a target already close)
	const bool bomber = BomberActive();
	const float effTrigger = KT1::Core::AirAttack::BomberScale(breakOffTrigger, bomberTriggerMult, bomber);
	const float effDist = KT1::Core::AirAttack::BomberScale(breakOffDist, bomberDistMult, bomber);
	const float effMaxSpeed = KT1::Core::AirAttack::BomberScale(maxSpeed, bomberSpeedShare, bomber);

	// the return to the map is entered from any state, at any distance (recheck 03-007)
	{
		const float mX = mapDims.mapx * SQUARE_SIZE, mZ = mapDims.mapy * SQUARE_SIZE;
		if (airTarget && combatState != ACS_RETURN && !(pos.x >= 0.0f && pos.z >= 0.0f && pos.x <= mX && pos.z <= mZ))
			combatState = ACS_RETURN;
	}

	// beyond both the engage distance and the weapon's range (on the ground plane; CUnitAttackTargetTask.cpp:1263-1312): plain steering at the target (a break-off or the return to the map runs on)
	if (hdist > KT1::Core::AirAttack::RunStart(engageDist, airTarget? 0.0f: runRange) && combatState != ACS_BREAK_OFF && combatState != ACS_RETURN) {
		ResetCombat();
		return false;
	}

	const float3 fwd = GetVectorFromHeading(owner->heading);
	const float3 hdir = (hdist > 0.0f)? ((d * XZVector) / hdist): fwd;
	const float hdot = hdir.dot(fwd);

	const float mapX = mapDims.mapx * SQUARE_SIZE;
	const float mapZ = mapDims.mapy * SQUARE_SIZE;
	const auto inMap = [&](float m) { return (pos.x >= m && pos.z >= m && pos.x <= mapX - m && pos.z <= mapZ - m); };

	bool decide = !(combatState == ACS_RETURN && !inMap(RETURN_MARGIN));

	if (decide && airTarget && !inMap(0.0f)) {
		combatState = ACS_RETURN;
		decide = false;
	}

	if (decide) {
		const bool breakOff =
			(combatState == ACS_COMBAT && dist < effTrigger) ||
			(breakOffNearNew && combatState == ACS_NONE && hdist < breakOffDist) ||
			(combatState == ACS_NORMAL_TURN && hdot < 0.0f) ||
			(turnFrames > sustainedTurn);

		if (breakOff) {
			// straight on for a random time: from the break-off distance at top speed to that times the random factor
			const int minFrames = int(std::ceil(effDist / std::max(effMaxSpeed, 1e-3f)));
			const int maxFrames = std::max(minFrames + 1, int(minFrames * breakOffMult));
			combatState = ACS_BREAK_OFF;
			combatUntil = now + minFrames + int(gsRNG.NextInt(maxFrames - minFrames));
			decide = false;
		}
	}

	if (decide) {
		const bool aligned = (hdot > ((combatState == ACS_TURN)? 0.0f: COMBAT_ALIGN_COS));
		const bool timed = (combatUntil >= now);

		if (timed && (!aligned || combatState == ACS_BREAK_OFF)) {
			// the current timed state runs on
		} else if (!aligned) {
			bool roll = true;

			// a tail chase whose target swung behind re-rolls; other states keep on until their time is up
			if (timed || combatState == ACS_NORMAL_TURN) {
				const float dot3 = (dist > 0.0f)? (d.dot(fwd) / dist): 0.0f;
				roll = (dot3 < 0.0f && combatState >= ACS_NORMAL_TURN && combatState <= ACS_REALIGN);
			}

			if (roll) {
				combatState = ACS_TURN + int(gsRNG.NextInt(3));
				combatUntil = now + TURN_PHASE_MIN + int(gsRNG.NextInt(TURN_PHASE_MAX - TURN_PHASE_MIN));
			}
		} else {
			combatState = ACS_COMBAT;

			// a moving aircraft flying the same way: tail chase
			if (airTarget && target->speed.SqLength() > 0.0f && target->frontdir.dot(fwd) > 0.0f)
				combatState = ACS_NORMAL_TURN;
		}
	}

	// MOV-013 v4: engaging an aircraft, its cruise height (any state, never below about half the own); a ground target
	// dips to the def's attack height only in the aligned run (ACS_COMBAT), and the other states fly the cruise lane
	const float airDef = airTarget? target->unitDef->wantedHeight: -1.0f;
	combatHeight = (airTarget || combatState == ACS_COMBAT)
		? KT1::Core::Move::DesiredHeight(cruiseHeight, EffectiveCruise(), attackHeight, airDef, combatState)
		: -1.0f;

	const float maxSpd = topSpeed;
	const float minSpd = std::min(maxSpd, maxSpeed * minSpeedShare);
	float3 aim = d;

	switch (combatState) {
		case ACS_COMBAT: {
			aim += LeadOf(target);
		} break;
		case ACS_NORMAL_TURN: {
			aim += LeadOf(target);
			// close at the distance per second, no slower than the min speed
			if (airTarget && target->speed.SqLength() > 0.0f)
				topSpeed = std::clamp(dist / GAME_SPEED, minSpd, maxSpd);
		} break;
		case ACS_TURN:
		case ACS_TURN_B: {
			turnFrames += 1;
			topSpeed = minSpd;
		} break;
		case ACS_REALIGN: {
			turnFrames += 1;
		} break;
		case ACS_BREAK_OFF: {
			turnFrames = 0;
			aim = fwd;
		} break;
		case ACS_RETURN: {
			turnFrames = 0;
			aim = float3(mapX * 0.5f, 0.0f, mapZ * 0.5f) - pos;
		} break;
		default: {
			// ACS_NONE: straight at the target (the decision above always sets a state)
		} break;
	}

	if (aim.SqLength2D() > 1.0f)
		wantedHeading = GetHeadingFromVector(aim.x, aim.z);

	return true;
}

float CSupComAirMoveType::UpdateIdleHeight()
{
	using KT1::Core::AirMove::IdleDescent;
	const auto profile = KT1::Core::AirMove::DescentProfile(landDecay, landHoldHeight, idleHeight);
	// MOV-PAR M-1: a descent speed per frame: a share of the height left, between the descent floor and the climb rate
	// (idleHeight is then the height left, updated each frame)
	if (profile == IdleDescent::Rate) {
		const float want = idleHeight * LAND_DESCENT_SHARE * (10.0f / GAME_SPEED);
		const float fall = std::clamp(want, landDescent, std::max(landDescent, climbRate));
		idleHeight = std::max(0.0f, idleHeight - fall);
		return idleHeight;
	}

	// the whole lowering is one curve in time from its start: exponential, optionally interrupted by a hold
	const float t = gs->frameNum - idleFrame;

	if (profile == IdleDescent::Decay)
		return (idleHeight * math::exp(-landDecay * t));

	const float tHold = math::log(idleHeight / landHoldHeight) / std::max(landDecay, 1e-6f);

	if (t < tHold) {
		idleStage = IDLE_LOWER;
		return (idleHeight * math::exp(-landDecay * t));
	}
	if (t < tHold + landHoldFrames) {
		idleStage = IDLE_HOLD;
		return landHoldHeight;
	}

	idleStage = IDLE_LOWER2;
	return (landHoldHeight * math::exp(-landDecay * (t - tHold - landHoldFrames)));
}

float3 CSupComAirMoveType::Lead(const CUnit* target, float seconds)
{
	if (target == nullptr || seconds <= 0.0f || target->speed.SqLength2D() <= 0.0f)
		return ZeroVector;

	// only an aircraft's path bends: the original keeps a turn rate for flying units alone
	const auto* air = dynamic_cast<const CSupComAirMoveType*>(target->moveType);
	const float turn = (air != nullptr && target->IsInAir())? air->turnStep: 0.0f;
	const auto o = KT1::Core::AirMove::TargetLead(target->speed.x, target->speed.z, math::cos(turn), math::sin(turn), seconds * GAME_SPEED);
	return float3(o.x, 0.0f, o.z);
}

float3 CSupComAirMoveType::LeadOf(const CUnit* target) const
{
	const bool bombing = (bombLead > 0.0f && target != nullptr && !target->IsInAir());
	return Lead(target, bombing? bombLead: KT1::Core::AirMove::LEAD_SECONDS);
}

float3 CSupComAirMoveType::BombAim(const CUnit* carrier, const CUnit* target, const float3& aimPos)
{
	const auto* air = dynamic_cast<const CSupComAirMoveType*>(carrier->moveType);

	if (air == nullptr || air->bombLead <= 0.0f || target == nullptr)
		return aimPos;

	const float3 p = target->pos + Lead(target, air->bombLead);
	return float3(p.x, aimPos.y, p.z);
}

const CUnit* CSupComAirMoveType::AttackTarget() const
{
	// the unit named by the attack order at the front of the queue (not the command AI's last snapshot of it)
	const auto& queue = owner->commandAI->commandQue;

	if (queue.empty())
		return nullptr;

	const Command& c = queue.front();

	if (c.GetID() != CMD_ATTACK || c.GetNumParams() != 1)
		return nullptr;

	// a command parameter is a float from the network: check the range before converting it to a unit id
	const float targetParam = c.GetParam(0);
	const CUnit* target = (targetParam >= 0.0f && targetParam < float(MAX_UNITS))? unitHandler.GetUnit(int(targetParam)): nullptr;

	if (target == nullptr || target == owner)
		return nullptr;

	return target;
}

bool CSupComAirMoveType::BomberActive() const
{
	const CUnit* target = AttackTarget();

	if (target == nullptr)
		return false;

	const auto& queue = owner->commandAI->commandQue;
	const bool moveOrder = (!queue.empty() && queue.front().GetID() == CMD_MOVE);

	return KT1::Core::AirAttack::BomberOn(fighterBomber, true, target->IsInAir(), moveOrder);
}

bool CSupComAirMoveType::InAttackOrder() const
{
	const auto& queue = owner->commandAI->commandQue;
	return (!queue.empty() && queue.front().GetID() == CMD_ATTACK);
}

bool CSupComAirMoveType::InTravelOrder() const
{
	const auto& queue = owner->commandAI->commandQue;
	if (queue.empty() || InInternalMove())   // an internal move is a break-off's leg
		return false;
	const int id = queue.front().GetID();
	return (id != CMD_ATTACK && id != CMD_GUARD && KT1::Core::Move::TravelOrder(id));
}

bool CSupComAirMoveType::InInternalMove() const
{
	const auto& queue = owner->commandAI->commandQue;
	return (!queue.empty() && queue.front().GetID() == CMD_MOVE && (queue.front().GetOpts() & INTERNAL_ORDER) != 0);
}

bool CSupComAirMoveType::InTransportOrder() const
{
	const auto& queue = owner->commandAI->commandQue;

	if (queue.empty())
		return false;

	switch (queue.front().GetID()) {
		case CMD_LOAD_UNITS:
		case CMD_LOAD_ONTO:
		case CMD_UNLOAD_UNIT:
		case CMD_UNLOAD_UNITS:
			return true;
		default:
			break;
	}

	// a game's own pickup command (customParams supcom_air_pickup_cmd) counts as a transport order
	if (pickupCmd != 0 && queue.front().GetID() == pickupCmd)
		return true;

	return false;
}

float CSupComAirMoveType::TransportHeight(const float3& pos, float engineHeight) const
{
	if (loadHeight <= 0.0f)
		return engineHeight;

	return (ReferenceHeight(pos.x, pos.z) + loadHeight);
}

void CSupComAirMoveType::UpdateHoverBank()
{
	const float3 dv = owner->speed - bankLastSpeed;
	bankLastSpeed = owner->speed;
	const float height = owner->pos.y - ReferenceHeight(owner->pos.x, owner->pos.z);
	const float3 front = GetVectorFromHeading(owner->heading);
	const auto slope = KT1::Core::AirMove::HoverBank(dv.x, dv.z, front.x, front.z, bankForward, bankFactor, fallGravity, height, cruiseHeight);
	const float3 up = float3{slope.x, 1.0f, slope.z}.SafeNormalize();
	owner->UpdateDirVectors(up);
	owner->UpdateMidAndAimPos();
}

void CSupComAirMoveType::UpdateBank(short oldHeading)
{
	// bank follows the turn rate, up to the maximum bank at the full turn rate (presentation)
	const short delta = owner->heading - oldHeading;
	const float rate = std::clamp(float(delta) / std::max(1.0f, turnRate), -1.0f, 1.0f);
	const float3 front = GetVectorFromHeading(owner->heading);
	const float3 right = float3{-front.z, 0.0f, front.x};
	float c, s;

	if (bankFactor > 0.0f) {
		// MOV-016 v12 R3a: the lean follows how far off the nose the aim point is, not the turn already made
		const short off = short(wantedHeading - oldHeading);
		const float lean = KT1::Core::AirMove::BankTarget(GetVectorFromHeading(wantedHeading).dot(GetVectorFromHeading(oldHeading)), bankFactor, combatState == ACS_NORMAL_TURN);
		const float target = (off > 0)? lean: ((off < 0)? -lean: 0.0f);
		bankSlope += (target - bankSlope) * std::min(1.0f, KT1::Core::AirMove::BANK_RESPONSE / GAME_SPEED);
		c = 1.0f / math::sqrt(1.0f + bankSlope * bankSlope);
		s = bankSlope * c;
	} else {
		const float bank = maxBank * rate;
		c = math::cos(bank);
		s = math::sin(bank);
	}

	// pitch follows the climb angle of the flight path, so the nose rises and dips (03-073); PLACEHOLDER limit
	const float horiz = std::max(1.0f, math::sqrt(owner->speed.x * owner->speed.x + owner->speed.z * owner->speed.z));
	const float pitch = std::clamp(math::atan2(owner->speed.y, horiz), -0.5f, 0.5f);
	const float cp = math::cos(pitch);
	const float sp = math::sin(pitch);

	const float3 rightB = right * c + UpVector * s;
	const float3 upB = UpVector * c - right * s;

	owner->frontdir = front * cp + upB * sp;
	owner->rightdir = rightB;
	owner->updir = upB * cp - front * sp;
	owner->UpdateMidAndAimPos();
}

void CSupComAirMoveType::UpdateFall()
{
	// the body stays where it hit the ground until the death delay ends (recheck 03-026)
	if (fallLanded)
		return;

	// ballistic: the horizontal velocity at death, constant downward acceleration
	if (!falling) {
		falling = true;
		fallVelocity = owner->speed;

		if (tumbleAccelMax > 0.0f) {
			using namespace KT1::Core::AirMove;
			const auto axis = [](const float3& v) { return Axis{v.x, v.y, v.z}; };
			const Axis spin = SpinBetween({axis(lastRight), axis(lastUp), axis(lastFront)}, {axis(owner->rightdir), axis(owner->updir), axis(owner->frontdir)});
			spinRate = {spin.x, spin.y, spin.z};
			spinAccel.x = DrawTumble(tumbleAccelMax, gsRNG.NextFloat());
			spinAccel.y = DrawTumble(tumbleAccelMax, gsRNG.NextFloat());
			spinAccel.z = DrawTumble(tumbleAccelMax, gsRNG.NextFloat());
		}
	}

	const float3& pos = owner->pos;

	float3 step = fallVelocity;
	step.y = fallVelocity.y - 0.5f * fallGravity;
	fallVelocity.y -= fallGravity;

	// PARITY: CUnitMotion ballistic step clips a non-amphibious body at the water surface (recheck 03-097 #2): the
	// contact height is the reference height (ground or water, whichever is higher), so a wreck crashes on the water
	const float groundHeight = ReferenceHeight(pos.x + step.x, pos.z + step.z);

	if (pos.y + step.y <= groundHeight) {
		// ground contact: the unit crashes where it hits
		step.y = groundHeight - pos.y;
		ApplyStep(step);
		fallLanded = true;
		falling = false;
		fallVelocity = ZeroVector;
		owner->ForcedKillUnit(nullptr, true, false, -CSolidObject::DAMAGE_AIRCRAFT_CRASHED);
		return;
	}

	ApplyStep(step);

	if (tumbleAccelMax > 0.0f)
		UpdateSpin();
	else if (tumbleRate != 0.0f)
		// float to int first, then to short: a direct float-to-short conversion is undefined outside the short range
		// and x86 and arm64 compilers give different results there (cross-architecture desync, Q120)
		owner->AddHeading(short(int(tumbleRate)), false, false, 0.0f);
}

void CSupComAirMoveType::UpdateSpin()
{
	using namespace KT1::Core::AirMove;
	const auto axis = [](const float3& v) { return Axis{v.x, v.y, v.z}; };
	const auto vec = [](const Axis& a) { return float3{a.x, a.y, a.z}; };

	Axis rate = axis(spinRate);
	const Body body = Turn({axis(owner->rightdir), axis(owner->updir), axis(owner->frontdir)}, StepSpin(rate, axis(spinAccel)));
	spinRate = vec(rate);

	// square again, so that rounding does not skew the model over a long fall
	owner->frontdir = vec(body.front).SafeNormalize();
	owner->rightdir = (vec(body.right) - owner->frontdir * owner->frontdir.dot(vec(body.right))).SafeNormalize();
	owner->updir = owner->rightdir.cross(owner->frontdir);
	// the heading stays the last one flown: it has no meaning upside down, and the wreck is laid out along it
	owner->UpdateMidAndAimPos();
}

void CSupComAirMoveType::BounceFall(const float3& surfacePos, const float3& normal, float retain)
{
	// MOV-014: the wreck bounces off the shield surface it struck: its fall velocity reflected about the
	// surface normal and scaled by retain, set down on the surface point it crossed at
	if (!falling) {
		falling = true;
		fallVelocity = owner->speed;
	}

	const float len2 = normal.SqLength();
	if (len2 > 0.0f) {
		const float3 n = normal * (1.0f / std::sqrt(len2));
		fallVelocity = (fallVelocity - n * (2.0f * fallVelocity.dot(n))) * retain;
	}

	ApplyStep(surfacePos - owner->pos);
}

bool CSupComAirMoveType::AirPassThrough(const CUnit* owner, const CUnit* other)
{
	// The ground collision pass ignores flying units. Mirror that rule here so a
	// low overflight cannot shove a parked unit or be deflected by its radius.
	if (owner == nullptr || other == nullptr)
		return false;
	const auto flying = [](const CUnit* u) {
		const auto* air = dynamic_cast<const CSupComAirMoveType*>(u->moveType);
		return air && air->aircraftState != AIRCRAFT_LANDED && air->aircraftState != AIRCRAFT_CRASHING;
	};
	return flying(owner) || flying(other);
}

// KT1-WRAP-1414 (L20208 air): a queued travel point is passed within one second of top speed (a quarter when not
// winged); the final goal keeps GetGoalRadius. PARITY: CUnitMotion::AtTarget with mAlwaysUseTopSpeed.
bool CSupComAirMoveType::IsAtGoal() const
{
	const CCommandAI* cai = owner->commandAI;
	if (cai == nullptr)
		return false;
	// KT1 hook: a new plane flies on along its factory's own rally until it is clear of the factory
	if (winged && KT1::RallyApi::Launching(*owner))
		return false;
	const float dist = owner->pos.distance2D(goalPos);
	// a plane does not stop at its last point: it is there within a second of its flight, and circles it from then on
	if (!KT1::Core::Move::SpeedThrough(cai->commandQue, KT1::Core::Move::Ferrying(owner->id)))
		return winged && InTravelOrder() && KT1::Core::AirMove::PassedPoint(dist, GetGoalRadius(), true, true, LeastSpeed() * GAME_SPEED);
	return KT1::Core::AirMove::PassedPoint(dist, GetGoalRadius(), true, winged, maxSpeed * GAME_SPEED);
}
