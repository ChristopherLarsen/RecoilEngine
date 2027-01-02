/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "Sim/MoveTypes/SupComMoveTimers.h"
#include "Game/KT1/Core/Move/CrowdCache.h" // KT1 hook: crowd step cost
#include "Game/KT1/Core/Move/CrossField.h" // KT1 hook: march cost
#include "Game/KT1/Core/Move/FetchAhead.h" // KT1 hook: march cost
#include "Game/KT1/Host/StepCosts.h"
#include "Game/KT1/Rules/Formations/FormationsApi.h" // KT1 hook: FRM-006 formation followers
#include "Game/KT1/Core/Move/TrafficChecks.h"
#include "Game/KT1/Core/Move/CoveredGoal.h" // KT1 hook: PTH-008 covered goal (L20192)
#include "Game/KT1/Core/Move/Standers.h" // KT1 hook: PTH-002-I single standing unit
#include <optional>
#include "SupComGroundMoveType.h"
#include "Sim/Misc/CategoryHandler.h"
#include "Game/KT1/Core/SubDive/LayerTarget.h"
#include <string_view>
#include "Game/KT1/Core/TerrainTypes/TerrainTypes.h" // KT1 hook: 04-047 playable path bounds
#include "Game/KT1/Core/SubDive/SubDiveHeight.h"   // KT1 hook: seabed-following dive height (03-119)
#include "Game/KT1/Core/SubDive/DiveState.h"   // KT1 hook: shallow dive end (03-071)
#include "Game/KT1/Core/Move/UprightSink.h"   // KT1 hook: upright sink (03-076/078)
#include "Game/KT1/Core/Move/WaterLineReuse.h"   // KT1 hook: units standing on slopes
#include "System/SupComExactVerify.h"
#include "System/SupComSimSwitch.h"
#include "Sim/Units/UnitHandler.h"
#include "Lua/LuaUtils.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>
#include <string>
#include <tuple>
#include <typeinfo>
#include <utility>

#include "Map/Ground.h"
#include "Map/ReadMap.h"
#include "Map/SupComHeightStamp.h"
#include "Game/KT1/Core/Move/CrowdOutside.h"
#include "Game/KT1/Core/Move/HashOnce.h"
#include "Game/KT1/Core/Move/StepAhead.h"
#include "MoveDefHandler.h"
#include "MoveMath/MoveMath.h"
#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Misc/QuadField.h"
#include "Sim/Path/IPathManager.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/CommandAI/Command.h"
#include "Sim/Units/CommandAI/CommandAI.h"
#include "Rendering/Models/3DModel.hpp"
#include "Sim/Units/Unit.h"
#include "Sim/Misc/DamageArray.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitTypes/SupComFactoryPad.h"
#include "Game/KT1/Rules/Common/Doors.h" // KT1 hook: private saved return-pad marker
#include "Game/KT1/Core/Move/BoxContact.h" // KT1 hook: #32 definition contact
#include "Game/KT1/Core/Move/StructureRoom.h" // KT1 hook: playtest bug 32
#include "Game/KT1/Core/Move/SubSpeed.h" // KT1 hook: 03-121 submerged speed factor
#include "Game/KT1/Core/Move/SteerCaps.h" // KT1 hook: recheck 03-100 path corner cap, travel turn step
#include "Game/KT1/Core/Move/Reverse.h" // KT1 hook: 03-111
#include "Game/KT1/Core/Move/PathProbe.h"
#include "Game/KT1/Core/Move/OpenGround.h" // KT1 hook: march cost
#include "Game/KT1/Core/Move/SpeedChoices.h" // KT1 hook: match-wide path choices
#include "Game/KT1/Core/Move/ShipDepth.h" // KT1 hook: how near a shore a naval class may come (parity row MO5a)
#include "Game/KT1/Core/Move/Arrival.h" // KT1 hook: exact goals and speed through queued points
#include "Game/KT1/Core/Move/WaterPack.h" // KT1 hook: Q-WATERPACK water rules
#include "Game/KT1/Rules/Common/FactoryDeck.h" // KT1 hook: 03-056 raised platforms, Muster Gate R3
#include "Game/KT1/Rules/Settle/SettleApi.h" // KT1 hook: a mobile generator comes up before it drives
#include "Game/KT1/Core/Move/PathAhead.h"
#include "Game/KT1/Core/Common/Rate.h" // KT1 hook: counts set at 30 steps a second
#include "Game/KT1/Core/Move/Priority.h" // KT1 hook: 03-023 unit priority rules
#include "Game/KT1/Core/Move/LayerTransition.h" // KT1 hook: 03-070 timed layer transition
#include "System/SpringHash.h"
#include "System/SpringMath.h"
#include "System/Threading/ThreadPool.h"
#include "System/Config/ConfigHandler.h"
#include "System/SupComMatch.h"
#include "System/Log/ILog.h"
#include "SupComPushCap.h"
#include "Sim/Misc/GroundBlockingObjectMap.h"
#include "Game/KT1/Host/Field.h" // KT1 hook: movement field

#include "System/Misc/TracyDefs.h"

CR_BIND(KT1::Core::Recoil::Tilt, )
CR_REG_METADATA(KT1::Core::Recoil::Tilt, (CR_MEMBER(rx), CR_MEMBER(rz), CR_MEMBER(vx), CR_MEMBER(vz), CR_MEMBER(fromX), CR_MEMBER(fromZ)))

CR_BIND(KT1::Core::Move::HoverLean::State, )
CR_REG_METADATA(KT1::Core::Move::HoverLean::State, (CR_MEMBER(wobOffX), CR_MEMBER(wobOffZ), CR_MEMBER(wobVelX), CR_MEMBER(wobVelZ), CR_MEMBER(wobTgtX), CR_MEMBER(wobTgtZ), CR_MEMBER(prevVelX), CR_MEMBER(prevVelZ), CR_MEMBER(rng)))

CR_BIND(KT1::Core::Move::GiantWay::Track, )
CR_REG_METADATA(KT1::Core::Move::GiantWay::Track, (CR_MEMBER(goalX), CR_MEMBER(goalZ), CR_MEMBER(budget), CR_MEMBER(spent), CR_MEMBER(ax), CR_MEMBER(az), CR_MEMBER(bx), CR_MEMBER(bz), CR_MEMBER(lastX), CR_MEMBER(lastZ), CR_MEMBER(aimX), CR_MEMBER(aimZ), CR_MEMBER(next), CR_MEMBER(started), CR_MEMBER(aims)))

CR_BIND_DERIVED(CSupComGroundMoveType, CGroundMoveType, (nullptr))
CR_REG_METADATA(CSupComGroundMoveType, (
	CR_MEMBER(baseTurnRate),
	CR_MEMBER(turnAccelFactor),
	CR_MEMBER(turnRadius),
	CR_MEMBER(inPlaceRate),
	CR_MEMBER(wpDip),
	CR_MEMBER(wpDipFrames),
	CR_MEMBER(wpDipUntil),
	CR_MEMBER(wpThrough),
	CR_MEMBER(wpAdvance),
	CR_MEMBER(reorderDip),
	CR_MEMBER(reorderDipFrames),
	CR_MEMBER(dipCap),
	CR_MEMBER(wpCoast),
	CR_MEMBER(wpArriveFrame),
	CR_MEMBER(wpFromCoast),
	CR_MEMBER(settleRate),
	CR_MEMBER(stopSpeed),
	CR_MEMBER(blockedRestart),
	CR_MEMBER(restartDelay),
	CR_MEMBER(blockedSinceMove),
	CR_MEMBER(deadUntil),
	CR_MEMBER(deadGoal),
	CR_MEMBER(reverseDist),
	CR_MEMBER(reverseAngle),
	CR_MEMBER(backTurn),
	CR_MEMBER(backShut),
	CR_MEMBER(backUpDist),
	CR_MEMBER(turnsWide),
	CR_MEMBER(steerForce),
	CR_MEMBER(closedInStep),
	CR_MEMBER(linedUp),
	CR_MEMBER(facingRate),
	CR_MEMBER(travelHeading),
	CR_MEMBER(turnGoCos),
	CR_MEMBER(uprightSink),
	CR_MEMBER(footprintX),
	CR_MEMBER(footprintZ),
	CR_MEMBER(sinkLower),
	CR_MEMBER(hoverHeight),
	CR_MEMBER(waterSpeedFactor),
	CR_MEMBER(floorClearance),
	CR_MEMBER(seabedSwitchDepth),
	CR_MEMBER(onSeabed),
	CR_MEMBER(headingFree),
	CR_MEMBER(recoilTilt),

	CR_MEMBER(scSpeed),
	CR_MEMBER(scPhase),
	CR_MEMBER(scDir),
	CR_MEMBER(scBraking),
	CR_MEMBER(scStopNow),
	CR_MEMBER(scRestart),
	CR_MEMBER(scBlockedFrames),
	CR_MEMBER(scStructFrames),
	CR_MEMBER(scHandoverFrames),
	CR_MEMBER(scPushLen),
	CR_MEMBER(scPushBack),
	CR_MEMBER(scPushStep),
	CR_MEMBER(scRestSince),
	CR_MEMBER(scPushOverlap),
	CR_MEMBER(scPushNext),
	CR_MEMBER(scPushNextKeep),
	CR_MEMBER(scSlideGoal),
	CR_MEMBER(scSlideSide),
	CR_MEMBER(scSlideAt),
	CR_MEMBER(scSlideHalf),
	CR_MEMBER(roomPos),
	CR_MEMBER(roomSince),
	CR_MEMBER(roomSeen),
	CR_MEMBER(roomOff),
	CR_MEMBER(wallPos),
	CR_MEMBER(wallSince),
	CR_MEMBER(wallSeen),
	CR_MEMBER(wallOff),
	CR_MEMBER(scBlockPos),
	CR_MEMBER(scHandoverFrom),
	CR_MEMBER(scYieldFrames),
	CR_MEMBER(scYieldUnit),
	CR_MEMBER(scYielding),
	CR_MEMBER(yieldHome),
	CR_MEMBER(yieldMover),
	CR_MEMBER(yieldReturning),
	CR_MEMBER(contactLift),
	CR_MEMBER(onTerrain),
	CR_MEMBER(onDeck),

	CR_MEMBER(directGoal),
	CR_MEMBER(directCheckFrame),
	CR_MEMBER(directClear),

	CR_MEMBER(stayInWater),
	CR_MEMBER(stayInWaterCapable),
	CR_MEMBER(amphibMoveDef),
	CR_MEMBER(waterMoveDef),
	CR_MEMBER(submarine),
	CR_MEMBER(subOrdered),
	CR_MEMBER(diveDepth),
	CR_MEMBER(diveFrames),
	CR_MEMBER(depthFrom),
	CR_MEMBER(diveFromSub),
	CR_MEMBER(partFrom),
	CR_MEMBER(depthTo),
	CR_MEMBER(depthFrames),
	CR_MEMBER(depthStartFrame),
	CR_MEMBER(holdBestDist),
	CR_MEMBER(holdBestFrame),
	CR_MEMBER(holdBestAlign),
	CR_MEMBER(holdGoal),
	CR_MEMBER(rfPts),
	CR_MEMBER(rfAim),
	CR_MEMBER(rfStillPos),
	CR_MEMBER(rfShortFor),
	CR_MEMBER(rfPathID),
	CR_MEMBER(rfNext),
	CR_MEMBER(rfAimIdx),
	CR_MEMBER(rfAimDist),
	CR_MEMBER(rfRecheckFrame),
	CR_MEMBER(rfStillFrame),
	CR_MEMBER(rfEngineWait),
	CR_MEMBER(rfWaitUntil),
	CR_MEMBER(rfWaits),
	CR_MEMBER(rfRounds),
	CR_MEMBER(rfRequests),
	CR_MEMBER(rfActive),
	CR_MEMBER(rfFresh),
	CR_MEMBER(rfShortSeen),
	CR_MEMBER(rfLastWaited),
	CR_MEMBER(rfWaitShort),
	// saved since the h06_targeting save/load split (train 27): movement state the uninterrupted game keeps
	CR_MEMBER(smoothPts),
	CR_MEMBER(smoothPathID),
	CR_MEMBER(smoothFrame),
	CR_MEMBER(smoothTarget),
	CR_MEMBER(smoothNext),
	CR_MEMBER(smoothReach),
	CR_MEMBER(smoothGoal),
	CR_MEMBER(crowdFrames),
	CR_MEMBER(coveredGoal),
	CR_MEMBER(coverPresses),
	CR_MEMBER(coverTaken),
	CR_MEMBER(coverFor),
	CR_MEMBER(coverCross),
	CR_MEMBER(coverCrossOk),
	CR_MEMBER(coverRound),
	CR_MEMBER(coverRoute),
	CR_MEMBER(coverRouteAt),
	CR_MEMBER(coverHolding),
	CR_MEMBER(coverStopped),
	CR_MEMBER(coverStopTag),
	CR_MEMBER(coverReach),
	CR_MEMBER(coverRecheckFrame),
	CR_MEMBER(scDetourGoal),
	CR_MEMBER(scDetourSide),
	CR_MEMBER(scDetourNear),
	CR_MEMBER(scDetourFar),
	CR_MEMBER(scDetourDir),
	CR_MEMBER(scDetourAim),
	CR_MEMBER(scDetourStage),
	CR_MEMBER(scDetourCheckFrame),
	CR_MEMBER(scDetourPastFrame),
	CR_MEMBER(giantTrack),
	CR_MEMBER(goalRadiusParam),
	CR_MEMBER(gqKey),
	CR_MEMBER(gqDoneKey),
	CR_MEMBER(gqFrame),
	CR_MEMBER(gqBestFrame),
	CR_MEMBER(gqBest),
	CR_MEMBER(gqRoom),
	CR_MEMBER(gqPos),
	CR_MEMBER(gqDir),
	CR_MEMBER(gqWidth),
	CR_MEMBER(gqDepth),
	CR_MEMBER(gqAhead),
	CR_MEMBER(gqHeld),
	CR_MEMBER(gqPlugged),
	CR_MEMBER(gqOpposed),
	CR_MEMBER(gqAside),
	CR_MEMBER(gqStand),
	CR_MEMBER(laneOn),
	CR_MEMBER(lanePt),
	CR_MEMBER(laneDir),
	CR_MEMBER(crossYieldTo),
	CR_MEMBER(crossCap),
	CR_MEMBER(headOnTo),
	CR_MEMBER(standerPlanned),
	CR_MEMBER(standerPlannedFrame),
	CR_MEMBER(yieldSettleFrames),
	CR_MEMBER(yieldInternal),
	CR_IGNORED(dbgEndPos),
	CR_IGNORED(gapMemo),
	CR_IGNORED(gapMemoNext),
	CR_IGNORED(pressedMemo),
	CR_IGNORED(subCatSurface),
	CR_IGNORED(subCatUnder),
	CR_IGNORED(subCatInit),
	CR_IGNORED(scLogTarget),
	CR_IGNORED(coverOpenLog),
	CR_IGNORED(rfScript),
	CR_IGNORED(rfScriptPos),
	// 03-121: appended so the members above keep their saved places
	CR_MEMBER(subSpeedMult),
	// 03-023: derived from the def, never saved
	CR_IGNORED(priorityRole),
	// 03-064: appended so the members above keep their saved places
	CR_MEMBER(hoverLean),
	CR_MEMBER(hoverLeanSlope),
	CR_MEMBER(hoverLeanWobbleFactor),
	CR_MEMBER(hoverLeanWobbleSpeed),
	CR_MEMBER(hoverLeanMaxAccel),
	// save order is append-only: 03-119 seabed members moved here (recheck 03-119 #3)
	// recheck 03-119 #1: appended so the members above keep their saved places
	CR_MEMBER(liftDepth),
	// 03-070, 03-075: timed layer transition, appended so the members above keep their saved places
	CR_MEMBER(layerTransFrames),
	CR_MEMBER(layerChangeOffset),
	CR_MEMBER(layerTransWet),
	CR_MEMBER(layerTransStart),
	CR_MEMBER(layerTransFromY),
	CR_MEMBER(layerTransFromUp),
	CR_MEMBER(followOn),
	CR_MEMBER(followFinal),
	CR_IGNORED(followOwn),
	CR_MEMBER(followAim),
	// 03-023: refreshed only every lag period (KT1Formations::Lags) and read on every tick: without them a loaded pair of units side by
	// side gives way by role, not by slot, until the next one (L21615)
	CR_MEMBER(priorityGroup),
	CR_MEMBER(priorityLead),
	CR_MEMBER(priorityOrder),
	CR_MEMBER(priorityDistance),

	CR_PREALLOC(GetPreallocContainer)
))

static constexpr float NO_STOP = std::numeric_limits<float>::infinity();

// direct steering: how far ahead a straight line to the goal is tested, and how often
// MOV-PAR M-13 (parity plan 3): within about 49 map units, about every 0.7 s, as the original's shortcut (was 128 and 8 frames)
static constexpr float DIRECT_MAX_DIST = 49.0f * SQUARE_SIZE;
static constexpr int DIRECT_CHECK_FRAMES = int(0.69f * GAME_SPEED);

static float CustomParam(const UnitDef* ud, const char* key, float def)
{
	const auto it = ud->customParams.find(key);

	if (it == ud->customParams.end() || it->second.empty())
		return def;

	return std::strtof(it->second.c_str(), nullptr);
}

// 03-023: the role the priority rules fall back on when a pair shares no formation group; as KT1Formations::Start
// (frm_role, else armed front / unarmed support)
static std::uint8_t PriorityRoleOf(const UnitDef* ud)
{
	const auto it = ud->customParams.find("frm_role");
	if (it != ud->customParams.end()) {
		if (it->second == "front") return static_cast<std::uint8_t>(KT1::Core::Move::Role::Front);
		if (it->second == "artillery") return static_cast<std::uint8_t>(KT1::Core::Move::Role::Artillery);
		if (it->second == "support") return static_cast<std::uint8_t>(KT1::Core::Move::Role::Support);
		if (!it->second.empty()) return static_cast<std::uint8_t>(KT1::Core::Move::Role::Other);
	}
	return static_cast<std::uint8_t>((ud->NumWeapons() > 0)? KT1::Core::Move::Role::Front: KT1::Core::Move::Role::Support);
}


// frames a wanted step may stay refused, with the footprint partly on impassable squares, before the engine's
// own ground movement takes over
static constexpr int BLOCKED_HANDOVER_FRAMES = GAME_SPEED;
// frames a wanted step may stay refused by a structure while following a path before the engine's own ground
// movement takes over (Q100; DESIGN), and the longest such handover (it ends once the unit has moved two squares)
static constexpr int STRUCT_HANDOVER_FRAMES = GAME_SPEED / 2;
static constexpr int STRUCT_HANDOVER_TIME = GAME_SPEED * 2;
// frames an idle allied unit must stay in contact in front of a mover before it is asked to make way (PTH-002 R3:
// the yield bound is PLACEHOLDER 30 ticks, and the idle unit still has to clear the mover's way)
static constexpr int YIELD_DELAY_FRAMES = KT1::Core::Rate::Of30(4, GAME_SPEED);
CONFIG(bool, SupComYieldLog).defaultValue(false).description("supcom: log each make-way step of SupComGroundMoveType units (diagnosis; no effect on the game).");
static bool yieldLogSquares = false;

CONFIG(bool, SupComMakeWay).defaultValue(true).description("supcom: SupComGroundMoveType units line up with a gap their own width instead of stopping at its edge, and make way faster (PTH-002, PTH-004); 0 behaves as before.");
static bool MakeWayOn() { static const SupComSimSwitch::Switch on{"SupComMakeWay", true}; return on; }
// pathing fix 2026-11-25 (game docs/engine/PATHING-ROOT-CAUSE.md cause 5): a structure step the engine's footprint refuses is refused
static bool OneFootprintOn() { static const SupComSimSwitch::Switch on{"SupComOneFootprint", true}; return on; }
CONFIG(bool, SupComGoRound).defaultValue(true).description("supcom: an idle unit is never displaced: a mover goes round it where there is a way and otherwise stops (no make-way, no push, no walk-back) (PTH-006 v8 R3, PTH-002 v5 R3a, owner decision 2026-11-24); 0 asks the idle unit to make way, as before.");
static bool GoRoundOn() { static const SupComSimSwitch::Switch on{"SupComGoRound", true}; return on; }
// pathing fix 4 (L11397/L11398: PTH-003-C/E/F pass only with supcompushback=0): with the MOV-021 R1 push back a unit refused at a
// corner loses ground, its next step succeeds and cleared the refusal count, so the corner steering (scBlockedFrames > 0) was
// dropped and it drove into the same corner again. The count now clears only once the unit is a square away from where it was
// refused (switch SupComBlockMemory, default 1)
static bool PushFromMoversOn() { static const SupComSimSwitch::Switch on{"SupComPushFromMovers", true}; return on; }
// pathing fix 6 (L11534: MOV-007-C/D, PTH-004-F, PTH-006-E): the MOV-021 R1 push back is for contact with an object (a unit or a
// structure: MOV-007 v3 edge cases, MEV-25); a step refused by impassable terrain or the map edge is MOV-007 R2/R3 alone (no move,
// speed 0, restart at v_restart), switch SupComTerrainNoPushBack, default 1. A unit pressed against the same obstacle gets one push
// back, not one per refused step: while it is refused again within a square of where it was last refused (SupComBlockMemory) it
// stays put, so a mover at a held gap comes to rest instead of rocking back and forth (switch SupComPushBackOnce, default 1)
static bool TerrainNoPushBackOn() { static const SupComSimSwitch::Switch on{"SupComTerrainNoPushBack", true}; return on; }
static bool PushBackOnceOn() { static const SupComSimSwitch::Switch on{"SupComPushBackOnce", true}; return on; }
// pathing fix 7 (L11551: MOV-007-D still -0.42 on the next step, PTH-004-F/PTH-006-E movers at a held gap never still): a step refused
// by a unit gets no MOV-021 R1 push back either: MOV-007 v3 case D (a parked unit in the way, removed after the first blocked step)
// restarts at v_restart on the next step, and contact between units is MOV-021 R3 separation (R1: no push back for a unit already
// being pushed). The R1 push back is for a structure (MOV-021-A). Switch SupComPushBackStructOnly, default 1
static bool PushBackRecheckOn() { static const SupComSimSwitch::Switch on{"SupComPushBackRecheck", true}; return on; }
static bool PushBackStructOnlyOn() { static const SupComSimSwitch::Switch on{"SupComPushBackStructOnly", true}; return on; }
// pathing fix 7 (L11551 PTH-002-D: a mover went through the footprint of a standing enemy in a one-cell gap and reached the goal):
// MOV-007 v3 R1, space occupied by a unit is blocked. A unit in contact with a standing unit (last collision pass) is refused a step
// towards it; a step away from it or along it is taken (MOV-021 R2: it can leave). Switch SupComStandingBlocks, default 1
static bool StandingKeepHalfOn() { static const SupComSimSwitch::Switch on{"SupComStandingKeepHalf", true}; return on; }
static bool HeadOnSlideOn() { static const SupComSimSwitch::Switch on{"SupComStandingHeadOnSlide", true}; return on; }
static bool StandingSlideOnceOn() { static const SupComSimSwitch::Switch on{"SupComStandingSlideOnce", true}; return on; }
static bool StandingBlocksOn() { static const SupComSimSwitch::Switch on{"SupComStandingBlocks", true}; return on; }
static bool BlockMemoryOn() { static const SupComSimSwitch::Switch on{"SupComBlockMemory", true}; return on; }
// PTH-008-E (f4af72130a, L15219): round a wall row's end the planner (1 x 1 footprint) hugs the end square, and the tank's
// 2 x 2 footprint is refused by it every other frame; a frame that moves reset the count of structure refusals, so the
// handover to the engine's slide (STRUCT_HANDOVER_FRAMES) never came and the order ran out at the corner. With this switch
// the count is kept while the unit stays within a square of where it was refused (switch SupComStructMemory, default 1)
static bool StructMemoryOn() { static const SupComSimSwitch::Switch on{"SupComStructMemory", true}; return on; }
// AI-005-F (L16438, tank 23393 for 65 s at a factory's edge): a unit whose engine footprint already overlaps a structure (it rolled
// off the pad along the factory's side) had every step refused by UpdatePos (the centre square's footprint is on the structure),
// the step away from it too, and the corner search's lines all started on that square, so none was open. A step away from every
// structure it overlaps is taken, and the corner search lets lines leave the start square. Switch SupComStructEscape, default 1
static bool TerrainEscapeOn() { static const SupComSimSwitch::Switch on{"SupComTerrainEscape", true}; return on; }
static bool StructEscapeOn() { static const SupComSimSwitch::Switch on{"SupComStructEscape", true}; return on; }
static bool StructCornerOn() { static const SupComSimSwitch::Switch on{"SupComStructCorner", true}; return on; }
// pathing fix 4: an idle unit is not pushed into another obstacle (game docs/engine/PATHING-ROOT-CAUSE.md, hand-over finding)
static bool IdleNoPushInOn() { static const SupComSimSwitch::Switch on{"SupComIdleNoPushIn", true}; return on; }
// exact reuse of the footprint water line step (AdjustPosToWaterLine); mod option supcomwaterlinememo, default on
static bool WaterLineMemoOn() { static const SupComSimSwitch::Switch on{"SupComWaterLineMemo", true}; return on; }
// per unit id, the last water line step that changed the direction vectors at most. Outside the move type (its size is bounded by CUnit::amtMemBuffer),
// not saved. An entry left by an earlier unit with the same id is harmless: the step is a function of the words and heights only.
// Written in the unit's own step only; one worked out ahead takes it back and gives it in the unit's turn (StepSpans: whole words, no holes).
namespace {
	struct WaterLineMemo { std::uint64_t stamp = 0; SupComWaterLineWords words{}; KT1::Core::Move::WaterLineReuse::Dirs dirs{}; unsigned match = 0; std::uint32_t valid = 0; float x = -1.0f, z = -1.0f; std::uint32_t none = 0; };   // match: another match has other heights
	static_assert(sizeof(WaterLineMemo) == 8 + 4 * (48 + 9 + 5));
	std::vector<WaterLineMemo> waterLineMemos;
}
CONFIG(bool, SupComCornerLog).defaultValue(false).description("supcom: log the corner speed check once a second per unit (diagnosis)");
static bool CornerLog() { static const bool on = configHandler->GetBool("SupComCornerLog"); return on; }
// sideways search for a line that fits through a gap: up to this many elmos either side, in this step (PLACEHOLDER)
static constexpr float LINEUP_MAX = SQUARE_SIZE;
static constexpr float LINEUP_STEP = 0.25f;
// a mover asks an idle unit on its line ahead to make way this many frames of travel before it reaches it, so the
// yield is under way before contact (PTH-002 R3: yield_delay_max 30 ticks; PLACEHOLDER)
static constexpr float YIELD_LOOKAHEAD_FRAMES = KT1::Core::Rate::Of30(20, GAME_SPEED);

CONFIG(bool, SupComPathSmooth).defaultValue(true).description("supcom: 1 (default) makes SupComGroundMoveType units steer to the farthest point of their path they reach in a straight line, on every move (Core/Move/PathAhead.h); 0 follows the 8-direction grid path point by point.");
static bool PathSmoothOn() { static const SupComSimSwitch::Switch on{"SupComPathSmooth", true}; return on; }  // recheck 03-115/03-117 follow-up: synced mod option, not the per-machine setting (desync)
// PARITY: faf-re CAiPathNavigator.cpp:1651-1655: the line is looked at again each 7th tick
static constexpr int SMOOTH_LINE_FRAMES = 7 * GAME_SPEED / 10;
// PARITY: the original's ticks, ten a second (Core/Economy/TickPay.h PAY_TICKS), in our steps
static constexpr int TICK_STEPS = GAME_SPEED / 10;
static_assert(SMOOTH_LINE_FRAMES % TICK_STEPS == 0);   // a unit's looks stay on its own step of the tick
// no point of the path in reach: frames until the next try (PLACEHOLDER)
static constexpr int SMOOTH_RECHECK_FRAMES = KT1::Core::Rate::Of30(8, GAME_SPEED);

CONFIG(bool, SupComExactGoal).defaultValue(true).description("supcom: a SupComGroundMoveType unit's move ends at its goal when its own footprint fits there; the engine widens the arrival radius by the footprint radius whenever its wider move class does not fit (PTH-001-F, PTH-003); 0 widens as before.");
static bool ExactGoalOn() { static const SupComSimSwitch::Switch on{"SupComExactGoal", true}; return on; }  // recheck 03-115/03-117: synced mod option, not the per-machine setting (desync)

CONFIG(bool, SupComCrowdArrive).defaultValue(true).description("supcom: a SupComGroundMoveType unit in a crowd keeps driving to its goal for a while before its order counts as arrived outside the goal radius (the engine ends it when it touches a unit near the goal, or widens the radius while it waits) (PTH-004 A and B); 0 arrives as before.");
static bool CrowdArriveOn() { static const SupComSimSwitch::Switch on{"SupComCrowdArrive", true}; return on; }  // recheck 03-115/03-117: synced mod option, not the per-machine setting (desync)
// the longest an order's early arrivals are held back in all (PLACEHOLDER: under PTH-004's stuck.time plus stuck.recover)
static constexpr int CROWD_MAX_FRAMES = GAME_SPEED * 5;
static bool CrowdStillOn() { static const SupComSimSwitch::Switch on{"SupComCrowdStill", true}; return on; }  // HoldEarlyArrival, ClassifyCoveredGoal (MO3b)

// PTH-008 v4 R4, R4b, R4c, R4e (SF-PTH-8 cases D, D2, D3): a goal covered by standing units. Switch SupComCoveredGoal, default 1
static bool CoveredGoalOn() { static const SupComSimSwitch::Switch on{"SupComCoveredGoal", true}; return on; }
// PTH-008 v5 R4e, PTH-009-E: to a goal whose own place is taken the mover presses on until it has stood still for the original's time.
// Mod option SupComCoverPress (default 1), 0: it stops at the first contact, as at a closed ring round a clear goal
static bool CoverPressesOn() { static const SupComSimSwitch::Switch on{"SupComCoverPress", true}; return on; }
static constexpr int COVERED_NONE = 0;
static constexpr int COVERED_CROSS = 1;
static constexpr int COVERED_STOP = 2;
static constexpr float COVER_NEAR = 2.0f * SQUARE_SIZE;           // DESIGN: a standing unit whose footprint comes this near the goal covers it
static constexpr float COVER_LANE_REACH = 8.0f * SQUARE_SIZE;     // DESIGN: standing units with centres this near the goal can close a lane
static constexpr float COVER_LANE_SHIFT = 1.0f * SQUARE_SIZE;     // DESIGN: a lane may pass this far across itself from the goal (the goal-cell rest point)
static constexpr float COVER_CLEARANCE = 1.0f * SQUARE_SIZE;      // PARITY G0-PTHSLIDE [crowd_on_goal] crossing_clearance 1.0 cell
static constexpr int COVER_RECHECK_FRAMES = KT1::Core::Rate::Of30(15, GAME_SPEED);   // DESIGN: how often a mover in contact near its goal looks at it again
static constexpr float COVER_CONTACT_REACH = 8.0f * SQUARE_SIZE;  // DESIGN: a contact this near the goal is the first contact with its crowd
static constexpr float COVER_CROSS_CLEAR = 0.5f * SQUARE_SIZE;    // DESIGN: the stop beyond the crowd keeps this clear of its footprints
static constexpr float COVER_ROUTE_START = 2.0f * SQUARE_SIZE;    // DESIGN: the way round a crowd to its clear goal is chosen this near its circle
static constexpr float COVER_CROSS_RADIUS = 0.5f * SQUARE_SIZE;   // DESIGN: the arrival radius at that stop
static bool CoverCrossOn() { static const SupComSimSwitch::Switch on{"SupComCoverCross", true}; return on; }
// DESIGN: the lanes tried through the goal, 22.5 degrees apart (a lane is a line, so 8 cover every direction)
static constexpr float COVER_LANES[8][2] = {
	{1.0f, 0.0f}, {0.92387953f, 0.38268343f}, {0.70710678f, 0.70710678f}, {0.38268343f, 0.92387953f},
	{0.0f, 1.0f}, {-0.38268343f, 0.92387953f}, {-0.70710678f, 0.70710678f}, {-0.92387953f, 0.38268343f},
};

// a unit's footprint half extents, elmos: its unit def's footprint (turned with its facing), not the unit's own xsize: a
// mobile unit's own xsize is its move class's, which can be smaller (the crowd tanks are 2x2 squares on a 1x1 move class,
// PTH-008 C and D saw them as 1x1)
static void FootHalf(const CUnit* u, float& hx, float& hz)
{
	const bool turned = ((u->buildFacing & 1) != 0);
	const int dx = turned? u->unitDef->zsize: u->unitDef->xsize;
	const int dz = turned? u->unitDef->xsize: u->unitDef->zsize;
	hx = std::max(u->xsize, dx) * SQUARE_SIZE * 0.5f;
	hz = std::max(u->zsize, dz) * SQUARE_SIZE * 0.5f;
}

static float CrowdHalfWidth(const CUnit* u) { return std::max(u->xsize, u->zsize) * SQUARE_SIZE * 0.5f; }

CONFIG(bool, SupComGapQueue).defaultValue(true).description("supcom: at a gap their own width, SupComGroundMoveType units pass one at a time in the order they arrive: each keeps a footprint of room behind the unit queued before it instead of pushing in beside it (PTH-002 R2, case A; PTH-004-A); 0 crowds the gap as before.");
static bool GapQueueOn() { static const SupComSimSwitch::Switch on{"SupComGapQueue", true}; return on; }  // recheck 03-115/03-117: synced mod option, not the per-machine setting (desync)

// PTH-002 v8 R9: of two movers crossing, the second to arrive slows and lets the first by, whatever their weights
static bool CrossYieldOn() { static const SupComSimSwitch::Switch on{"SupComCrossYield", true}; return on; }
// one that is through before the other can be there does not give way (KT1::Core::Move::CrossesFirst)
static bool CrossFirstOn() { static const SupComSimSwitch::Switch on{"SupComCrossFirst", true}; return on; }
static constexpr float CROSS_MAX_COS = 0.71f;               // DESIGN: headings 45 to 135 degrees apart cross
static constexpr float CROSS_MARGIN = SQUARE_SIZE * 0.25f;  // DESIGN: elmos beyond the two half footprints
static constexpr float CROSS_LOOK = SQUARE_SIZE * 2.0f;     // DESIGN: how far before the conflict the second one starts to give way
static constexpr float CROSS_CREEP = 0.1f;                  // DESIGN: of top speed, the slowest it is held to
// a unit behind another one driving its way brakes for it (KT1::Core::Move::BehindCap)
static bool BrakeBehindOn() { static const SupComSimSwitch::Switch on{"SupComBrakeBehind", true}; return on; }
// a mover that is pushed aside still counts as one that drives (GiveWayAmong)
static bool ShovedDrivesOn() { static const SupComSimSwitch::Switch on{"SupComShovedDrives", true}; return on; }
static constexpr float HEAD_ON_KEEP = 0.25f;                // DESIGN: of top speed, what the one that keeps its line brakes to (faster than SupComMover's limit, so the other still sees a mover)

CONFIG(bool, SupComYieldFine).defaultValue(true).description("supcom: a SupComGroundMoveType unit asked to make way looks for its spot in half-footprint steps and goes to the nearest free one off the mover's route, instead of whole-footprint steps that took a large unit 80 to 100 elmos from the goal it had arrived at (path audit 2026-11-23, t4_land_mega_x group); 0 steps by whole footprints as before.");
static bool YieldFineOn() { static const SupComSimSwitch::Switch on{"SupComYieldFine", true}; return on; }
CONFIG(bool, SupComYieldReturn).defaultValue(false).description("supcom: an idle SupComGroundMoveType unit that made way for a mover (PTH-002 R3) goes back to its place once the mover has settled (R3a, pending the reference capture); 0 stays where it stepped to, as before.");
static bool YieldReturnOn() { static const SupComSimSwitch::Switch on{"SupComYieldReturn", false}; return on; }
static constexpr int YIELD_RETURN_DELAY_FRAMES = KT1::Core::Move::YieldReturnSteps(GAME_SPEED);   // PTH-002 v2 traffic.return_delay_max default 30 ticks of 0.1 s: the mover has been at rest this long
CONFIG(bool, SupComTurnGo).defaultValue(true).description("supcom: SupComGroundMoveType units with customParams.supcom_reverse_dist reverse to a goal behind them within that distance (else drive forwards), and units with customParams.supcom_turn_go_angle turn on the spot from rest until their heading is within that angle of their way before they move off; 0 (or no keys) keeps the engine's own reverse choice and moves off while turning, as before.");
static bool TurnGoOn() { static const SupComSimSwitch::Switch on{"SupComTurnGo", true}; return on; }  // recheck 03-115/03-117 follow-up: synced mod option, not the per-machine setting (desync)
// a unit joins the queue this far before the gap along its axis, elmos (PLACEHOLDER: SF-PTH-002 counts arrival 2 cells
// before the wall face, 2.5 cells from the gap's centre)
static constexpr float GAPQ_REACH = SQUARE_SIZE * 5.0f;
static constexpr int GAPQ_SCAN_EVERY = KT1::Core::Rate::Of30(8, GAME_SPEED);   // DESIGN: frames between looks along the way, spread over the units (cost)
// room kept between the footprints of queued units, elmos (PLACEHOLDER: none; the engine's collisions keep footprints
// apart, PTH-002-F measured at most 0.03 of a footprint of overlap)
static constexpr float GAPQ_MARGIN = 0.0f;
// a unit ahead neither held by the queue nor any nearer the gap for this long is passed over, frames (PLACEHOLDER)
static constexpr int GAPQ_STALL_FRAMES = GAME_SPEED;
// room beyond the stopping distance before a unit held by the queue drives again, elmos (PLACEHOLDER)
static constexpr float GAPQ_RESUME = 1.0f;
// the gap's mouth: the point on its line that units off the line steer to first, footprints before its centre (PLACEHOLDER)
static constexpr float GAPQ_MOUTH = 2.0f;
// SupComGapPlugged: the path still leads through a plugged gap when its waypoint is within this of it. DESIGN
static constexpr float GAPQ_PLUG_WAYPOINT = SQUARE_SIZE * 4.0f;
static bool GapPluggedOn() { static const SupComSimSwitch::Switch on{"SupComGapPlugged", true}; return on; }
// SupComGapQueueStructures (PTH-009 v2 R2, R3, cases B and C): a gap between structures where only one unit's engine footprint fits is
// queued too, with that footprint (not the narrower profile box) as the room each unit takes
// the width a unit takes in such a gap: its def's footprint. The unit's own xsize is one square for a small tank (L17577),
// at which every 3-square gap looks wide enough for two. DESIGN
static float StructGapWidth(const CUnit* u) { return std::max(u->unitDef->xsize, u->unitDef->zsize) * SQUARE_SIZE; }
static bool StructGapOn() { static const SupComSimSwitch::Switch on{"SupComGapQueueStructures", true}; return on; }
static constexpr int SGAP_MAX_LENGTH = 24;          // DESIGN: squares; a longer passage is a corridor, not a gap
static constexpr int SGAP_SCAN_EVERY = KT1::Core::Rate::Of30(8, GAME_SPEED);           // DESIGN: frames between looks ahead, spread over the units (cost)
static constexpr float SGAP_LOOK = SQUARE_SIZE * 15.0f;  // DESIGN: how far along its way a unit looks for such a gap
static constexpr float SGAP_JOIN = 4.0f;            // DESIGN: unit widths before the gap's mouth where its queue starts
// SupComGapOpposed (PTH-002-B): a unit waiting at a gap in the terrain for a mover the other way does not count as stuck
static bool GapNearestOn() { static const SupComSimSwitch::Switch on{"SupComGapNearest", true}; return on; }   // the queue at a gap in terrain goes by the way left
// a gap in terrain on the way a unit really drives is queued for too, and all who come to it take its middle as its place (PTH-002-A, L22214)
// The queue then starts at KT1::Core::Move::GapQueueReach; at five squares it gained nothing over seeds (L22279 to L22288)
static bool GapRouteOn() { static const SupComSimSwitch::Switch on{"SupComGapRoute", true}; return on; }
// two groups that meet at a gap in terrain take turns (KT1::Core::Move::WaitsItsTurn), the ones that wait GAPT_HOLD widths before it
static bool GapTurnsOn() { static const SupComSimSwitch::Switch on{"SupComGapTurns", true}; return on; }
// the ones that wait stand beside the lane (KT1::Core::Move::StandBeside)
static bool GapAsideOn() { static const SupComSimSwitch::Switch on{"SupComGapAside", true}; return on; }
// each in a place of its own there (KT1::Core::Move::FreeStand)
static bool StandFreeOn() { static const SupComSimSwitch::Switch on{"SupComStandFree", true}; return on; }
// two groups that meet in a corridor take a side each (KT1::Core::Move::LaneSide)
static bool CorridorLanesOn() { static const SupComSimSwitch::Switch on{"SupComCorridorLanes", true}; return on; }
static constexpr float GAPT_HOLD = 2.5f;            // DESIGN: widths before the gap's middle
static constexpr float GAPT_INSIDE = 2.0f;          // DESIGN: widths either side of the middle that count as inside
static constexpr int GAPT_TURN = GAME_SPEED * 3;    // DESIGN: the longest the first of one side waits while the other side goes on
static constexpr int GAPT_LOST = GAME_SPEED * 10;   // DESIGN: one no nearer the gap for this long and not held has no turn to wait for
static bool GapOpposedOn() { static const SupComSimSwitch::Switch on{"SupComGapOpposed", true}; return on; }
static constexpr int SGAP_WAIT_MAX = GAME_SPEED * 90;   // DESIGN: queued at such a gap this long without getting nearer, it may give up (a column of 20 the other way held one up for over 40 s, L17618)
static constexpr float SGAP_MARGIN = 2.0f;          // DESIGN: elmos between queued units beyond their width
// the room the straight line of a unit with the waypoint dip keeps on each side of the footprint, elmos (PLACEHOLDER: one square)
static constexpr float SMOOTH_CLEARANCE = SQUARE_SIZE * 1.0f;
// MOV-PAR M-3 (parity plan 3): in a turn a unit drives at this share of the speed its turn rate allows on the circle through its
// target (near the original's half)
static constexpr float TURN_CIRCLE_SHARE = 0.49f;
// MOV-PAR M-4 (parity plan 3): the reverse rules, near the original's
static constexpr float BACKUP_DEPTHS = 2.9f;        // default back-up distance, footprint depths
static constexpr float BACKUP_MIN = 5.9f * SQUARE_SIZE; // and at least this (elmos; the original's land units carry about 6 map units)
// MOV-PAR M-11 (parity plan 3): hover defaults, near the original's
static constexpr float HOVER_HEIGHT_DEFAULT = 0.24f * SQUARE_SIZE;   // elmos above the floor (terrain or water)
CONFIG(bool, SupComParityReverse).defaultValue(true).description("supcom: MOV-PAR M-4: units without supcom_reverse_angle back up to nearby goals behind them, turn forward for distant goals and back out of blocked turns. Start backing only below half speed. 0: the older supcom_reverse_dist rules.");
static bool ParityReverseOn() { static const SupComSimSwitch::Switch on{"SupComParityReverse", true}; return on; }

CONFIG(bool, SupComDirectCost).defaultValue(true).description("supcom: a straight line to the goal is driven directly only if no square on it is slower than open ground (PTH-001-D: costly areas are left to the path); 0 checks only impassable squares, as before.");
static bool DirectCostOn() { static const SupComSimSwitch::Switch on{"SupComDirectCost", true}; return on; }  // recheck 03-115/03-117 follow-up: synced mod option, not the per-machine setting (desync)
CONFIG(bool, SupComLaneLog).defaultValue(false).description("supcom: one [SupComLane] line per frame for each SupComGroundMoveType unit with a move under way: its wanted heading, the corridor lane it keeps, and whom it gives way to (diagnosis; no effect on the game).");
static bool LaneLog() { static const bool on = configHandler->GetBool("SupComLaneLog"); return on; }
static bool YieldLog() { static const bool on = configHandler->GetBool("SupComYieldLog"); return on; }
// L20192 proof: one [SupComCover] line per frame for an active mover within COVER_CONTACT_REACH of its goal, and one per
// classification (diagnosis; no effect on the game)
CONFIG(bool, SupComCoverLog).defaultValue(false).description("supcom: log the covered-goal classification, recheck, crowd-obstacle, standing contact and stop decision of SupComGroundMoveType units near their goal (diagnosis; no effect on the game).");
static bool CoverLog() { static const bool on = configHandler->GetBool("SupComCoverLog"); return on; }

// a spot made way to: up to this many footprints ahead along the mover's direction and to either side
static constexpr int YIELD_STEPS_AHEAD = 6;
static constexpr int YIELD_STEPS_SIDE = 4;
// elmos of float rounding a footprint edge may lie across a square boundary, across the heading
static constexpr float FOOTPRINT_SIDE_EPS = 0.01f;

bool CSupComGroundMoveType::IsWantedBy(const UnitDef* ud)
{
	const auto it = ud->customParams.find("supcom_move");
	return (it != ud->customParams.end() && it->second == "1");
}

// 03-023: KT1Formations::Lags feeds each capped member its live group, lead, slot order and lag to the lead
void CSupComGroundMoveType::SetFormationPriority(int group, int lead, int order, float distance)
{
	priorityGroup = group;
	priorityLead = lead;
	priorityOrder = order;
	priorityDistance = distance;
}

// 03-023: the role cache is CR_IGNORED; a savegame load constructs through the null-owner bind, so the ctor body never ran
void CSupComGroundMoveType::RefreshPriorityRole()
{
	if (owner != nullptr && owner->unitDef != nullptr)
		priorityRole = PriorityRoleOf(owner->unitDef);
}

CSupComGroundMoveType::CSupComGroundMoveType(CUnit* owner): CGroundMoveType(owner)
{
	// creg
	if (owner == nullptr)
		return;

	const UnitDef* ud = owner->unitDef;
	const MoveDef* md = owner->moveDef;

	// 03-023: the role the priority rules use when no live formation group is shared
	priorityRole = PriorityRoleOf(ud);

	// the base class has set turnRate, turnAccel, accRate and decRate from the unit definition
	baseTurnRate = turnRate;
	// MOV-PAR M-3 (parity plan 3): no turn inertia, the full turn rate from the first frame (was 0.333 of it per frame, 0.033 for
	// ships); supcom_turn_accel (a share of the turn rate per frame) keeps a ramp for a def that wants one
	turnAccelFactor = std::min(1.0f, std::clamp(CustomParam(ud, "supcom_turn_accel", 1.0f), 0.001f, 1.0f) * (30.0f / GAME_SPEED));   // KT1 lint: allow frame-literal the share is of a frame of 30
	turnAccel = turnRate * turnAccelFactor;

	// per second -> per frame; a missing settle means constant braking to rest
	settleRate = std::max(1e-6f, CustomParam(ud, "supcom_settle_rate", 1e6f)) / GAME_SPEED;
	stopSpeed = std::max(0.0f, CustomParam(ud, "supcom_stop_speed", 0.0f)) / GAME_SPEED;
	blockedRestart = std::max(0.0f, CustomParam(ud, "supcom_blocked_restart", 0.0f));
	restartDelay = int(std::max(0.0f, CustomParam(ud, "supcom_blocked_restart_delay", 0.0f)) * GAME_SPEED + 0.5f);
	// SupComTurnGo: reverse distance (elmos; 0 = the engine's own choice) and the move-off angle (degrees; 0 = off)
	reverseDist = std::max(0.0f, CustomParam(ud, "supcom_reverse_dist", 0.0f));
	goalRadiusParam = CustomParam(ud, "supcom_goal_radius", -1.0f);
	// MOV-005 R5 (supcom_reverse_angle with supcom_reverse_dist): a goal behind, within the distance and at least the angle off the
	// heading, is reached backwards, rear first (the engine's own reverse choice given these two thresholds, which also turns the
	// heading); any other goal behind: back up while the front turns towards it, brake once it is within a right angle, drive on
	reverseAngle = std::clamp(CustomParam(ud, "supcom_reverse_angle", 0.0f), 0.0f, 180.0f);

	{
		const float a = CustomParam(ud, "supcom_turn_go_angle", 0.0f);
		turnGoCos = (a > 0.0f && a < 180.0f)? math::cos(a * math::DEG_TO_RAD): 2.0f;
	}
	uprightSink = std::max(0.0f, CustomParam(ud, "supcom_upright_sink", 0.24f)); // near the original: an upright unit sinks a quarter of the corner spread unless the unit says otherwise (03-076/078)
	turnRadius = std::max(0.0f, CustomParam(ud, "supcom_turn_radius", 0.0f));
	turnsWide = KT1::Core::Move::TurnsWide(turnRadius / SQUARE_SIZE, ud->turnRate * GAME_SPEED * (360.0f / SPRING_CIRCLE_DIVS));
	inPlaceRate = std::max(0.0f, CustomParam(ud, "supcom_turn_in_place_rate", 0.0f)) * (SPRING_CIRCLE_DIVS / 360.0f) / GAME_SPEED;
	// MOV-020 R3: moving on to a new point while driving, the speed dips to this fraction of the top speed for this many frames, then
	// the unit accelerates again at its own rate (0 or no keys: no dip)
	wpDip = std::clamp(CustomParam(ud, "supcom_wp_dip", 0.0f), 0.0f, 1.0f);
	wpDipFrames = KT1::Core::Rate::Of30(std::max(0, int(CustomParam(ud, "supcom_wp_dip_frames", 0.0f))), GAME_SPEED);
	// MOV-020 R7: a replacing order while driving dips the speed to this fraction for this many frames (0 or no keys: none)
	reorderDip = std::clamp(CustomParam(ud, "supcom_reorder_dip", 0.0f), 0.0f, 1.0f);
	reorderDipFrames = KT1::Core::Rate::Of30(std::max(0, int(CustomParam(ud, "supcom_reorder_dip_frames", 0.0f))), GAME_SPEED);
	footprintX = std::max(0.0f, CustomParam(ud, "supcom_footprint_x", md->xsize * SQUARE_SIZE));
	footprintZ = std::max(0.0f, CustomParam(ud, "supcom_footprint_z", md->zsize * SQUARE_SIZE));
	backUpDist = KT1::Core::Move::BackUpDistance(CustomParam(ud, "supcom_backup_distance", -1.0f), reverseDist, std::max(BACKUP_DEPTHS * footprintZ, BACKUP_MIN));
	sinkLower = (CustomParam(ud, "supcom_sink_lower", 0.0f) != 0.0f);
	// MOV-PAR M-11: a hover unit rides HOVER_HEIGHT_DEFAULT above the floor when its def gives no height (was the stock waterline)
	{
		const bool hoverClass = (md->speedModClass == MoveDef::Hover);
		hoverHeight = std::max(0.0f, CustomParam(ud, "supcom_hover_height", hoverClass? HOVER_HEIGHT_DEFAULT: 0.0f));
		// hover lean + wobble (03-064) stay off, whatever the def's supcom_banking_slope and supcom_wobble_* say. Owner 2026-12-26,
		// over the original: units that hover above the ground do not bob, sway or list; only the ground's slope tilts them.
		hoverLeanSlope = 0.0f;
		hoverLeanWobbleFactor = 0.0f;
		hoverLeanWobbleSpeed = 0.0f;
		hoverLeanMaxAccel = ud->maxAcc;
		hoverLean.rng = 0x9E3779B9u + unsigned(owner->id) * 2654435761u;
		// PARITY: CAiPathSpline.cpp:141-142 sideways grip of every surface unit, map units per second squared; none given: its acceleration
		const float grip = CustomParam(ud, "supcom_max_steer_force", 0.0f) * SQUARE_SIZE / (GAME_SPEED * GAME_SPEED);
		steerForce = KT1::Core::Move::SideGrip(grip, ud->maxAcc);
		// MOV-PAR M-11: the body yaws at this rate (deg/s) while the path turns at the def's turn rate (0: one heading for both)
		const float facing = CustomParam(ud, "supcom_turn_facing_rate", 0.0f);
		facingRate = (hoverClass && facing > 0.0f)? (facing * (SPRING_CIRCLE_DIVS / 360.0f) / GAME_SPEED): 0.0f;
		travelHeading = owner->heading;
	}
	waterSpeedFactor = std::max(0.01f, CustomParam(ud, "supcom_water_speed_factor", 1.0f));
	floorClearance = std::max(0.0f, CustomParam(ud, "supcom_floor_clearance", 0.0f));
	seabedSwitchDepth = std::max(0.0f, CustomParam(ud, "supcom_seabed_switch_depth", 0.0f));
	// 03-070, 03-075: seconds of blend between the land and water heights (0 = snap) and the flip point's shift (elmos)
	layerTransFrames = std::max(0, int(CustomParam(ud, "supcom_layer_transition_time", 0.0f) * GAME_SPEED + 0.5f));
	layerChangeOffset = KT1::Core::Move::LayerTransition::ChangeOffset(md->speedModClass == MoveDef::Hover,
		ud->customParams.find("supcom_layer_change_offset") != ud->customParams.end(),
		CustomParam(ud, "supcom_layer_change_offset", 0.0f), seabedSwitchDepth); // DS-000127

	// submarine: depth in elmos, dive time in seconds
	submarine = (CustomParam(ud, "supcom_submarine", 0.0f) != 0.0f);
	diveDepth = std::max(0.0f, CustomParam(ud, "supcom_dive_depth", 0.0f));
	diveFrames = std::max(1.0f, CustomParam(ud, "supcom_dive_time", 0.0f) * GAME_SPEED);
	// 03-121: the submerged top-speed fraction (1 for every unit without the key); never zero or negative
	subSpeedMult = std::max(0.01f, CustomParam(ud, "supcom_sub_speed_mult", 1.0f));
	// MOV-011 v5: built or spawned, the definition alone sets the start layer; no dive runs, so the depth is full at once
	subOrdered = submarine && CustomParam(ud, "supcom_start_submerged", 0.0f) != 0.0f;
	depthFrom = depthTo = (subOrdered? diveDepth: 0.0f);
	depthStartFrame = gs->frameNum;

	// stay-in-water toggle (03-120): supcom_stay_in_water="1" and supcom_water_movedef naming a water-only move
	// def, of its own size. PARITY (faf-re resource/blueprints/RUnitBlueprint.cpp:602-619; row MO5a): a second motion type
	// picks its own path footprint. The human default is issued at UnitFinished, using the final position.
	{
		const auto stayIt = ud->customParams.find("supcom_stay_in_water");
		const auto waterIt = ud->customParams.find("supcom_water_movedef");
		if (stayIt != ud->customParams.end() && stayIt->second == "1"
				&& waterIt != ud->customParams.end() && !waterIt->second.empty()) {
			MoveDef* waterMd = moveDefHandler.GetMoveDefByName(waterIt->second);
			if (waterMd != nullptr && waterMd->speedModClass == MoveDef::Ship && md->speedModClass == MoveDef::Hover) {
				amphibMoveDef = owner->moveDef;
				waterMoveDef = waterMd;
				stayInWaterCapable = true;
			}
		}
	}
}


void CSupComGroundMoveType::ResetForNewOrder()
{
	scBraking = false;
	closedInStep = false;
	coverRecheckFrame = -1;
	coverReach = 0.0f;
	coverRoute.clear();
	coverStopped = false;
	scStopNow = false;
	backTurn = false;   // the previous goal's three-point turn cannot veto a new straight reverse
	backShut = false;
	scBlockedFrames = 0;
	scRestart = false;  // recheck 03-113: a fresh order accelerates from rest, not at a pending restart speed
	smoothPathID = 0;
	smoothFrame = -1;
	smoothPts.clear();
	standerPlanned = -1;
	crowdFrames = 0;
	coverTaken = (coveredGoal == COVERED_STOP && coverPresses);
	holdBestDist = -1.0f;
	gqKey = -1;
	gqDoneKey = -1;
	gqFrame = -1;
	gqAhead = false;
	gqHeld = false;
	RouteReset();

	// a new order during braking or the settle replaces it
	if (scSpeed > 0.0f)
		scPhase = PHASE_DRIVE;

	// MOV-020 R3: on to a new point while driving: the speed dip
	if (wpDip > 0.0f && wpDipFrames > 0 && scSpeed > 0.0f && wpAdvance) {
		wpDipUntil = gs->frameNum + wpDipFrames; dipCap = wpDip;
		scSpeed = std::min(scSpeed, wpDip * maxSpeed);
		wpThrough = true;
	} else if (!wpFromCoast) {
		wpThrough = false;
	}

	// MOV-020 R7: a replacing order (not an advance) while driving: the reorder dip
	if (!wpAdvance && !wpFromCoast && reorderDip > 0.0f && reorderDipFrames > 0 && scSpeed > 0.0f) {
		scSpeed = std::min(scSpeed, reorderDip * maxSpeed);
		wpDipUntil = gs->frameNum + reorderDipFrames;
		dipCap = reorderDip;
	}
}

// whether any object stands on these squares
static bool AnyObjectOn(const KT1::Core::Move::SquareBox& b)
{
	for (int z = b.z0; z <= b.z1; z++) {
		for (int x = b.x0; x <= b.x1; x++) {
			if (groundBlockingObjectMap.GetCellUnsafeConst(z * mapDims.mapx + x).size() != 0)
				return true;
		}
	}
	return false;
}

bool CSupComGroundMoveType::FootprintFitsAt(const float3& pos, KT1::Core::Move::FootSeen* seen) const
{
	using KT1::Core::Move::AnyNew;
	using KT1::Core::Move::SquareBox;
	SquareBox ground;
	if (!FootprintBox(pos, ground) || AnyNew(ground, (seen != nullptr && seen->any)? &seen->ground: nullptr, [&](const SquareBox& b) { return SquaresImpassable(b); }))
		return false;

	// no structure under the footprint (the facing at the goal is not known: the larger side both ways)
	const float h = std::max(footprintX, footprintZ) * 0.5f - FOOTPRINT_SIDE_EPS;
	const int sx0 = std::clamp(int((pos.x - h) / SQUARE_SIZE), 0, mapDims.mapxm1);
	const int sz0 = std::clamp(int((pos.z - h) / SQUARE_SIZE), 0, mapDims.mapym1);
	const int sx1 = std::clamp(std::max(sx0, int(math::ceil((pos.x + h) / SQUARE_SIZE)) - 1), 0, mapDims.mapxm1);
	const int sz1 = std::clamp(std::max(sz0, int(math::ceil((pos.z + h) / SQUARE_SIZE)) - 1), 0, mapDims.mapym1);

	if (seen != nullptr) {
		const SquareBox under{sx0, sz0, sx1, sz1};
		const bool same = seen->any && under == seen->under;
		// only empty squares are not looked at again: whether an object blocks also goes by the height at the box's middle, below
		if (!same)
			seen->bare = !AnyNew(under, (seen->any && seen->bare)? &seen->under: nullptr, AnyObjectOn);
		seen->any = true;
		seen->ground = ground;
		seen->under = under;
		if (same || seen->bare)
			return true;
	}

	MoveTypes::CheckCollisionQuery collisionQuery(owner);
	collisionQuery.UpdateElevationForPos(int2{(sx0 + sx1) / 2, (sz0 + sz1) / 2});

	// the calling thread's visit counters: the move workers call this (LineOpen, from SmoothedWaypoint in SetWaypointDir), and
	// thread 0's counters there raced the main thread's and each other's (an object marked by another thread was skipped:
	// a structure missed on one client and not another)
	return ((CMoveMath::RangeIsBlocked(sx0, sx1, sz0, sz1, &collisionQuery, ThreadPool::GetThreadNum()) & CMoveMath::BLOCK_STRUCTURE) == 0);
}

bool CSupComGroundMoveType::ExactGoalEnabled() { return ExactGoalOn(); }

// PTH-002-G. Switch SupComNudgesCount, default 1 (0: only a unit's own speed counts as movement for the order's clock)
bool CSupComGroundMoveType::NudgesCount() { static const SupComSimSwitch::Switch on{"SupComNudgesCount", true}; return on; }
// PTH-002-E. Switch SupComTrafficWaits, default 1 (a friend driving just ahead stops the clocks that end a unit's order)
bool CSupComGroundMoveType::TrafficWaits() { static const SupComSimSwitch::Switch on{"SupComTrafficWaits", true}; return on; }
// pr-move-107. Switch SupComRestClock, default 1 (0: an order also ends after 5 s within 8 elmos, though the unit still changes its place)
bool CSupComGroundMoveType::RestClock() { static const SupComSimSwitch::Switch on{"SupComRestClock", true}; return on; }
bool CSupComGroundMoveType::MovedLately() const { return KT1::Core::Move::MovedLately(stillFrames, GAME_SPEED); }

void CSupComGroundMoveType::ExactGoalRadius()
{
	// supcom_goal_radius: a plain move order (the command AI's default radius, one square or less) to ground the footprint fits
	// on ends within this radius of the ordered point (no footprint widening); orders with a wider radius (build range, guard) keep theirs
	const bool customRadius = goalRadiusParam >= 0.0f && goalRadius <= SQUARE_SIZE;
	// a point within the radius already, but in the next cell, is driven to (ShortMoveRadius); not for a step aside or a formation place
	static const SupComSimSwitch::Switch shortMoves{"SupComShortMove", true};
	const float shortRadius = (shortMoves && !yieldInternal && !useRawMovement)? KT1::Core::Move::ShortMoveRadius(goalPos.SqDistance2D(owner->pos), goalRadius,
		KT1::Core::Move::LeavesCell(owner->pos.x, owner->pos.z, goalPos.x, goalPos.z, SQUARE_SIZE), SQUARE_SIZE): goalRadius;
	if (!customRadius && shortRadius == goalRadius && !(ExactGoalOn() && extraRadius > 0.0f)) return;
	if (!FootprintFitsAt(goalPos)) return;

	goalRadius = customRadius? goalRadiusParam: shortRadius;
	extraRadius = 0.0f;
	const auto check = KT1::Core::Move::CheckTighterGoal(goalPos.SqDistance2D(owner->pos), goalRadius, atGoal, useRawMovement);
	atGoal = check.arrived;
	if (check.requestPath) {
		// StartMoving returned before refreshing the path, possibly leaving a previous order's waypoints.
		ReRequestPath(true);
		bestReattemptedLastWaypointDist = std::numeric_limits<float>::infinity();
	}
}

void CSupComGroundMoveType::PushLuaState(lua_State* L) const
{
	LuaPushNamedNumber(L, "supcomGoalRadius", goalRadius);
	LuaPushNamedNumber(L, "supcomExtraRadius", extraRadius);
	LuaPushNamedNumber(L, "supcomGoalRadiusParam", goalRadiusParam);
	LuaPushNamedBool(L, "supcomAtGoal", atGoal);
	LuaPushNamedBool(L, "supcomGapAhead", gqAhead);
	LuaPushNamedBool(L, "supcomGapHeld", gqHeld);
	LuaPushNamedNumber(L, "supcomGapRoom", gqRoom);
	LuaPushNamedNumber(L, "supcomCrowdFrames", crowdFrames);
	LuaPushNamedNumber(L, "supcomStructFrames", scStructFrames);
	// SupComRouteFollow (PTH-007 v2, PTH-002 v7 R9-R13): the follower's counters (cases PTH-002-K..R, PTH-007-A..I)
	LuaPushNamedBool(L, "supcomRouteOn", RouteFollowOn() && rfActive);
	LuaPushNamedNumber(L, "supcomRouteWaits", rfWaits);
	LuaPushNamedNumber(L, "supcomRouteRounds", rfRounds);
	LuaPushNamedNumber(L, "supcomRouteRequests", rfRequests);
	LuaPushNamedNumber(L, "supcomRouteNext", rfNext);
	LuaPushNamedNumber(L, "supcomRouteAimIndex", rfAimIdx);
	LuaPushNamedNumber(L, "supcomRoutePoints", int(rfPts.size()));
	LuaPushNamedNumber(L, "supcomRouteWaitUntil", rfWaitUntil);
	LuaPushNamedNumber(L, "supcomRouteAimX", rfAim.x);
	LuaPushNamedNumber(L, "supcomRouteAimZ", rfAim.z);
}

// KT1 hook: bug 32. Use the existing saved, private unit parameters.
// A pre-trial save has no marker and continues its original move.
static constexpr char RETURN_PAD[] = "kt1_pad_return";

static bool RearPadRoomOn()
{
	static const SupComSimSwitch::Switch on{"SupComRearFactoryRoom", true};
	return on;
}

// KT1 hook: bug 32. Both arguments are live entries of unitHandler.
// The saved active list appends births and erases in place, including
// immediate ID reuse. A new factory cannot precede the old product.
static bool ValidReturnPad(const CUnit* f, const CUnit* product)
{
	return f != nullptr && f->immobile && !f->beingBuilt && !f->isDead && f->unitDef->IsFactoryUnit()
		&& KT1::Core::Move::EarlierPad(gs->frameNum, f->creationFrame, product->creationFrame, unitHandler.GetActiveUnits(), f, product);
}

static int ReturnPad(const CUnit* u)
{
	if (u == nullptr || u->unitDef == nullptr || !u->unitDef->IsMobileBuilderUnit() || !RearPadRoomOn())
		return -1;
	const float id = KT1::Doors::ParamOf(*u, RETURN_PAD, -1.0f);
	return (id >= 0 && id < MAX_UNITS && id == float(int(id))) ? int(id) : -1;
}

static void SetReturnPad(CUnit* u, int id)
{
	if (id >= 0 || ReturnPad(u) >= 0)
		KT1::Doors::Param(*u, RETURN_PAD, float(id), LuaRulesParams::RULESPARAMLOS_PRIVATE);
}

void CSupComGroundMoveType::StartMovingRaw(const float3 moveGoalPos, float moveGoalRadius)
{
	SetReturnPad(owner, -1);
	KT1::Core::Move::CrowdTouch(owner->id); // KT1 hook: march cost
	KT1::SettleApi::MoveStarts(*owner); // KT1 hook: Settle, its body comes up first
	// MOV-020 R3: an advance moves on from a point the unit has (nearly) reached; a new order from elsewhere is no advance
	// after a coast (the dip already taken at the soft stop) the next order is no second advance
	wpFromCoast = wpCoast;
	wpAdvance = !wpCoast && ((owner->pos - goalPos) * XZVector).Length2D() <= 2.0f * SQUARE_SIZE;
	wpCoast = false;
	CGroundMoveType::StartMovingRaw(moveGoalPos, moveGoalRadius);
	ExactGoalRadius();
	ResetForNewOrder();
	ClassifyCoveredGoal(goalPos);
	coverCrossOk = false;   // a raw move is not taken through a covered goal
	coverTaken = false;     // the reset above read the last order's goal
	followOn = false;
	followFinal = false;
}

void CSupComGroundMoveType::StartFollowing(const float3& goal, float radius)
{
	// no path of its own: the old one is given back
	for (unsigned int* id: {&nextPathId, &pathID}) {
		if (*id != 0)
			pathManager->DeletePath(*id, true);
		*id = 0;
	}
	StartMovingRaw(goal, radius);
	yieldMover = -1;
	yieldReturning = false;
	followOn = true;
	followAim = goalPos;
}

void CSupComGroundMoveType::FollowOwnPath()
{
	if (progressState != Active)
		return;
	// no new order: the speed goes on, with no dip
	const float speed = scSpeed;
	const float cap = dipCap;
	const int dipUntil = wpDipUntil;
	followOwn = true;
	StartMoving(goalPos, goalRadius);
	followOwn = false;
	scSpeed = speed;
	dipCap = cap;
	wpDipUntil = dipUntil;
}

void CSupComGroundMoveType::FollowAgain()
{
	if (progressState != Active)
		return;
	const float speed = scSpeed;
	const float cap = dipCap;
	const int dipUntil = wpDipUntil;
	StartFollowing(goalPos, goalRadius);
	scSpeed = speed;
	dipCap = cap;
	wpDipUntil = dipUntil;
}

void CSupComGroundMoveType::RouteAhead(std::vector<float3>& points) const
{
	points.clear();
	if (useRawMovement || GetDirectSteer()) {
		points.push_back(goalPos);
		return;
	}
	if (RouteFollowOn() && rfActive && rfAimIdx >= 0) {
		points.push_back(rfAim);
		return;
	}
	if (pathID == 0)
		return;

	// the two points the engine has taken from the path (a temporary one has y -1, "no path" lies off the map), then the rest
	std::vector<float3> rest;
	std::vector<int> starts;
	pathManager->GetPathWayPoints(pathID, rest, starts);
	for (const float3 p: {static_cast<float3>(currWayPoint), static_cast<float3>(nextWayPoint)}) {
		if (p.y != -1.0f && p.x >= 0.0f && p.z >= 0.0f)
			points.push_back(p);
	}
	points.insert(points.end(), rest.begin(), rest.end());
}

void CSupComGroundMoveType::StartMoving(float3 moveGoalPos, float moveGoalRadius)
{
	KT1::Core::Move::CrowdTouch(owner->id); // KT1 hook: march cost
	KT1::SettleApi::MoveStarts(*owner); // KT1 hook: Settle, its body comes up first
	// KT1 hook: bug 32. SlowUpdate clears rawFromFactory before reissuing
	// this same goal on a path. A fresh raw move or StopMoving clears the tag.
	const bool handoff = owner->exitFactoryId < 0 && useRawMovement
		&& !rawFromFactory && progressState == Active && goalPos.same(moveGoalPos);
	const int pad = owner->exitFactoryId; // exclude incidental LetOut on this call
	if (!handoff)
		SetReturnPad(owner, -1);
	SupComFactoryPad::LetOut(owner); // KT1 hook: playtest bug 32
	// KT1 hook (FRM-006): in a formation move only the leader finds a path
	if (!followOwn && !yieldInternal && KT1::FormationMoves::FollowsLeader(owner, moveGoalPos)) {
		StartFollowing(moveGoalPos, moveGoalRadius);
		return;
	}
	followOn = false;
	followFinal = false;

	// MOV-020 R3: an advance moves on from a point the unit has (nearly) reached; a new order from elsewhere is no advance
	// after a coast (the dip already taken at the soft stop) the next order is no second advance
	wpFromCoast = wpCoast;
	wpAdvance = !wpCoast && ((owner->pos - goalPos) * XZVector).Length2D() <= 2.0f * SQUARE_SIZE;
	wpCoast = false;
	// PTH-008 v4 R4: a goal covered by standing units with an open lane: the move goes through the goal on the lane to the stop
	// beyond the crowd (ClassifyCoveredGoal), where the order is held (CoverCrossHold)
	std::vector<float3> crossWay;
	const bool crossedBefore = (coverFor.same(moveGoalPos) && coveredGoal == COVERED_CROSS && coverCrossOk);
	ClassifyCoveredGoal(moveGoalPos, &crossWay);
	const bool cross = (coveredGoal == COVERED_CROSS && coverCrossOk);
	int crossAt = 0;
	// the same crossing again: on from where it was. A new one whose near end does not fit has no points, and never the last order's
	if (cross && crossedBefore) {
		crossWay = coverRoute;
		crossAt = coverRouteAt;
	}
	CGroundMoveType::StartMoving(cross? coverCross: moveGoalPos, cross? COVER_CROSS_RADIUS: moveGoalRadius);
	if (cross)
		SetReturnPad(owner, -1);
	else if (rawFromFactory && pad >= 0 && owner->unitDef->IsMobileBuilderUnit() && RearPadRoomOn()) {
		const CUnit* f = unitHandler.GetUnit(pad);
		if (ValidReturnPad(f, owner)) {
			const float3 ramp = earlyCurrWayPoint - f->pos;
			const float3 goal = goalPos - f->pos;
			if (KT1::Core::Move::AcrossPad(ramp.x, ramp.z, goal.x, goal.z, f->xsize * SQUARE_SIZE * 0.5f, f->zsize * SQUARE_SIZE * 0.5f))
				SetReturnPad(owner, pad);
		}
	}
	ExactGoalRadius();
	ResetForNewOrder();
	if (cross) {
		coverRoute = crossWay;
		coverRouteAt = crossAt;
	}
	if (!yieldInternal) {
		yieldMover = -1;
		yieldReturning = false;
	}
}

void CSupComGroundMoveType::StopMoving(bool callScript, bool hardStop, bool cancelRaw)
{
	SetReturnPad(owner, -1);
	KT1::Core::Move::CrowdTouch(owner->id); // KT1 hook: march cost
	if (CornerLog())
		LOG("[SupComStop] f=%d u=%d StopMoving(script %d, hard %d, raw %d) speed %.3f q %d progress %d further %d", gs->frameNum, owner->id, int(callScript), int(hardStop), int(cancelRaw), scSpeed, (owner->commandAI != nullptr)? int(owner->commandAI->commandQue.size()): -1, int(progressState), (owner->commandAI != nullptr)? int(HasFurtherPoint()): -1);
	const bool wasMoving = (progressState == Active) || wpCoast;
	CGroundMoveType::StopMoving(callScript, hardStop, cancelRaw);
	coverHolding = false;
	coverStopped = false;

	// MOV-020 R3/R4 (courses L6040, commander course 3): a waypoint step finishing sends a soft stop while the next point
	// is already queued, and the next order starts about 12 frames later; a unit with the waypoint dip does not brake
	// for that stop but coasts at the dip speed until the next order starts
	// KT1 ORD-004 v11 (owner play-test 2026-12-09, replay L17351 [SupComStop]): a builder in reach of its reclaim target stops its
	// move every frame; each soft stop with more orders queued restarted the coast (and its dip time), so the commander glided on
	// at the dip speed off its patrol route. Only an arrival coasts: the unit was moving (or coasting) and the front order has a
	// point to move on to; any other stop brakes
	// (a build order has a point too, but a builder in reach builds where it stands: L17369, 8.5 s glide while building; and a stop
	// repeated during a coast keeps the coast's dip time, so the coast end one slow update after the dip always comes)
	const bool wasCoasting = wpCoast;
	const bool frontMoves = owner->commandAI != nullptr && KT1::Core::Move::SpeedThrough(owner->commandAI->commandQue)
		&& owner->commandAI->commandQue.front().GetNumParams() >= 3;
	wpCoast = (wasMoving && frontMoves && !hardStop && wpDip > 0.0f && wpDipFrames > 0 && scSpeed > 0.0f);
	if (wpCoast && wasCoasting)
		return;
	if (wpCoast) {
		// the dip starts here, when the point is reached, not when the next order arrives
		scSpeed = std::min(scSpeed, wpDip * maxSpeed);
		wpDipUntil = gs->frameNum + wpDipFrames; dipCap = wpDip;
		wpThrough = true;
		return;
	}

	// a stop order brakes at once
	scStopNow = true;

	if (hardStop) {
		scSpeed = 0.0f;
		scPhase = PHASE_REST;
	}
}

bool CSupComGroundMoveType::HoldLastLeg()
{
	// the path manager has no waypoint after the last one; with the current waypoint at the goal (the last leg, open ground)
	// the unit drives on to the goal and brakes there instead of failing the order 3 to 5 squares short (base-cross L4705:
	// commander 27.6, tank 20.8 elmos short)
	if (earlyCurrWayPoint.y < 0.0f || earlyCurrWayPoint.SqDistance2D(goalPos) > Square(SQUARE_SIZE))
		return false;

	if (holdBestDist < 0.0f || holdGoal != goalPos) {
		holdGoal = goalPos;
		holdBestDist = owner->pos.distance2D(goalPos);
		holdBestFrame = gs->frameNum;
		holdBestAlign = HeldLegAlign();
	}

	earlyNextWayPoint = goalPos;
	earlyNextWayPoint.y = earlyCurrWayPoint.y;
	return true;
}

// recheck 03-101/03-102: the original drives through a goal at top speed only when the current command and the next are both
// movement ones (move, attack, patrol, fight, guard); a build, reclaim or other work order queued behind a move still brakes into it
static bool SpeedThroughQueued(const CUnit* owner)
{
	return owner->commandAI != nullptr && KT1::Core::Move::SpeedThrough(owner->commandAI->commandQue);
}

bool CSupComGroundMoveType::ArrivalAllowed() const
{
	if (PressesAtTaken())
		return false;
	// the order is complete once the unit is at rest; queued waypoints are passed through
	if (scSpeed <= 0.0f)
		return true;
	return SpeedThroughQueued(owner) && (FollowingLeader()
		|| KT1::Core::Move::PassesGoal(goalPos.x - owner->pos.x, goalPos.z - owner->pos.z, goalRadius, extraRadius, SQUARE_SIZE));
}

bool CSupComGroundMoveType::DrivesThrough() const
{
	return progressState == Active && scSpeed > 0.0f && !FollowingLeader() && SpeedThroughQueued(owner);
}


bool CSupComGroundMoveType::PatrolLegWaits() const
{
	// it coasts on at the dip speed, and a coast polls the command AI every step: the leg starts in the next one
	return KT1::Core::Move::PatrolLegWaits(wpArriveFrame, gs->frameNum, GAME_SPEED) && progressState == Done && wpDip > 0.0f && wpDipFrames > 0 && scSpeed > 0.0f && !scStopNow;
}

bool CSupComGroundMoveType::BrakesAhead() const
{
	const bool driving = progressState == Active && !scBraking && !scStopNow && !gqHeld && !wpCoast && !FollowingLeader();
	const float stopRadius = ((goalRadius > SQUARE_SIZE)? goalRadius: 0.0f) + extraRadius;   // as the drive's own stop
	return KT1::Core::Move::BrakesAhead(driving, scSpeed, StoppingDistance(scSpeed), goalPos.distance2D(owner->pos) - stopRadius);
}

float CSupComGroundMoveType::StoppingDistance(float v) const
{
	const float settleSpeed = std::max(decRate / settleRate, stopSpeed);
	const auto settleDist = [&](float u) { return (u > stopSpeed)? ((u - stopSpeed) / settleRate): 0.0f; };

	if (v <= settleSpeed)
		return settleDist(v);

	return ((v * v - settleSpeed * settleSpeed) / (2.0f * decRate) + settleDist(settleSpeed));
}

void CSupComGroundMoveType::AdvanceDrive(float dt, float topSpeed, float& v, float& dist) const
{
	float t = 0.0f;

	if (v < topSpeed) {
		// accelerate up to the top speed
		t = std::min(dt, (topSpeed - v) / accRate);
		dist += (v + 0.5f * accRate * t) * t;
		v = (t < dt)? topSpeed: (v + accRate * t);
	} else if (v > topSpeed) {
		// top speed was lowered: brake down to it
		t = std::min(dt, (v - topSpeed) / decRate);
		dist += (v - 0.5f * decRate * t) * t;
		v = (t < dt)? topSpeed: (v - decRate * t);
	}

	dist += v * (dt - t);
}

float CSupComGroundMoveType::AdvanceBraking(float dt, float& dist)
{
	const float settleSpeed = std::max(decRate / settleRate, stopSpeed);
	float t = 0.0f;

	while (t < dt && scPhase != PHASE_REST) {
		const float rem = dt - t;

		if (scPhase != PHASE_SETTLE) {
			// constant braking down to the settle speed
			if (scSpeed <= settleSpeed) {
				scPhase = (scSpeed > stopSpeed)? PHASE_SETTLE: PHASE_REST;
				continue;
			}

			const float tb = (scSpeed - settleSpeed) / decRate;
			const float tau = std::min(rem, tb);

			dist += (scSpeed - 0.5f * decRate * tau) * tau;
			scSpeed = (tau < tb)? (scSpeed - decRate * tau): settleSpeed;
			t += tau;
			continue;
		}

		// exponential settle until the speed falls under stop_speed
		if (scSpeed <= stopSpeed) {
			scPhase = PHASE_REST;
			continue;
		}

		const float ts = math::log(scSpeed / stopSpeed) / settleRate;
		const float tau = std::min(rem, ts);
		const float dec = math::exp(-settleRate * tau);

		dist += scSpeed * (1.0f - dec) / settleRate;
		scSpeed = (tau < ts)? (scSpeed * dec): stopSpeed;
		t += tau;
	}

	if (scPhase == PHASE_REST)
		scSpeed = 0.0f;

	return t;
}

float CSupComGroundMoveType::Advance(float topSpeed, float stopDist, bool stop)
{
	float dist = 0.0f;

	if (stop || scBraking) {
		if (scSpeed <= 0.0f) {
			scSpeed = 0.0f;
			scPhase = PHASE_REST;
			return 0.0f;
		}

		if (scPhase == PHASE_DRIVE || scPhase == PHASE_REST)
			scPhase = PHASE_BRAKE;

		AdvanceBraking(1.0f, dist);
		return dist;
	}

	// The gap queue may have released us during an exponential settle. A later
	// stop starts with the regular brake phase, even if we never reached rest.
	scPhase = PHASE_DRIVE;

	// braking starts at the moment the remaining distance equals the stopping distance
	const auto remainder = [&](float tau) {
		float v = scSpeed;
		float d = 0.0f;
		AdvanceDrive(tau, topSpeed, v, d);
		return (stopDist - d - StoppingDistance(v));
	};

	float tb = 1.0f;

	if (stopDist == NO_STOP || remainder(1.0f) > 0.0f) {
		AdvanceDrive(1.0f, topSpeed, scSpeed, dist);
		return dist;
	}

	if (remainder(0.0f) <= 0.0f) {
		tb = 0.0f;
	} else {
		float lo = 0.0f;
		float hi = 1.0f;

		for (int i = 0; i < 24; i++) {
			const float mid = 0.5f * (lo + hi);

			if (remainder(mid) > 0.0f) {
				lo = mid;
			} else {
				hi = mid;
			}
		}

		tb = hi;
	}

	AdvanceDrive(tb, topSpeed, scSpeed, dist);

	scBraking = true;
	scPhase = PHASE_BRAKE;

	if (scSpeed <= 0.0f) {
		scSpeed = 0.0f;
		scPhase = PHASE_REST;
		return dist;
	}

	AdvanceBraking(1.0f - tb, dist);
	return dist;
}


bool CSupComGroundMoveType::FootprintAtMapEdge() const
{
	// the footprint (the larger of the move type's and the unit def's, turned with the facing) within half an elmo of an edge
	const float fx = std::max(footprintX, owner->unitDef->xsize * SQUARE_SIZE * 1.0f);
	const float fz = std::max(footprintZ, owner->unitDef->zsize * SQUARE_SIZE * 1.0f);
	const bool alongX = (math::fabs(flatFrontDir.x) > math::fabs(flatFrontDir.z));
	const float hx = (alongX? fz: fx) * 0.5f;
	const float hz = (alongX? fx: fz) * 0.5f;
	const float3& p = owner->pos;

	return (p.x - hx < 0.5f || p.z - hz < 0.5f || p.x + hx > mapDims.mapx * SQUARE_SIZE - 0.5f || p.z + hz > mapDims.mapy * SQUARE_SIZE - 0.5f);
}

void CSupComGroundMoveType::KeepInsideMap()
{
	// the map edge by the footprint's edge in elmos (MAP-EDGE-UNIT-INSIDE): the engine's collision push tests only the
	// square under the centre, so a pushed unit could rest with its footprint over the edge; the facing as in
	// FootprintBlocked, and an axis narrower than the footprint is left alone
	// the larger of the move type's footprint and the unit def's (MOV-007 R1: the whole unit footprint stays inside;
	// the move type's defaults to the planner footprint, which may be smaller)
	const float fx = std::max(footprintX, owner->unitDef->xsize * SQUARE_SIZE * 1.0f);
	const float fz = std::max(footprintZ, owner->unitDef->zsize * SQUARE_SIZE * 1.0f);
	if (fx <= 0.0f || fz <= 0.0f)
		return;

	const bool alongX = (math::fabs(flatFrontDir.x) > math::fabs(flatFrontDir.z));
	const float hx = (alongX? fz: fx) * 0.5f;
	const float hz = (alongX? fx: fz) * 0.5f;
	const float mx = mapDims.mapx * SQUARE_SIZE * 1.0f;
	const float mz = mapDims.mapy * SQUARE_SIZE * 1.0f;

	float3 d;
	if (hx * 2.0f <= mx)
		d.x = std::clamp(owner->pos.x, hx, mx - hx) - owner->pos.x;
	if (hz * 2.0f <= mz)
		d.z = std::clamp(owner->pos.z, hz, mz - hz) - owner->pos.z;

	if (d.x != 0.0f || d.z != 0.0f)
		owner->Move(d, true);
}

// The box a unit's step is tested with against the ground: its own footprint, but no more than its class's cells, which its path is
// planned with (PARITY:CUnitMotion.cpp:2777, 2900-2917; parity rows MO5a and MO2a, Core/Move/ShipDepth.h)
// KT1 crowd step cost, no result changes: 1 give-way distance test on the quad field's copies, 2 remembered gap tests,
// 4 check each against the plain one and log a difference, 8 the give-way look leaves out who cannot cross (CrossField.h)
static int CrowdFast()
{
	return KT1::Core::Move::matchSpeed.crowdFast;
}

static bool PathBounded() { return KT1::Core::TerrainTypes::PathBounds().bounded; }

static std::pair<float, float> TerrainBox(const MoveDef* md, float x, float z)
{
	return {KT1::Core::Move::ShipStepSide(x, md->xsize, SQUARE_SIZE), KT1::Core::Move::ShipStepSide(z, md->zsize, SQUARE_SIZE)};
}

bool CSupComGroundMoveType::FootprintBlocked(const float3& pos) const
{
	KT1::Core::Move::SquareBox box;
	return !FootprintBox(pos, box) || SquaresImpassable(box);
}

// the squares under the footprint at pos; false: it may not stand there (the playable area, the map's edge)
bool CSupComGroundMoveType::FootprintBox(const float3& pos, KT1::Core::Move::SquareBox& box) const
{
	const MoveDef* md = owner->moveDef;

	if (!KT1::Core::TerrainTypes::PathBounds().AllowsStep(owner->pos.x, owner->pos.z, pos.x, pos.z,
			std::max(md->xsize, md->zsize) * SQUARE_SIZE))
		return false;

	// axis-aligned footprint, turned with the unit's facing
	const bool alongX = (math::fabs(flatFrontDir.x) > math::fabs(flatFrontDir.z));
	// across the heading an edge within FOOTPRINT_SIDE_EPS of a square boundary does not enter the next square, so
	// a unit can line up with a gap exactly its own width despite float rounding (PTH-001 R2); along the heading
	// the footprint is exact (MOV-007, MOV-008)
	const auto [stepX, stepZ] = TerrainBox(owner->moveDef, footprintX, footprintZ);
	const float hx = (alongX? stepZ: stepX) * 0.5f - (alongX? 0.0f: FOOTPRINT_SIDE_EPS);
	const float hz = (alongX? stepX: stepZ) * 0.5f - (alongX? FOOTPRINT_SIDE_EPS: 0.0f);

	const float x0 = pos.x - hx;
	const float x1 = pos.x + hx;
	const float z0 = pos.z - hz;
	const float z1 = pos.z + hz;

	if (x0 < 0.0f || z0 < 0.0f || x1 > mapDims.mapx * SQUARE_SIZE || z1 > mapDims.mapy * SQUARE_SIZE)
		return false;

	box.x0 = std::clamp(int(x0 / SQUARE_SIZE), 0, mapDims.mapxm1);
	box.z0 = std::clamp(int(z0 / SQUARE_SIZE), 0, mapDims.mapym1);
	// the last square the footprint overlaps; an edge exactly on a square boundary does not enter the next square
	box.x1 = std::clamp(std::max(box.x0, int(math::ceil(x1 / SQUARE_SIZE)) - 1), 0, mapDims.mapxm1);
	box.z1 = std::clamp(std::max(box.z0, int(math::ceil(z1 / SQUARE_SIZE)) - 1), 0, mapDims.mapym1);
	return true;
}

bool CSupComGroundMoveType::SquaresImpassable(const KT1::Core::Move::SquareBox& box) const
{
	for (int sz = box.z0; sz <= box.z1; sz++) {
		for (int sx = box.x0; sx <= box.x1; sx++) {
			if (CMoveMath::GetPosSpeedMod(*owner->moveDef, sx, sz) <= 0.0f) {
				if (YieldLog() && yieldLogSquares)
					LOG("[SupComYield]   blocked square (%d, %d) of the footprint's squares %d..%d, %d..%d", sx, sz, box.x0, box.x1, box.z0, box.z1);
				return true;
			}
		}
	}

	return false;
}

// AI-005-F (SupComTerrainEscape): the squares under this unit's footprint at pos the terrain makes impassable, and their centre
int CSupComGroundMoveType::BlockedSquares(const float3& pos, float* cx, float* cz) const
{
	const MoveDef* md = owner->moveDef;
	const bool alongX = (math::fabs(flatFrontDir.x) > math::fabs(flatFrontDir.z));
	// Match FootprintBlocked: grazing the side of a one-footprint gap must not trigger an escape.
	const auto [stepX, stepZ] = TerrainBox(owner->moveDef, footprintX, footprintZ);
	const float hx = (alongX? stepZ: stepX) * 0.5f - (alongX? 0.0f: FOOTPRINT_SIDE_EPS);
	const float hz = (alongX? stepX: stepZ) * 0.5f - (alongX? FOOTPRINT_SIDE_EPS: 0.0f);
	const int sx0 = std::clamp(int((pos.x - hx) / SQUARE_SIZE), 0, mapDims.mapxm1);
	const int sz0 = std::clamp(int((pos.z - hz) / SQUARE_SIZE), 0, mapDims.mapym1);
	const int sx1 = std::clamp(std::max(sx0, int(math::ceil((pos.x + hx) / SQUARE_SIZE)) - 1), 0, mapDims.mapxm1);
	const int sz1 = std::clamp(std::max(sz0, int(math::ceil((pos.z + hz) / SQUARE_SIZE)) - 1), 0, mapDims.mapym1);
	int n = 0;
	float sumX = 0.0f, sumZ = 0.0f;
	for (int sz = sz0; sz <= sz1; sz++) {
		for (int sx = sx0; sx <= sx1; sx++) {
			if (CMoveMath::GetPosSpeedMod(*md, sx, sz) > 0.0f)
				continue;
			n++;
			sumX += (sx + 0.5f) * SQUARE_SIZE;
			sumZ += (sz + 0.5f) * SQUARE_SIZE;
		}
	}
	if (n > 0 && cx != nullptr) { *cx = sumX / n; *cz = sumZ / n; }
	return n;
}

std::vector<int> CSupComGroundMoveType::coastPolls;
std::vector<int> CSupComGroundMoveType::arrivePolls;
KT1::Core::Move::StepAsks CSupComGroundMoveType::coverAsks;

void CSupComGroundMoveType::FlushCoastPolls()
{
	FlushRouteOps(); // SupComRouteFollow: searches and order ends asked for in the move update
	FlushCoverAsks();
	// one-line hook in CUnitHandler::Update after the move-type loop: the command AI polls of units coasting between
	// queued points (MOV-020 R1), outside the loop, in the order they were asked for
	if (!arrivePolls.empty()) {
		std::vector<int> ids;
		ids.swap(arrivePolls);

		for (const int id: ids) {
			CUnit* u = unitHandler.GetUnit(id);
			if (u == nullptr)
				continue;
			CSupComGroundMoveType* mt = dynamic_cast<CSupComGroundMoveType*>(u->moveType);
			if (mt == nullptr || mt->progressState != Active)
				continue;
			mt->atGoal = true;
			mt->atEndOfPath = true;
			mt->wpArriveFrame = gs->frameNum;
			mt->Arrived(false);
		}
	}

	if (coastPolls.empty())
		return;

	std::vector<int> ids;
	ids.swap(coastPolls);

	for (const int id: ids) {
		CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr || u->commandAI == nullptr)
			continue;
		u->commandAI->SlowUpdate();
	}
}

bool CSupComGroundMoveType::HasFurtherPoint() const
{
	// a queued command with a position away from the current goal (not the order that is arriving now)
	for (const Command& c: owner->commandAI->commandQue) {
		if (!KT1::Core::Move::TravelOrder(c.GetID()) || c.GetNumParams() < 3) break;
		if (float3(c.GetParam(0), 0.0f, c.GetParam(2)).distance2D(goalPos * XZVector) > SQUARE_SIZE)
			return true;
	}
	return false;
}

// Playtest 32, L25119: a long chassis can enter a solid cell before either footprint circle touches.
// Check the final proposed translation against the actual blocking map. No lookahead or extra margin.
static bool DeepensFixedProxy(const CUnit* u, float width, float length, const float3& step)
{
	using KT1::Core::Move::ContactRoot;
	if (u == nullptr || u->unitDef == nullptr)
		return false;
	const ContactRoot& mobile = u->unitDef->GetContactRoot();
	if (mobile.role != ContactRoot::Rigid && mobile.role != ContactRoot::Veto)
		return false;
	const MoveDef* md = u->moveDef;
	if (md == nullptr || md->speedModClass != MoveDef::Tank || md->xsize != 1 || md->zsize != 1 ||
			step.SqLength2D() == 0.0f || u->exitFactoryId >= 0 || u->unitDef->IsMobileBuilderUnit() ||
			u->beingBuilt || u->isDead || u->IsFlying() || u->GetTransporter() != nullptr)
		return false;
	const float hx = (mobile.maxs[0] - mobile.mins[0]) * 0.5f;
	const float hz = (mobile.maxs[2] - mobile.mins[2]) * 0.5f;
	if (!KT1::Core::Move::LongRoot(hx, hz, length, float(SQUARE_SIZE)))
		return false;

	const float along = u->frontdir.Length2D();
	if (along < 0.001f)
		return false;
	const float fx = u->frontdir.x / along, fz = u->frontdir.z / along;
	// Preserve asymmetric ends. In model space +x points left.
	const float ox = (mobile.mins[0] + mobile.maxs[0]) * 0.5f;
	const float oz = (mobile.mins[2] + mobile.maxs[2]) * 0.5f;
	const KT1::Core::Move::ContactBox root{u->pos.x + fz * ox + fx * oz, 0.0f, u->pos.z - fx * ox + fz * oz, fx, fz, hx, 0.0f, hz};
	const float3 to = float3(root.x, 0.0f, root.z) + step;
	const auto rootLength = [](float squared) { return math::sqrt(squared); };
	const float reach = hx + hz;  // strictly under 1.5 squares, at most 4 x 4 cells
	const int x0 = std::max(0, int((to.x - reach) / SQUARE_SIZE)), x1 = std::min(mapDims.mapxm1, int((to.x + reach) / SQUARE_SIZE));
	const int z0 = std::max(0, int((to.z - reach) / SQUARE_SIZE)), z1 = std::min(mapDims.mapym1, int((to.z + reach) / SQUARE_SIZE));
	for (int z = z0; z <= z1; ++z) {
		for (int x = x0; x <= x1; ++x) {
			const auto cell = groundBlockingObjectMap.GetCellUnsafeConst(z * mapDims.mapx + x);
			for (size_t i = 0; i < cell.size(); ++i) {
				if (cell[i] == nullptr || !cell[i]->immobile)
					continue;
				const auto* site = dynamic_cast<const CUnit*>(cell[i]);
				if (site == nullptr || site->isDead || site->beingBuilt || site->moveDef != nullptr)
					continue;
				const UnitDef* d = site->unitDef;
				if (d == nullptr || !d->IsBuildingUnit() || d->IsFactoryUnit() || !d->raisedPlatforms.empty())
					continue;
				// A full rectangle has exactly one first shared square. Never extend this to a partial yard.
				if (x != std::max(x0, site->mapPos.x) || z != std::max(z0, site->mapPos.y))
					continue;
				const float w = site->xsize * (0.5f * SQUARE_SIZE), h = site->zsize * (0.5f * SQUARE_SIZE);
				if (!KT1::Core::Move::DeepensFixedContact(rootLength, root, step.x, step.z,
						site->mapPos.x * SQUARE_SIZE + w, site->mapPos.y * SQUARE_SIZE + h, w, h))
					continue;
				if (!std::all_of(d->yardmap.begin(), d->yardmap.end(), [](YardMapStatus s) { return static_cast<YardmapStates>(s) == YARDMAP_BLOCKED; }))
					continue;
				// MoveMath::IsNonBlocking tests model height for a submerged pair. Leave
				// those pairs entirely to the existing collision rules.
				if (u->IsInWater() && site->IsInWater())
					continue;
				const MoveTypes::CheckCollisionQuery query(u);
				if (!query.IsHeightChecksEnabled())
					continue;
				if (CMoveMath::ObjectBlockType(site, &query) != CMoveMath::BLOCK_STRUCTURE)
					continue;
				if (w == h && site->pos.x == site->mapPos.x * SQUARE_SIZE + w && site->pos.z == site->mapPos.y * SQUARE_SIZE + h &&
						KT1::Core::Move::SeparatedProxyCorner(rootLength, mobile, d->GetContactRoot(),
								site->pos.x - u->pos.x, site->pos.z - u->pos.z, step.x, step.z, width, length, w, float(SQUARE_SIZE)))
					continue;
				return true;
			}
		}
	}
	return false;
}

// pathing fix 20 (PTH-004-E v3 "its path never crosses an impassable cell"; L11965 trace on kt1-big-1128: a unit held at a structure in a
// one-cell gap crept 0.1 elmos every 20 frames into the wall corner, 0.72 elmos deep for 247 frames, though its own steps were refused):
// the collision pass's push (the static block's strafe and bounce) is held to the rule the unit's own steps keep (the PTH-004-E step
// test in UpdateOwnerPos): a push that takes the footprint deeper into impassable squares, or adds overlap, is dropped. Switch
// SupComCollisionNoDeeper, default 1 (DESIGN: no released value names it)
void CSupComGroundMoveType::ClipCollisionForce(float3& force) const
{
	if (force.SqLength2D() > 0.0f)
		KeepOffStructures(force, true);
	if (DeepensFixedProxy(owner, footprintX, footprintZ, force))
		force = ZeroVector;
	// SupComNoDeeper (default 1 since 2026-12-03, AL-1 matrix: PTH-004-E passes, no other verdict changes; 0: stock) gates every no-deeper clip of fixes 20 and 21;
	// the per-clip switches below (default 1) only narrow it down when it is on
	static const SupComSimSwitch::Switch on{"SupComNoDeeper", true};
	static const SupComSimSwitch::Switch collisionOn{"SupComCollisionNoDeeper", true};
	if (!on || !collisionOn || force.SqLength2D() <= 0.0f)
		return;
	const float3 next = owner->pos + force;
	if (!FootprintBlocked(next))
		return;
	if (FootprintDepth(next) > FootprintDepth(owner->pos) + 1e-3f || FootprintOverlapArea(next) > FootprintOverlapArea(owner->pos) + 1e-3f)
		force = ZeroVector;
}

float CSupComGroundMoveType::FootprintDepth(const float3& pos) const
{
	// how far the footprint reaches into impassable squares: over the blocked squares it overlaps, the largest
	// overlap on the shorter axis (0 when clear)
	const bool alongX = (math::fabs(flatFrontDir.x) > math::fabs(flatFrontDir.z));
	const auto [stepX, stepZ] = TerrainBox(owner->moveDef, footprintX, footprintZ);
	const float hx = (alongX? stepZ: stepX) * 0.5f - (alongX? 0.0f: FOOTPRINT_SIDE_EPS);
	const float hz = (alongX? stepX: stepZ) * 0.5f - (alongX? FOOTPRINT_SIDE_EPS: 0.0f);
	const float x0 = pos.x - hx, x1 = pos.x + hx, z0 = pos.z - hz, z1 = pos.z + hz;
	const int sx0 = std::clamp(int(x0 / SQUARE_SIZE), 0, mapDims.mapxm1);
	const int sz0 = std::clamp(int(z0 / SQUARE_SIZE), 0, mapDims.mapym1);
	const int sx1 = std::clamp(std::max(sx0, int(math::ceil(x1 / SQUARE_SIZE)) - 1), 0, mapDims.mapxm1);
	const int sz1 = std::clamp(std::max(sz0, int(math::ceil(z1 / SQUARE_SIZE)) - 1), 0, mapDims.mapym1);
	const MoveDef* md = owner->moveDef;
	float depth = 0.0f;

	for (int sz = sz0; sz <= sz1; sz++) {
		for (int sx = sx0; sx <= sx1; sx++) {
			if (CMoveMath::GetPosSpeedMod(*md, sx, sz) > 0.0f)
				continue;
			const float ox = std::min(x1, (sx + 1) * float(SQUARE_SIZE)) - std::max(x0, sx * float(SQUARE_SIZE));
			const float oz = std::min(z1, (sz + 1) * float(SQUARE_SIZE)) - std::max(z0, sz * float(SQUARE_SIZE));
			depth = std::max(depth, std::min(ox, oz));
		}
	}

	return depth;
}

// PTH-004-E (builder, L8985 trace): the total overlap, over the impassable squares the footprint reaches, in square elmos. FootprintDepth is the
// shorter axis of the worst square and stays put while a unit held in front of a one-cell gap creeps 0.1 elmos a frame along the wall face or
// sideways towards an off-line waypoint (depth 0.55 to 1.73 over 190 frames); the overlap area grows with every such step.
float CSupComGroundMoveType::FootprintOverlapArea(const float3& pos) const
{
	const bool alongX = (math::fabs(flatFrontDir.x) > math::fabs(flatFrontDir.z));
	const auto [stepX, stepZ] = TerrainBox(owner->moveDef, footprintX, footprintZ);
	const float hx = (alongX? stepZ: stepX) * 0.5f - (alongX? 0.0f: FOOTPRINT_SIDE_EPS);
	const float hz = (alongX? stepX: stepZ) * 0.5f - (alongX? FOOTPRINT_SIDE_EPS: 0.0f);
	const float x0 = pos.x - hx, x1 = pos.x + hx, z0 = pos.z - hz, z1 = pos.z + hz;
	const int sx0 = std::clamp(int(x0 / SQUARE_SIZE), 0, mapDims.mapxm1);
	const int sz0 = std::clamp(int(z0 / SQUARE_SIZE), 0, mapDims.mapym1);
	const int sx1 = std::clamp(std::max(sx0, int(math::ceil(x1 / SQUARE_SIZE)) - 1), 0, mapDims.mapxm1);
	const int sz1 = std::clamp(std::max(sz0, int(math::ceil(z1 / SQUARE_SIZE)) - 1), 0, mapDims.mapym1);
	const MoveDef* md = owner->moveDef;
	float area = 0.0f;

	for (int sz = sz0; sz <= sz1; sz++) {
		for (int sx = sx0; sx <= sx1; sx++) {
			if (CMoveMath::GetPosSpeedMod(*md, sx, sz) > 0.0f)
				continue;
			const float ox = std::min(x1, (sx + 1) * float(SQUARE_SIZE)) - std::max(x0, sx * float(SQUARE_SIZE));
			const float oz = std::min(z1, (sz + 1) * float(SQUARE_SIZE)) - std::max(z0, sz * float(SQUARE_SIZE));
			if (ox > 0.0f && oz > 0.0f)
				area += ox * oz;
		}
	}

	return area;
}

bool CSupComGroundMoveType::FootprintOnStructure(const float3& pos) const
{
	// the same squares as FootprintBlocked, checked for structures (FootprintBlocked checks the terrain only)
	const bool alongX = (math::fabs(flatFrontDir.x) > math::fabs(flatFrontDir.z));
	const float hx = (alongX? footprintZ: footprintX) * 0.5f - (alongX? 0.0f: FOOTPRINT_SIDE_EPS);
	const float hz = (alongX? footprintX: footprintZ) * 0.5f - (alongX? FOOTPRINT_SIDE_EPS: 0.0f);
	const int sx0 = std::clamp(int((pos.x - hx) / SQUARE_SIZE), 0, mapDims.mapxm1);
	const int sz0 = std::clamp(int((pos.z - hz) / SQUARE_SIZE), 0, mapDims.mapym1);
	const int sx1 = std::clamp(std::max(sx0, int(math::ceil((pos.x + hx) / SQUARE_SIZE)) - 1), 0, mapDims.mapxm1);
	const int sz1 = std::clamp(std::max(sz0, int(math::ceil((pos.z + hz) / SQUARE_SIZE)) - 1), 0, mapDims.mapym1);
	const MoveTypes::CheckCollisionQuery q(owner);
	return (CMoveMath::RangeIsBlocked(sx0, sx1, sz0, sz1, &q, ThreadPool::GetThreadNum()) & CMoveMath::BLOCK_STRUCTURE) != 0;
}

bool CSupComGroundMoveType::DirectLineClear()
{
	// re-checked a few times per second, and at once for a new goal
	if (goalPos.equals(directGoal) && gs->frameNum < directCheckFrame)
		return directClear;

	directGoal = goalPos;
	directCheckFrame = gs->frameNum + DIRECT_CHECK_FRAMES;
	directClear = false;

	const float3 delta = (goalPos - owner->pos) * XZVector;
	const float len = delta.Length2D();

	if (len > DIRECT_MAX_DIST)
		return false;
	// it has planned round who stands on this line (ReplanRoundStander)
	if (LineHeld(owner->pos, goalPos))
		return false;

	const MoveDef* md = owner->moveDef;
	const int thread = ThreadPool::GetThreadNum();
	const int steps = std::max(1, int(math::ceil(len / (SQUARE_SIZE * 0.5f))));

	// a square slower than open ground (a costly area or a slope, PTH-001-D) is left to the path, which goes round
	// it; the start square too (a unit on the edge of a costly area otherwise drove straight back across it)
	const float startMod = CMoveMath::GetPosSpeedMod(*md, owner->pos);

	for (int i = 1; i <= steps; i++) {
		const float3 p = owner->pos + delta * (float(i) / steps);

		if (FootprintBlocked(p))
			return false;
		if (DirectCostOn() && CMoveMath::GetPathSpeedMod(*md, p) < 0.99f)
			return false;
		if (CMoveMath::IsBlockedStructure(*md, int(p.x / SQUARE_SIZE), int(p.z / SQUARE_SIZE), owner, thread))
			return false;
	}

	// PTH-008 v4 R3, R4c (G0-PTHSLIDE [crowd_short]): two or more standing units on the line are a crowd: gone round on the path
	CMoveMath::SupComLineDiag diag;
	if (CMoveMath::SupComCrowdLineOn() && CMoveMath::SupComStandingNearLine(owner, owner->pos, goalPos, CrowdHalfWidth(owner), 2, YieldLog()? &diag: nullptr) >= 2) {
		if (YieldLog())
			LOG("[SupComSteer] f=%d unit %d direct line refused: a crowd on it (R3)", gs->frameNum, owner->id);
		return false;
	}

	if (YieldLog()) {
		float lo = startMod;
		for (int i = 1; i <= steps; i++) lo = std::min(lo, CMoveMath::GetPosSpeedMod(*md, owner->pos + delta * (float(i) / steps)));
		LOG("[SupComSteer] f=%d unit %d direct line clear: start mod %.3f, lowest on the line %.3f, %d samples, cost check %d; crowd check %d: %d objects, %d standing, nearest %.1f elmos", gs->frameNum, owner->id, startMod, lo, steps, int(DirectCostOn()),
			int(CMoveMath::SupComCrowdLineOn()), diag.objects, diag.standing, (diag.nearestSq < 0.0f)? -1.0f: math::sqrt(diag.nearestSq));
	}
	return (directClear = true);
}

bool CSupComGroundMoveType::GetDirectSteer() const
{
	// the same conditions as SetWaypointDir, with the cached answer of DirectLineClear (re-checked at most
	// DIRECT_CHECK_FRAMES later); calling DirectLineClear here would change the cache, which is synced state
	return (progressState == Active && owner->commandAI->commandQue.size() <= 1 && directClear && goalPos.equals(directGoal));
}

bool CSupComGroundMoveType::LineOpen(const float3& a, const float3& b, float room) const
{
	if (!LineFits(a, b))
		return false;

	// open ground only: a costly square is left to the path (PTH-001-D)
	const float3 d = (b - a) * XZVector;
	const int steps = std::max(1, int(math::ceil(d.Length2D() / (SQUARE_SIZE * 0.5f))));
	// and clear of walls and structures: the footprint moved sideways by the room fits too (PTH-002 A and B, PTH-004-D)
	const float3 side = float3(-d.z, 0.0f, d.x).SafeNormalize2D() * room;
	// march cost: each square once here too (KT1CrowdFast 16)
	const bool once = (CrowdFast() & 16) != 0;
	KT1::Core::Move::FootSeen left, right;
	KT1::Core::Move::MapSquare last{-1, -1};

	for (int k = 1; k <= steps; k++) {
		const float3 p = a + d * (float(k) / steps);

		const KT1::Core::Move::MapSquare centre{int(p.x / SQUARE_SIZE), int(p.z / SQUARE_SIZE)};
		if (!(once && centre == last) && CMoveMath::GetPathSpeedMod(*owner->moveDef, p) < 0.99f)
			return false;
		last = centre;
		if (!FootprintFitsAt(p + side, once? &left: nullptr) || (room > 0.0f && !FootprintFitsAt(p - side, once? &right: nullptr)))
			return false;
	}

	// PTH-008 v4 R3, R4c: nor through a crowd of standing units (the path went round it)
	if (CMoveMath::SupComCrowdLineOn() && CMoveMath::SupComStandingNearLine(owner, a, b, CrowdHalfWidth(owner), 2) >= 2)
		return false;

	return true;
}

// the original's look along a line (CellsClear), with the squares of this unit's class
bool CSupComGroundMoveType::CellsOpen(const float3& a, const float3& b) const
{
	using KT1::Core::Move::FootCell;
	const auto [stepX, stepZ] = TerrainBox(owner->moveDef, footprintX, footprintZ);
	const float sx = std::max(1.0f, std::round(stepX / SQUARE_SIZE));
	const float sz = std::max(1.0f, std::round(stepZ / SQUARE_SIZE));
	const auto cellX = [&](float x) { return FootCell(x / SQUARE_SIZE, sx); };
	const auto cellZ = [&](float z) { return FootCell(z / SQUARE_SIZE, sz); };

	return KT1::Core::Move::CellsClear(cellX(a.x), cellZ(a.z), cellX(b.x), cellZ(b.z), [&](int x, int z) {
		return FootprintFitsAt(float3((x + sx * 0.5f) * SQUARE_SIZE, a.y, (z + sz * 0.5f) * SQUARE_SIZE));
	});
}

// PTH-002 v6 R4/R5 (case E; design docs/engine/pth002e-traffic-design.md in the game repo). Every distance is in the
// unit's own footprints, DESIGN (PTH-002 leaves avoidance free). Only movers with a move under way count, of any army (MO3), so an
// idle, arrived or blocked-at-rest unit never changes a mover's steering (PTH-006-E, PTH-002-C/G/I).
static bool SupComMover(const CUnit* u, const CUnit* owner)
{
	if (u == owner || u->moveDef == nullptr || u->moveType == nullptr)
		return false;
	if (!KT1::Core::Move::GroundTraffic(u->isDead, u->GetTransporter() != nullptr, u->IsFlying(), u->IsBlocking()))
		return false;
	if (u->moveType->progressState != AMoveType::Active)
		return false;
	if (CSupComGroundMoveType::OtherPart(*u, *owner))   // PARITY: faf-re CAiSteeringImpl.cpp:866-868, not between layers
		return false;

	return KT1::Core::Move::Moves(u->speed.SqLength2D(), GAME_SPEED);
}

// Avoid an RTTI hierarchy walk only for the exact type. Other move types
// (including subclasses and null) retain the original dynamic cast.
static const CSupComGroundMoveType* TrafficMover(const AMoveType* m)
{
	const bool fast = (KT1::Core::Move::matchSpeed.pathProbe & 8) != 0;
	if (fast && m && typeid(*m) == typeid(CSupComGroundMoveType))
		return static_cast<const CSupComGroundMoveType*>(m);
	return dynamic_cast<const CSupComGroundMoveType*>(m);
}

// recheck 03-019: the line a mover travels along is its velocity, not its facing (a reversing unit or a facing-rate hover
// moves along another line); the facing stands in at rest or while it differs from the velocity by under about 45 degrees
// (DESIGN: keeps the normal driving case unchanged)
static float3 TravelDirBy(const float3& front, const float3& speed)
{
	const float3 facing = (front * XZVector).SafeNormalize2D();

	if (!KT1::Core::Move::Moves(speed.SqLength2D(), GAME_SPEED))
		return facing;

	const float3 vel = (speed * XZVector).SafeNormalize2D();
	return (vel.dot(facing) < 0.7f)? vel: facing;
}
static float3 TravelDirOf(const CUnit* u)
{
	return TravelDirBy(u->frontdir, u->speed);
}

// 03-023: one unit's facts for KT1::Core::Move::ComparePriority; mt (may be null) supplies the cached role, the
// supcom footprint and the live formation
KT1::Core::Move::PriorityFacts CSupComGroundMoveType::PriorityFactsOf(const CUnit* u, const CSupComGroundMoveType* mt) const
{
	KT1::Core::Move::PriorityFacts f;

	if (u == nullptr)
		return f;

	f.id = u->id;
	f.immobile = (u->beingBuilt || (u->unitDef != nullptr && u->unitDef->IsImmobileUnit()));

	if (const auto up = u->modParams.find("cmd_upgrading"); up != u->modParams.end()) {
		const float* value = std::get_if<float>(&up->second.value);
		f.upgrading = (value != nullptr && *value > 0.0f);
	}

	if (u->moveDef != nullptr) {
		f.naval = (u->moveDef->speedModClass == MoveDef::Ship);
		f.ignoreStructures = u->moveDef->supcomIgnoreStructures;
	}

	if (u->commandAI != nullptr && !u->commandAI->commandQue.empty()) {
		const Command& c = u->commandAI->commandQue.front();

		if (c.GetID() == CMD_GUARD && c.GetNumParams() > 0) {
			const float target = c.GetParam(0);
			if (target >= 0.0f && target < static_cast<float>(unitHandler.MaxUnits()))
				f.guards = static_cast<std::uint32_t>(target + 0.5f);
		}
		f.waitingTransport = (c.GetID() == CMD_LOAD_ONTO);
	}

	f.moving = (u->moveType != nullptr && u->moveType->progressState == AMoveType::Active && KT1::Core::Move::Moves(u->speed.SqLength2D(), GAME_SPEED));
	f.x = u->pos.x;
	f.z = u->pos.z;
	f.dirX = u->frontdir.x;
	f.dirZ = u->frontdir.z;

	if (mt != nullptr) {
		f.footprint = std::max(int(std::ceil(mt->footprintX / SQUARE_SIZE)), int(std::ceil(mt->footprintZ / SQUARE_SIZE)));
		f.role = static_cast<KT1::Core::Move::Role>(mt->priorityRole);
		f.formation = mt->priorityGroup;
		f.lead = static_cast<std::uint32_t>(mt->priorityLead);
		f.order = mt->priorityOrder;
		f.distance = mt->priorityDistance;
	} else {
		// another move type has no cached role or live formation: derive the role from the def, as the cache does
		if (u->moveDef != nullptr)
			f.footprint = std::max(int(u->moveDef->xsize), int(u->moveDef->zsize));
		if (u->unitDef != nullptr)
			f.role = static_cast<KT1::Core::Move::Role>(PriorityRoleOf(u->unitDef));
	}

	return f;
}

// MO3: what this unit does about u coming at it (Core/Move/TrafficChecks.h)
KT1::Core::Move::HeadOn CSupComGroundMoveType::HeadOnPartOf(const KT1::Core::Move::PriorityFacts& own, const CUnit* u, const CSupComGroundMoveType* mt) const
{
	return HeadOnPartBy(own, PriorityFactsOf(u, mt), u->team == owner->team, Arriving() || mt == nullptr || mt->Arriving());
}
KT1::Core::Move::HeadOn CSupComGroundMoveType::HeadOnPartBy(const KT1::Core::Move::PriorityFacts& own, const KT1::Core::Move::PriorityFacts& other, bool sameTeam, bool arrives)
{
	return KT1::Core::Move::HeadOnPart(sameTeam, KT1::Core::Move::HigherPriority(own, other),
		own.formation != 0 && own.formation == other.formation, (own.naval && !other.naval) || (own.ignoreStructures && !other.ignoreStructures), arrives);
}

// within 4 footprints of its goal (PTH-006 rows, FRM-004)
bool CSupComGroundMoveType::Arriving() const { return ArrivingFrom(owner->pos); }
bool CSupComGroundMoveType::ArrivingFrom(const float3& pos) const
{
	return goalPos.SqDistance2D(pos) < Square(HalfSize() * 8.0f);
}

bool CSupComGroundMoveType::HeadOnRoom(const CSupComGroundMoveType* mt, const float3& udir, const float3& opos) const { return HeadOnRoom(mt, udir, opos, mt->owner->pos); }
bool CSupComGroundMoveType::HeadOnRoom(const CSupComGroundMoveType* mt, const float3& udir, const float3& opos, const float3& theirs) const
{
	// the point TrafficAim gives the other (its own offset and side), tested with its own footprint as it does itself: the two agree,
	// whatever their sizes. Its facing is read only: it changes in the serial heading pass (GroundMoveSystem), not beside this one
	const float fp = HalfSize() * 2.0f;
	const float otherFp = mt->HalfSize() * 2.0f;
	const float3 uright = float3(-udir.z, 0.0f, udir.x);
	const float side = KT1::Core::Move::HeadOnSide(((opos - theirs) * XZVector).dot(uright), otherFp, fp);
	return !mt->FootprintBlocked(opos + uright * (side * (fp + otherFp + 0.5f * SQUARE_SIZE)));
}

// PTH-002-E. Switch SupComLaneAim, default 1 (0: a point of the lane that lies in the wall is given up). First read in the serial update
static bool LaneAimOn() { static const SupComSimSwitch::Switch on{"SupComLaneAim", true}; return on; }
// MO3. Switch SupComHeadOnLook, default 1 (0: one coming the other way is seen five footprints off, no further)
static bool HeadOnLookOn() { static const SupComSimSwitch::Switch on{"SupComHeadOnLook", true}; return on; }
// PTH-002-E. Switch SupComRestAim, default 0: a unit at rest judges the traffic by the way its body faces. 1: by its way on; that lengthened the
// stops of real tanks on seeds 14, 21 and 24 (KardashevMac, engine 06aad79f12). First read in the serial update
static bool RestAimOn() { static const SupComSimSwitch::Switch on{"SupComRestAim", false}; return on; }

float3 CSupComGroundMoveType::TrafficAim(const float3& aim, const float3& opos) const
{
	const float fp = HalfSize() * 2.0f;

	// arrival layouts (PTH-006 rows, FRM-004) are left alone: within 4 footprints of the goal no rule fires between units that
	// have their goals there, nor for an own mover that leaves it (a patrol turning at its point): that one steps aside
	const bool arriving = (goalPos.SqDistance2D(opos) < Square(fp * 4.0f));

	const float3 flatFront = (flatFrontDir * XZVector).SafeNormalize2D();
	const float3 ownVel = (owner->speed * XZVector).SafeNormalize2D();
	// recheck 03-019: the own line of travel (see TravelDirOf)
	const bool moves = KT1::Core::Move::Moves(owner->speed.SqLength2D(), GAME_SPEED);
	float3 front = (moves && ownVel.dot(flatFront) < 0.7f)? ownVel: flatFront;
	if (RestAimOn())
		KT1::Core::Move::RestLine(moves, aim.x - opos.x, aim.z - opos.z, front.x, front.z);
	const float3 right = float3(-front.z, 0.0f, front.x);

	QuadFieldQuery qfQuery;
	quadField.GetUnitsExact(qfQuery, opos, fp * 5.0f + SQUARE_SIZE, false);

	// march speed: the owner's facts are read on the first pair that needs them (most calls end without one); the owner does not change in the loop
	std::optional<KT1::Core::Move::PriorityFacts> ownFacts;

	for (const CUnit* u: *qfQuery.units) {
		if (!SupComMover(u, owner))
			continue;
		// (MO3: another army's mover that only passes here is still given way to; the units that arrive at the same place are left to the layout)
		const CSupComGroundMoveType* mt = TrafficMover(u->moveType);
		if (arriving && (mt == nullptr || u->team == owner->team || mt->goalPos.SqDistance2D(goalPos) < Square(fp * 4.0f)))
			continue;

		const float3 to = (u->pos - opos) * XZVector;
		const float3 udir = (u->speed * XZVector).SafeNormalize2D();
		const float along = to.dot(front);
		const float lat = to.dot(right);
		const float facing = udir.dot(front);

		// rule 2, head-on: the lower one steps aside, away from the other's offset (to the right when in line); between two armies both
		// do, and as they see the offset with the same sign they take opposite sides. The one that keeps its line brakes (UpdateCrossing)
		const float otherFp = (mt != nullptr)? mt->HalfSize() * 2.0f: std::max(u->moveDef->xsize, u->moveDef->zsize) * SQUARE_SIZE;
		if (facing < -0.7f && along > 0.0f && along < fp * 5.0f && math::fabs(lat) < (fp + otherFp) * 0.5f) {
			if (laneOn)
				continue;   // it keeps to its wall already
			if (!ownFacts) ownFacts.emplace(PriorityFactsOf(owner, this));
			using KT1::Core::Move::HeadOn;
			using KT1::Core::Move::HeadOnStep;
			const HeadOn part = HeadOnPartOf(*ownFacts, u, mt);
			if (part == HeadOn::Keep)
				continue;
			const float side = KT1::Core::Move::HeadOnSide(lat, fp, otherFp); // KT1 hook: 03-117
			// PARITY: faf-re CAiSteeringImpl.cpp:327-335, 700-735: to a point beside the other, both longer sides and half a map unit off it
			// at the goal of an own unit one footprint, as there is no room for more in a group that turns there (DESIGN, ORD-004-R)
			const bool atGoal = (u->team == owner->team && (mt == nullptr || mt->Arriving()));
			const float3 wide = opos + front * along + right * (lat + side * (fp + otherFp + 0.5f * SQUARE_SIZE));
			const bool room = !atGoal && ((part == HeadOn::Aside)? !FootprintBlocked(wide): HeadOnRoom(mt, udir, opos));
			const HeadOnStep step = KT1::Core::Move::HeadOnStepOf(part, room);
			if (step == HeadOnStep::None)
				continue;
			const float3 p = (step == HeadOnStep::Wide)? wide: (opos + front * (fp * 2.0f) + right * (side * fp));

			if (!FootprintBlocked(p))
				return p;

			continue;
		}

		// rule 1, side by side the same way: the unit behind (tie: the higher id) gives way sideways, else falls in behind
		const float touch = HalfSize() + u->moveDef->xsize * SQUARE_SIZE * 0.5f + 1.0f;

		if (facing < 0.5f || to.SqLength2D() > Square(touch) || math::fabs(along) > HalfSize())
			continue;

		// 03-023: a higher-priority unit keeps its line and a lower one gives way; only an equal pair keeps the
		// behind/id test (PTH-002 v8 R9). A mover of another army is always given way to (MO3)
		if (!ownFacts) ownFacts.emplace(PriorityFactsOf(owner, this));
		const int priority = (u->team != owner->team)? -1: KT1::Core::Move::ComparePriority(*ownFacts, PriorityFactsOf(u, mt));

		if (priority > 0)
			continue;
		if (priority == 0 && (along < -0.05f || (math::fabs(along) <= 0.05f && owner->id < u->id)))
			continue;   // this unit leads

		const float away = (lat > 0.0f)? -1.0f: 1.0f;
		const float3 p = opos + front * (fp * 2.0f) + right * (away * fp);

		if (!laneOn && !FootprintBlocked(p))
			return p;

		// recheck 03-020: fall in behind the leader at the spacing of both extents (+ 0.5 elmo, DESIGN) and only where the
		// footprint fits there; a blocked spot is left to the stock steering
		const float otherHalf = std::max(u->moveDef->xsize, u->moveDef->zsize) * SQUARE_SIZE * 0.5f;
		const float3 behind = u->pos - udir * (HalfSize() + otherHalf + 0.5f);

		if (!FootprintBlocked(behind))
			return behind;
	}

	// MO3: beside the line of one that comes from further off (GiveWayAmong found it), where nothing nearer asks for a step
	const CUnit* comer = (headOnTo >= 0 && !laneOn && !arriving)? unitHandler.GetUnit(headOnTo): nullptr;
	if (comer != nullptr && comer->moveDef != nullptr) {
		const float3 line = (comer->speed * XZVector).SafeNormalize2D() * -1.0f;   // the other's way, seen from here
		const float3 to = (comer->pos - opos) * XZVector;
		if (to.dot(line) > 0.0f && line.dot(front) > 0.7f) {
			const float3 lineRight = float3(-line.z, 0.0f, line.x);
			const float otherFp = std::max(comer->moveDef->xsize, comer->moveDef->zsize) * SQUARE_SIZE;
			// PARITY: faf-re CAiSteeringImpl.cpp:327-335, 700-735, as the wide step above
			float3 p = opos + to + lineRight * (KT1::Core::Move::HeadOnSide(to.dot(lineRight), fp, otherFp) * (fp + otherFp + 0.5f * SQUARE_SIZE));
			p.y = opos.y;
			if (!FootprintBlocked(p))
				return p;
		}
	}

	// PTH-002-E: along its wall
	if (laneOn) {
		float3 p = lanePt + laneDir * (((opos - lanePt) * XZVector).dot(laneDir) + fp * 2.5f);
		p.y = opos.y;
		const float3 laneRight = float3(-laneDir.z, 0.0f, laneDir.x);
		float off = 0.0f;
		if (KT1::Core::Move::LanePoint(LaneAimOn()? HalfSize(): 0.0f, [&](float d) { return !FootprintBlocked(p + laneRight * d); }, off))
			return p + laneRight * off;
	}

	return aim;
}

// rr-013: after a plan round who stands ahead (ReplanRoundStander) a line through them, as far as that plan counts them, is no way ahead:
// else the unit steers past the new path straight back at a held gap, and as the path no longer meets them it never plans again
// How near its goal a mover no longer plans round who stands: only who stands on it. PARITY: faf-re CAiPathNavigator.cpp:1684-1718 leaves out
// nobody near the goal. Within four footprints of it a tank drove straight at the one before its free place and pressed there until its
// order ended (PTH-004-B). Switch SupComStanderNearGoal, default 0 (four footprints): no gain
// over eight seeds
static float StandersAtGoal(float footprint)
{
	static const SupComSimSwitch::Switch nearGoal{"SupComStanderNearGoal", false};
	return nearGoal? footprint: footprint * 4.0f;
}

bool CSupComGroundMoveType::LineHeld(const float3& opos, const float3& p) const
{
	if (standerPlanned < 0 || owner->moveDef == nullptr)
		return false;

	const float fp = std::max(owner->moveDef->xsize, owner->moveDef->zsize) * SQUARE_SIZE;
	const float len = p.distance2D(opos);
	// those at the goal are the arrival's, as in ReplanRoundStander
	const float look = std::min({len, 4.0f * std::max(fp, GetMaxSpeedDef() * GAME_SPEED) - SQUARE_SIZE, goalPos.distance2D(opos) - StandersAtGoal(fp)});
	if (look <= 0.0f)
		return false;

	return CMoveMath::SupComStandingNearLine(owner, opos, opos + (p - opos) * XZVector * (look / len), HalfSize() * 0.75f, 1) > 0;
}

// MOV-020 R2 (wpc case G): a unit with the waypoint dip (every leg, the first too: 0.5 drift on it, L6191) steers straight at the goal while the straight line to it
// is clear and open ground, instead of onto the planner's square-centre waypoints (a 7-9 deg kick at each hand-over)
bool CSupComGroundMoveType::StraightAtGoal(const float3& opos) const
{
	return wpDip > 0.0f && wpDipFrames > 0 && goalPos.SqDistance2D(opos) > Square(SQUARE_SIZE) && LineOpen(opos, goalPos, SMOOTH_CLEARANCE) && !LineHeld(opos, goalPos);
}

float3 CSupComGroundMoveType::SmoothedWaypoint(const float3& cwp, const float3& opos)
{
	if (StraightAtGoal(opos))
		return goalPos;

	// a gap being queued for has its own way in, along the path (GapQueueTarget; PTH-002-A)
	if (!PathSmoothOn() || pathID == 0 || gqKey >= 0) {
		smoothPathID = 0;
		return cwp;
	}

	const auto reach = [&](const float3& p) {
		return !LineHeld(opos, p) && LineOpen(opos, p, 0.0f) && CellsOpen(opos, p);
	};

	// the engine's waypoints beside and behind the unit on its way to the target are passed: the engine moves on, one a frame
	const auto passed = [&]() {
		if (smoothReach > 0.0f && cwp.y != -1.0f && cwp.SqDistance2D(goalPos) > Square(SQUARE_SIZE) && ((cwp - opos) * XZVector).dot((smoothTarget - opos) * XZVector) <= 0.0f)
			TriggerSkipWayPoint();
	};

	// the target holds to half the way to it, while the first stretch of the line stays open; not looked at for a while
	// (steered at something else meanwhile): chosen again
	// a choice many units may come to in one step waits for the unit's own step of the original's tick (ChooseThisStep); held: until then
	const bool looking = pathID == smoothPathID && gs->frameNum <= smoothFrame + SMOOTH_RECHECK_FRAMES;
	bool wait = false;
	float3 held = cwp;
	if (looking) {
		if (smoothReach <= 0.0f && gs->frameNum < smoothFrame)
			return cwp;

		const float left = smoothTarget.distance2D(opos);
		wait = true;
		if (smoothReach > 0.0f)
			held = smoothTarget;
		if (smoothReach > 0.0f && (smoothNext.y == -1.0f || !KT1::Core::Move::ChooseAgain(left, smoothReach))) {   // the last point: nothing beyond it
			bool open = true;
			if (gs->frameNum >= smoothFrame) {
				smoothFrame = gs->frameNum + SMOOTH_LINE_FRAMES;
				const float probe = KT1::Core::Move::AheadProbe(std::max(footprintX, footprintZ) / SQUARE_SIZE, maxSpeed * GAME_SPEED / SQUARE_SIZE) * SQUARE_SIZE;
				open = reach(opos + (smoothTarget - opos) * XZVector * std::min(probe / left, 1.0f));
			}
			if (open) {
				passed();
				return smoothTarget;
			}
			wait = false;   // the way ahead is shut: another point at once
		}
	} else {
		// a new order. The path of the one before may still be in use: chosen on that one, the new path is a new choice again
		wait = goalPos.SqDistance2D(smoothGoal) > Square(KT1::Core::Move::AHEAD_SAME_GOAL * SQUARE_SIZE);
	}
	if (wait && !KT1::Core::Move::ChooseThisStep(gs->frameNum, owner->id, TICK_STEPS)) {
		if (looking)
			passed();
		return held;
	}
	if (nextPathId == 0)
		smoothGoal = goalPos;

	// read again each time: the engine re-plans a path under the same id
	{
		std::vector<int> starts;
		pathManager->GetPathWayPoints(pathID, smoothPts, starts);
		smoothPathID = pathID;
	}
	smoothReach = 0.0f;
	smoothFrame = gs->frameNum + SMOOTH_RECHECK_FRAMES;

	// a path that ends at the goal ends at its exact place, not at the middle of its square
	const int count = int(smoothPts.size());
	if (count > 0 && smoothPts.back().SqDistance2D(goalPos) <= Square(goalRadius + extraRadius + SQUARE_SIZE))
		smoothPts.back() = goalPos;

	// from the path point nearest the engine's current waypoint on
	int i0 = -1;
	float best = std::numeric_limits<float>::max();

	for (int i = 0; i < count; i++) {
		const float d = smoothPts[i].SqDistance2D(cwp);

		if (d < best) {
			best = d;
			i0 = i;
		}
	}

	if (i0 < 0)
		return cwp;

	// the engine's waypoint may lie behind the unit already: it never turns back to it
	const int from = KT1::Core::Move::LeaveBehind(i0, count,
		[&](int i) { return smoothPts[i].distance2D(opos); },
		[&](int i) { return reach(smoothPts[i]); });
	int k = KT1::Core::Move::FarthestAhead(from + 1, count,
		[&](int i) { return smoothPts[i].distance2D(smoothPts[i + 1]); },
		[&](int i) { return reach(smoothPts[i]); });

	if (k < 0 && from > i0)
		k = from;
	if (k < 0)
		return cwp;

	smoothTarget = smoothPts[k];
	smoothNext = (k + 1 < count)? smoothPts[k + 1]: -OnesVector;
	smoothReach = std::max(smoothTarget.distance2D(opos), 0.1f);
	smoothFrame = gs->frameNum + SMOOTH_LINE_FRAMES;
	passed();
	return smoothTarget;
}

bool CSupComGroundMoveType::SteersAhead() const
{
	return PathSmoothOn() && progressState == Active && pathID != 0 && smoothPathID == pathID && smoothReach > 0.0f && gqKey < 0 && gs->frameNum <= smoothFrame + SMOOTH_RECHECK_FRAMES;
}

// PTH-008 v4 R3, R4c (G0-PTHSLIDE [crowd_short]; L15810): a crowd of four standing tanks short of the goal was driven through
// (4 and 8 cells short: the collision pass leaves out standing units near the goal) or met head on until the order ended (12 and
// 16 cells), and a line of six with the goal behind it was driven through (D4): the raw line and the direct steer test
// structures only. Two or more standing units on the way ahead, with gaps narrower than the mover between them, are a crowd: it
// is gone round on one side, close beside it, from its near corner to its far one, then on to the goal. The side is the one
// away from the crowd's centre (R2: the start offset), the shorter way when centred, the right on a tie; it is kept to the far
// corner (R1: no switch). A crowd round or beside the goal is left to ClassifyCoveredGoal (R4, R4b). Only where the way round is
// open (terrain, structures, other standing units); else as before. Switch SupComCrowdDetour, default 1
static constexpr float DETOUR_LOOK = 16.0f * SQUARE_SIZE;   // DESIGN: how far ahead a crowd on the way is looked for
static constexpr float DETOUR_GROW = 8.0f * SQUARE_SIZE;    // DESIGN: how far beyond that the rest of the crowd is gathered
static constexpr float DETOUR_CLEAR = 0.5f * SQUARE_SIZE;   // DESIGN: the gap kept to the crowd's footprints going round it
static constexpr int DETOUR_CHECK_FRAMES = KT1::Core::Rate::Of30(8, GAME_SPEED);               // DESIGN: re-looked for this often while no detour is under way
static constexpr float DETOUR_GATHER_MAX = 64.0f * SQUARE_SIZE;  // DESIGN: the widest circle a crowd is gathered in (PTH-001-J's row is 24 cells long)
static bool CrowdDetourOn() { static const SupComSimSwitch::Switch on{"SupComCrowdDetour", true}; return on; }
// PTH-002 R3a, PTH-002-I: a single standing unit on the way is gone round from a distance as well, not slid round at contact
// (Core/Move/Standers.h). PARITY: the original's look ahead (CAiPathNavigator::UpdateCurrentPosition, each 7th tick, up to 4 x
// the larger of footprint and top speed) plans again for any unit that does not move, one or many. Mod option
// SupComGoRoundSingle, default 1 (0: one unit is left to the slide at contact, as before)
static int DetourSeeds() { static const SupComSimSwitch::Switch single{"SupComGoRoundSingle", true}; return KT1::Core::Move::StandersGoneRound(single); }

bool CSupComGroundMoveType::CrowdDetour(const float3& opos, float3& aim)
{
	if (!CrowdDetourOn() || progressState != Active || owner->moveDef == nullptr)
		return false;
	if (AtCoveredGoal()) {
		scDetourSide = 0;   // one cut off here does not come back should the goal be free later
		return false;
	}

	// the mover's half footprint: at least its unit def's (the commander's move class is 1x1, its footprint 2x2)
	float ownHx = 0.0f, ownHz = 0.0f;
	FootHalf(owner, ownHx, ownHz);
	const float half = std::max(HalfSize(), std::max(ownHx, ownHz));

	if (scDetourSide != 0 && !scDetourGoal.same(goalPos))
		scDetourSide = 0;

	// under way: the near corner, then the far corner (the side kept), then the goal
	if (scDetourSide != 0) {
		// held up on the way round (a unit came into it): given up, looked at again a second later. Before that, once a unit parks on the way
		// to the corner. PARITY: faf-re CAiPathNavigator.cpp:1684-1718: each 7th tick the way ahead is looked at, 4 x the larger of footprint
		// and top speed, and planned again when a unit stands on it. Switch SupComDetourRelook, default 1
		static const SupComSimSwitch::Switch relookOn{"SupComDetourRelook", true};
		const auto standerAhead = [&]() {
			if (!relookOn || (gs->frameNum + owner->id) % KT1::Core::Move::StanderRelookSteps(GAME_SPEED) != 0)
				return false;
			const float3 to = (((scDetourStage == 0)? scDetourNear: scDetourFar) - opos) * XZVector;
			const float look = 4.0f * std::max(2.0f * half, GetMaxSpeedDef() * GAME_SPEED), len = to.Length2D();
			// DESIGN: three quarters of the half footprint, as in ReplanRoundStander: a unit that is only brushed is slid past
			return CMoveMath::SupComStandingNearLine(owner, opos, opos + to * std::min(1.0f, look / std::max(len, 1e-3f)), half * 0.75f, 1) != 0;
		};
		if (scBlockedFrames >= GAME_SPEED || standerAhead()) {
			scDetourSide = 0;
			scDetourCheckFrame = gs->frameNum + GAME_SPEED;
			return false;
		}
		if (scDetourStage == 0) {
			const bool atNear = (opos.SqDistance2D(scDetourNear) <= Square(SQUARE_SIZE * 0.5f));
			if (atNear || CMoveMath::SupComStandingNearLine(owner, opos, scDetourFar, half, 1) == 0)
				scDetourStage = 1;
		}
		if (scDetourStage == 1) {
			const float3 past = (opos - scDetourFar) * XZVector;
			if (past.SqLength2D() <= Square(SQUARE_SIZE * 0.5f) || past.dot(scDetourDir) >= 0.0f) {
				if (YieldLog())
					LOG("[SupComSteer] f=%d unit %d round the crowd: past its far corner (%.0f, %.0f)", gs->frameNum, owner->id, scDetourFar.x, scDetourFar.z);
				scDetourSide = 0;
				scDetourCheckFrame = gs->frameNum + DETOUR_CHECK_FRAMES;
				scDetourPastFrame = gs->frameNum + GAME_SPEED;
				return false;
			}
		}
		aim = (scDetourStage == 0)? scDetourNear: scDetourFar;
		return true;
	}

	if (scDetourGoal.same(goalPos) && gs->frameNum < scDetourCheckFrame)
		return false;
	scDetourGoal = goalPos;
	scDetourCheckFrame = gs->frameNum + DETOUR_CHECK_FRAMES;

	struct Box { float x, z, hx, hz; bool in; };
	std::vector<Box> boxes;
	const auto gather = [&](const float3& centre, float radius) {
		boxes.clear();
		QuadFieldQuery q;
		q.threadOwner = ThreadPool::GetThreadNum();
		quadField.GetUnitsExact(q, centre, radius);
		for (const CUnit* o: *q.units) {
			if (o->IsFlying() || !CMoveMath::SupComStandingUnit(o, owner))
				continue;
			float hx = 0.0f, hz = 0.0f;
			FootHalf(o, hx, hz);
			boxes.push_back({o->pos.x, o->pos.z, hx, hz, false});
		}
	};

	// nothing standing near: nothing to go round, and no line or route is read
	gather(opos, DETOUR_LOOK + half + DETOUR_GROW);
	if (boxes.empty())
		return false;

	// march cost: the lines below run to the goal and to each route point, whatever their length. First: is enough standing on the way
	// to any point the look can be judged against (its boxes are all among those gathered above)? If not, it ends with none on the way
	if ((CrowdFast() & 16) != 0) {
		const auto onWay = [&](const float3& to) {
			const float3 delta = (to - opos) * XZVector;
			const float dist = delta.Length2D();
			if (dist < 2.0f * half + SQUARE_SIZE)
				return false;
			const float3 end = opos + (delta / dist) * std::min(dist, DETOUR_LOOK);
			return std::count_if(boxes.begin(), boxes.end(), [&](const Box& b) {
				return CMoveMath::SupComSegRectDistSq(opos, end, b.x, b.z, b.hx, b.hz) < Square(half); }) >= DetourSeeds();
		};
		if (!onWay(goalPos)) {
			// near enough for any way at all, then the route's points as FarthestSeen takes them
			if (std::none_of(boxes.begin(), boxes.end(), [&](const Box& b) {
					return CMoveMath::SupComSegRectDistSq(opos, opos, b.x, b.z, b.hx, b.hz) < Square(DETOUR_LOOK + half + SQUARE_SIZE); }))
				return false;
			std::vector<float3> route;
			RouteAhead(route);
			bool any = false;
			for (size_t i = 0; !any && i < route.size() && opos.SqDistance2D(route[i]) <= Square(DETOUR_GATHER_MAX); i++)
				any = onWay(route[i]);
			if (!any)
				return false;
		}
	}

	// PTH-002-I: a goal that is not on a straight line (the path bends round terrain or a structure) is judged up to the
	// farthest route point seen in one, so a unit standing before the bend is gone round as well
	float3 aimAt = goalPos;
	if (!LineFits(opos, goalPos, true)) {
		std::vector<float3> route;
		RouteAhead(route);
		const int i = KT1::Core::Move::FarthestSeen(int(route.size()),
			[&](int k) { return LineFits(opos, route[k], true); },
			[&](int k) { return opos.SqDistance2D(route[k]) <= Square(DETOUR_GATHER_MAX); });
		if (i >= 0)
			aimAt = route[i];
	}

	const float3 toGoal = (aimAt - opos) * XZVector;
	const float len = toGoal.Length2D();
	if (len < 2.0f * half + SQUARE_SIZE)
		return false;
	const float3 u = toGoal / len;
	const float3 v = float3(-u.z, 0.0f, u.x);   // the right of the way (+z when heading +x)
	const float look = std::min(len, DETOUR_LOOK);
	const float3 lookEnd = opos + u * look;

	const float3 qc = (opos + lookEnd) * 0.5f;
	float qr = look * 0.5f + half + DETOUR_GROW;
	int seeds = 0;

	// PTH-001 v3 R8 (PTH-001-J: a row of 12 standing tanks across the way): the crowd is gathered until it is whole. Gathered
	// within a fixed circle round the way ahead, a long row was cut at the circle's edge, and the way round each cut end ran
	// into the rest of the row: no side was open and the mover stopped at the row. The circle grows while a crowd unit lies
	// near its edge, up to DETOUR_GATHER_MAX
	for (;;) {
		gather(qc, qr);

		// on the way: a footprint nearer than the mover's half footprint to the line ahead; two or more make a crowd (one is
		// the slide's, R1; with SupComGoRoundSingle it is gone round too)
		seeds = 0;
		for (Box& b: boxes) {
			if (CMoveMath::SupComSegRectDistSq(opos, lookEnd, b.x, b.z, b.hx, b.hz) < Square(half)) {
				b.in = true;
				seeds++;
			}
		}
		if (seeds < DetourSeeds())
			return false;

		// the rest of the crowd: standing units with a gap the mover cannot pass with the detour's clearance on both sides to
		// one already in it (PTH-001-J: the row with one tank missing is one crowd, not two); a set: the same on every client
		for (bool grew = true; grew; ) {
			grew = false;
			for (Box& b: boxes) {
				if (b.in)
					continue;
				for (const Box& c: boxes) {
					if (!c.in)
						continue;
					const float gx = std::max(math::fabs(b.x - c.x) - b.hx - c.hx, 0.0f);
					const float gz = std::max(math::fabs(b.z - c.z) - b.hz - c.hz, 0.0f);
					if (gx * gx + gz * gz < Square(2.0f * (half + DETOUR_CLEAR))) {
						b.in = true;
						grew = true;
						break;
					}
				}
			}
		}

		if (qr >= DETOUR_GATHER_MAX)
			break;
		// a crowd unit near the edge may have neighbours outside: gather again in a wider circle
		const float edge = qr - 2.0f * (half + DETOUR_CLEAR);
		bool atEdge = false;
		for (const Box& b: boxes) {
			if (b.in && (Square(b.x - qc.x) + Square(b.z - qc.z) > Square(std::max(edge - std::max(b.hx, b.hz), 0.0f)))) {
				atEdge = true;
				break;
			}
		}
		if (!atEdge)
			break;
		qr = std::min(qr * 2.0f, DETOUR_GATHER_MAX);
	}

	// the crowd's extent along the way (u) and across it (v), from the unit
	float u0 = std::numeric_limits<float>::max(), u1 = -u0, v0 = u0, v1 = -u0;
	for (const Box& b: boxes) {
		if (!b.in)
			continue;
		for (int c = 0; c < 4; c++) {
			const float px = b.x + ((c & 1)? b.hx: -b.hx) - opos.x;
			const float pz = b.z + ((c & 2)? b.hz: -b.hz) - opos.z;
			const float pu = px * u.x + pz * u.z, pv = px * v.x + pz * v.z;
			u0 = std::min(u0, pu); u1 = std::max(u1, pu);
			v0 = std::min(v0, pv); v1 = std::max(v1, pv);
		}
	}
	// short of the goal: its far edge at least a half footprint before it (a crowd round or beside the goal is R4's)
	const KT1::Core::Move::WayRound way = KT1::Core::Move::RoundStanders(u0, u1, v0, v1, half, DETOUR_CLEAR, len);
	if (!way.shortOfGoal)
		return false;
	// PTH-001 v3 R8 (PTH-001-J): close to the crowd (no room for a near corner ahead) the way round starts sideways along its
	// near edge from where the unit is; the straight line to the far corner cut through the crowd, so no side was ever open
	const float nuAt = way.nearU;

	for (int k = 0; k < 2; k++) {
		const int s = (k == 0)? way.first: -way.first;
		const float sv = (s > 0)? way.rightV: way.leftV;
		const float3 nearP = opos + u * nuAt + v * sv;
		const float3 farP = opos + u * way.farU + v * sv;

		const char* why = nullptr;
		if (FootprintBlocked(farP) || FootprintOnStructure(farP))
			why = "far corner blocked";
		else if (FootprintBlocked(nearP) || FootprintOnStructure(nearP))
			why = "near corner blocked";
		else if (!LineFits(opos, nearP, true))
			why = "no line to the near corner";
		else if (!LineFits(nearP, farP, true))
			why = "no line along the crowd";
		else if (!LineFits(farP, aimAt, true))
			why = "no line from the far corner to the goal";
		else if (CMoveMath::SupComStandingNearLine(owner, opos, nearP, half, 1) != 0)
			why = "a standing unit on the way to the near corner";
		else if (CMoveMath::SupComStandingNearLine(owner, nearP, farP, half, 1) != 0)
			why = "a standing unit along the crowd";
		if (why != nullptr) {
			if (YieldLog())
				LOG("[SupComSteer] f=%d unit %d crowd %s side refused: %s; near (%.0f, %.0f), far (%.0f, %.0f); crowd u %.1f..%.1f v %.1f..%.1f", gs->frameNum, owner->id, (s > 0)? "right": "left", why, nearP.x, nearP.z, farP.x, farP.z, u0, u1, v0, v1);
			continue;
		}

		scDetourSide = s;
		scDetourNear = nearP;
		scDetourFar = farP;
		scDetourDir = u;
		scDetourAim = aimAt;
		scDetourStage = 0;
		if (YieldLog())
			LOG("[SupComSteer] f=%d unit %d round a crowd of %d standing units (%d on the way): %s side, near (%.0f, %.0f), far (%.0f, %.0f); crowd u %.1f..%.1f v %.1f..%.1f of %.1f to the goal",
				gs->frameNum, owner->id, int(std::count_if(boxes.begin(), boxes.end(), [](const Box& b) { return b.in; })), seeds, (s > 0)? "right": "left",
				nearP.x, nearP.z, farP.x, farP.z, u0, u1, v0, v1, len);
		aim = nearP;
		return true;
	}

	// one standing unit with no way round it (a held gap, a wall beside it): the slide at contact as before, looked at again at
	// the original's interval (the line on to the goal is the costly test)
	if (seeds == 1)
		scDetourCheckFrame = gs->frameNum + KT1::Core::Move::StanderRelookSteps(GAME_SPEED);
	if (YieldLog())
		LOG("[SupComSteer] f=%d unit %d a crowd on the way (%d standing), no open way round it", gs->frameNum, owner->id, seeds);
	return false;
}

// PTH-008 R4 (REQ: G0-PTHSLIDE [crowd_on_goal], SLC-04): to a goal it crosses the unit comes up to the near end of the lane, then goes through the goal
// point to the stop beyond (coverCross, the move's goal). Straight at that stop, a unit that came at an angle to the lane passed 1.7 to 1.8
// cells beside the goal (PTH-008-DA). Switch SupComCrossLane, default 1
bool CSupComGroundMoveType::CoverCrossAim(const float3& opos, float3& aim)
{
	static const SupComSimSwitch::Switch on{"SupComCrossLane", true};
	if (!on || !CoverCrossing() || coverRouteAt >= int(coverRoute.size()) || opos.SqDistance2D(coverFor) > Square(COVER_CONTACT_REACH + DETOUR_LOOK))
		return false;
	// held up on the way (a unit came into it): straight on, for this order
	if (scBlockedFrames >= GAME_SPEED) {
		coverRouteAt = int(coverRoute.size());
		return false;
	}
	while (coverRouteAt < int(coverRoute.size()) && opos.SqDistance2D(coverRoute[coverRouteAt]) <= Square(SQUARE_SIZE * 0.5f))
		coverRouteAt++;
	if (coverRouteAt >= int(coverRoute.size()))
		return false;
	aim = coverRoute[coverRouteAt];
	return LineFits(opos, aim, true);
}

// A giant walks through buildings (MoveDef::supcomIgnoreStructures); on its way to `target` it skirts the large ones where that is a small
// effort (owner, 2027-01-02; Core/Move/GiantWay.h). Where to steer instead; `target` itself: straight on, as every other unit
// and as with mod option SupComGiantSkirt=0. Worker threads call this: it writes this mover's own values only
float3 CSupComGroundMoveType::GiantAim(const float3& target, const float3& opos)
{
	namespace GW = KT1::Core::Move::GiantWay;
	static const SupComSimSwitch::Switch on{"SupComGiantSkirt", true};
	const MoveDef* md = owner->moveDef;
	if (!on || md == nullptr || !md->supcomIgnoreStructures || progressState != Active)
		return target;

	const GW::Point p{opos.x, opos.z}, to{target.x, target.z};
	if (GW::Follow(giantTrack, p, {goalPos.x, goalPos.z}, to, gs->frameNum)) {
		constexpr float REACH = GW::STEPS * GW::CELL + GW::LANES * GW::CELL;
		const float half = std::min(footprintX, footprintZ) * 0.5f;
		const float3 ahead = (target - opos) * XZVector;
		const float look = std::min(ahead.Length2D(), REACH);
		const float3 mid = opos + float3(ahead).SafeNormalize2D() * (look * 0.5f);

		std::vector<GW::Box> boxes;
		QuadFieldQuery q;
		q.threadOwner = ThreadPool::GetThreadNum();
		quadField.GetImmobileUnitsExact(q, mid, look * 0.5f + GW::LANES * GW::CELL + half);
		for (const CUnit* u: *q.units) {
			if (!u->immobile || u->isDead || !GW::Large(u->xsize, u->zsize))
				continue;
			boxes.push_back({u->pos.x, u->pos.z, u->xsize * SQUARE_SIZE * 0.5f, u->zsize * SQUARE_SIZE * 0.5f});
		}
		GW::Look(giantTrack, p, boxes, half, gs->frameNum, GAME_SPEED);
		const bool bent = giantTrack.aims;

		// only where the ground is open on the way there and from there on
		if (giantTrack.aims) {
			const float3 aim(giantTrack.aimX, 0.0f, giantTrack.aimZ);
			const float3 on2 = (target - aim) * XZVector;
			const float3 then = aim + on2 * std::min(1.0f, REACH / std::max(on2.Length2D(), 1.0f));
			giantTrack.aims = LineFits(opos, aim, false, true) && LineFits(aim, then, false, true);
		}
		if (YieldLog())
			LOG("[SupComGiant] f=%d unit %d at (%.0f, %.0f) target (%.0f, %.0f) goal (%.0f, %.0f) line from (%.0f, %.0f), %d buildings, half %.0f, spent %.0f of %.0f: bent %d, open %d, aim (%.0f, %.0f)%s", gs->frameNum, owner->id,
				opos.x, opos.z, target.x, target.z, goalPos.x, goalPos.z, giantTrack.ax, giantTrack.az, int(boxes.size()), half, giantTrack.spent, giantTrack.budget, int(bent), int(giantTrack.aims), giantTrack.aimX, giantTrack.aimZ,
				FollowingLeader()? ", follows": "");
	}
	return giantTrack.aims? float3(giantTrack.aimX, target.y, giantTrack.aimZ): target;
}

void CSupComGroundMoveType::SetWaypointDir(const float3& cwp, const float3& opos)
{
	// FRM-006: a follower steers straight at the place that moves with its leader; on the place it keeps its heading
	if (FollowingLeader()) {
		if (YieldLog() && owner->moveDef != nullptr && owner->moveDef->supcomIgnoreStructures && gs->frameNum % GAME_SPEED == 0)
			LOG("[SupComGiant] f=%d unit %d at (%.0f, %.0f) place (%.0f, %.0f) goal (%.0f, %.0f)", gs->frameNum, owner->id, opos.x, opos.z, followAim.x, followAim.z, goalPos.x, goalPos.z);
		if (followAim.SqDistance2D(opos) > Square(float(SQUARE_SIZE))) {
			// a giant in a row looks along its own way to its end place, as far as the moving place lies that way too
			float3 aim = followAim;
			if (KT1::Core::Move::GiantWay::KeepsWay({opos.x, opos.z}, {goalPos.x, goalPos.z}, {followAim.x, followAim.z})) {
				if (const float3 giant = GiantAim(goalPos, opos); giantTrack.aims)
					aim = giant;
			}
			CGroundMoveType::SetWaypointDir(TrafficAim(aim, opos), opos);
		}
		return;
	}

	// playtest bug 32: off the platform by the ramp (StartMoving). Its own factory does not count as a wall while the unit is inside, so the
	// straight line to the goal below would lead through it
	if (rawFromFactory && useRawMovement && progressState == Active && !earlyCurrWayPoint.same(goalPos)) {
		CGroundMoveType::SetWaypointDir(cwp, opos);
		return;
	}

	// PTH-008 v5 R4e: round a crowd to the way in to its clear goal
	if (float3 routeAim; CoverRouteAim(opos, routeAim)) {
		// waypoints left behind on the way round are skipped, as in CrowdDetour's
		if (earlyCurrWayPoint.y != -1.0f && ((cwp - opos) * XZVector).dot((routeAim - opos) * XZVector) < 0.0f)
			TriggerSkipWayPoint();
		CGroundMoveType::SetWaypointDir(routeAim, opos);
		return;
	}
	// PTH-008 R4: in by the lane through a covered goal
	if (float3 laneAim; CoverCrossAim(opos, laneAim)) {
		if (earlyCurrWayPoint.y != -1.0f && ((cwp - opos) * XZVector).dot((laneAim - opos) * XZVector) < 0.0f)
			TriggerSkipWayPoint();
		CGroundMoveType::SetWaypointDir(laneAim, opos);
		return;
	}
	// PTH-008 v4 R3, R4c: round a crowd of standing units on the way, short of the goal
	// PTH-002-B: waiting beside the lane; once there, facing the way it goes on
	if (gqAside && gqKey >= 0 && progressState == Active) {
		CGroundMoveType::SetWaypointDir((gqStand.SqDistance2D(opos) > Square(SQUARE_SIZE * 0.5f))? gqStand: (opos + gqDir * HalfSize() * 2.0f), opos);
		return;
	}

	{
		float3 detourAim;
		if (CrowdDetour(opos, detourAim)) {
			// the path's waypoints beside the crowd fall behind on the way round: move the engine on past them (one a frame), or
			// past the far corner it turns back to them (PTH-008 C medium 16, large: back into the crowd)
			if (earlyCurrWayPoint.y != -1.0f && ((cwp - opos) * XZVector).dot(scDetourDir) < 0.0f)
				TriggerSkipWayPoint();
			CGroundMoveType::SetWaypointDir(detourAim, opos);
			return;
		}
		// just past the far corner: waypoints still behind are skipped and the unit steers at the goal meanwhile
		if (scDetourPastFrame > gs->frameNum) {
			if (scDetourGoal.same(goalPos) && progressState == Active && earlyCurrWayPoint.y != -1.0f && ((cwp - opos) * XZVector).dot(scDetourDir) < 0.0f) {
				TriggerSkipWayPoint();
				CGroundMoveType::SetWaypointDir(TrafficAim(scDetourAim, opos), opos);
				return;
			}
			scDetourPastFrame = 0;
		}
	}

	// SupComRouteFollow (PTH-007 v2 R2): steer at the aim point the follower chose (single-threaded, before this pass); the
	// direct-to-goal and smoothing shortcuts are not used: the aim point is the farthest of the next route points in a straight line
	if (RouteFollowOn() && rfActive && rfAimIdx >= 0 && progressState == Active) {
		const float3 target = GiantAim(FitWaypoint(rfAim), opos);
		CGroundMoveType::SetWaypointDir(OffWall(GapQueueTarget(rfAim, opos, target), target, opos), opos);
		return;
	}

	// a clear straight line to the goal is driven directly, not through the path's waypoints
	if (progressState == Active && owner->commandAI->commandQue.size() <= 1 && DirectLineClear()) {
		if (YieldLog() && !goalPos.same(scLogTarget)) {
			scLogTarget = goalPos;
			LOG("[SupComSteer] f=%d unit %d direct to goal (%.0f, %.0f) from (%.0f, %.0f)", gs->frameNum, owner->id, goalPos.x, goalPos.z, opos.x, opos.z);
		}
		const float3 aim = GiantAim(goalPos, opos);
		CGroundMoveType::SetWaypointDir(OffWall((gqKey >= 0 && gqWidth > 0.0f)? GapQueueTarget(goalPos, opos, goalPos): TrafficAim(aim, opos), aim, opos), opos);
		return;
	}

	// the engine's waypoints can lie where this move type's centred footprint does not fit (beside a wall: the engine
	// places an even-sized footprint off its centre), or round a corner the footprint cannot cut: repair them locally
	float3 target = FitWaypoint(SmoothedWaypoint(cwp, opos));
	if (YieldLog() && !target.same(scLogTarget)) {
		scLogTarget = target;
		LOG("[SupComSteer] f=%d unit %d path waypoint (%.0f, %.0f) fitted (%.0f, %.0f) from (%.0f, %.0f)", gs->frameNum, owner->id, cwp.x, cwp.z, target.x, target.z, opos.x, opos.z);
	}

	// queued for a gap in terrain with the waypoint still behind it, from its straight way there: that one is skipped, and it drives at the gap
	if (GapRouteOn() && gqKey >= 0 && gqFrame >= 0 && gqWidth <= 0.0f && progressState == Active && cwp.y != -1.0f && cwp.SqDistance2D(goalPos) > Square(SQUARE_SIZE)) {
		const float s = (gqPos - opos).dot(gqDir);
		if (KT1::Core::Move::LagsBehind((gqPos - cwp).dot(gqDir), s)) {
			const float mouth = HalfSize() * 2.0f * GAPQ_MOUTH;
			const float3 on = gqPos - gqDir * ((s > 0.0f)? std::min(s, mouth): -mouth);
			if (LineFits(opos, on, false)) {
				TriggerSkipWayPoint();
				CGroundMoveType::SetWaypointDir(OffWall((s > 0.0f)? GapQueueTarget(gqPos, opos, gqPos): on, gqPos, opos), opos);
				return;
			}
		}
	}

	// at a repaired waypoint the engine does not see its own as reached (it skips only within 7 elmos): ask it to
	// move on to the next one
	if (!target.same(cwp) && target.SqDistance2D(opos) < Square(SQUARE_SIZE * 0.5f))
		TriggerSkipWayPoint();

	if (gqKey < 0) {
		const float3 aim = GiantAim(target, opos);
		// beside a building the path's own points fall behind: on past them, one a frame
		if (giantTrack.aims && cwp.y != -1.0f && cwp.SqDistance2D(goalPos) > Square(SQUARE_SIZE) && ((cwp - opos) * XZVector).dot((target - opos) * XZVector) < 0.0f)
			TriggerSkipWayPoint();
		target = aim;
	}
	CGroundMoveType::SetWaypointDir(OffWall((gqKey < 0)? TrafficAim(target, opos): GapQueueTarget(cwp, opos, target), target, opos), opos);
}

// offsets of up to three squares around a point, nearest first. Worker threads call this (FollowPath ->
// SetWaypointDir -> FitWaypoint), so the list is built once by the thread-safe initialisation of a local static;
// filling it lazily raced (heap corruption, and a list that could differ between runs: Q107)
static const std::vector<float3>& NearOffsets()
{
	static const std::vector<float3> offsets = [] {
		std::vector<float3> v;

		for (int dz = -3; dz <= 3; dz++) {
			for (int dx = -3; dx <= 3; dx++) {
				if (dx != 0 || dz != 0)
					v.emplace_back(dx * SQUARE_SIZE * 0.5f, 0.0f, dz * SQUARE_SIZE * 0.5f);
			}
		}
		std::stable_sort(v.begin(), v.end(), [](const float3& a, const float3& b) { return (a.SqLength2D() < b.SqLength2D()); });
		return v;
	}();

	return offsets;
}

bool CSupComGroundMoveType::LineFits(const float3& a, const float3& b, bool structures, bool ground) const
{
	const float3 d = (b - a) * XZVector;
	const int steps = std::max(1, int(math::ceil(d.Length2D() / (SQUARE_SIZE * 0.25f))));
	const int thread = ThreadPool::GetThreadNum();
	const int asx = int(a.x / SQUARE_SIZE), asz = int(a.z / SQUARE_SIZE);
	const bool startOn = structures && StructEscapeOn() && CMoveMath::IsBlockedStructure(*owner->moveDef, asx, asz, owner, thread) != 0;

	// the structure test the engine's step test makes (UpdatePos: the move def's footprint round the centre square)
	// AI-005-F: a start square already on a structure does not close the line (the line may leave it)
	using KT1::Core::Move::MapSquare;
	using KT1::Core::Move::SquareBox;
	return KT1::Core::Move::LineClear(steps, structures, (CrowdFast() & 16) == 0,
		[&](int k) { return a + d * (float(k) / steps); },
		[&](const float3& p, SquareBox& box) { return !ground || FootprintBox(p, box); },
		[&](const SquareBox& box) { return ground && SquaresImpassable(box); },
		[&](const float3& p) { return MapSquare{int(p.x / SQUARE_SIZE), int(p.z / SQUARE_SIZE)}; },
		[&](const MapSquare& s) {
			return !(startOn && s.x == asx && s.z == asz) && CMoveMath::IsBlockedStructure(*owner->moveDef, s.x, s.z, owner, thread) != 0;
		});
}

// PTH-004-F (KT1::Core::Move::NextObstacle): the side a standing unit is passed on is kept for that one, and for those that stand so close to it
// that no way leads between; the next one on the way has its own
void CSupComGroundMoveType::ForgetSlideSide()
{
	if (owner->moveDef == nullptr)
		return;

	const float half = std::max(owner->moveDef->xsize, owner->moveDef->zsize) * SQUARE_SIZE * 0.5f;
	QuadFieldQuery q;
	q.threadOwner = ThreadPool::GetThreadNum();
	quadField.GetUnitsExact(q, owner->pos, half * 2.0f + 2.0f * SQUARE_SIZE, false);

	const CUnit* at = nullptr;
	for (const CUnit* u: *q.units) {
		if (!CMoveMath::SupComStandingUnit(u, owner) || u->IsFlying())
			continue;
		const float now = owner->pos.SqDistance2D(u->pos);
		const float best = (at != nullptr)? owner->pos.SqDistance2D(at->pos): now;
		if (at == nullptr || now < best || (now == best && u->id < at->id))
			at = u;
	}
	if (at == nullptr)
		return;

	const float atHalf = std::max(at->moveDef->xsize, at->moveDef->zsize) * SQUARE_SIZE * 0.5f;
	if (scSlideHalf > 0.0f && KT1::Core::Move::NextObstacle(at->pos.x - scSlideAt.x, at->pos.z - scSlideAt.z, scSlideHalf + atHalf, half * 2.0f))
		scSlideSide = 0;
	scSlideAt = at->pos;
	scSlideHalf = atHalf;
}

float3 CSupComGroundMoveType::OffWall(const float3& aim, const float3& plain, const float3& opos) const
{
	// synced mod option SupComOffWall, default 1 (0: the aim is kept)
	static const SupComSimSwitch::Switch on{"SupComOffWall", true};
	if (!on || scStructFrames == 0 || progressState != Active)   // kept until the unit is a square away (SupComStructMemory)
		return aim;

	// only the first squares of the way: what lies further on is the path's
	using KT1::Core::Move::AimPoint;
	const auto fits = [&](AimPoint a, AimPoint b) {
		const float3 from(a.x, opos.y, a.z);
		const float3 way(b.x - a.x, 0.0f, b.z - a.z);
		const float len = way.Length2D();
		return (len <= 0.0f || LineFits(from, from + way * (std::min(len, HalfSize() * 2.0f + SQUARE_SIZE) / len), true));
	};
	const AimPoint pos{opos.x, opos.z};
	if (fits(pos, {aim.x, aim.z}))   // the step aside for another unit too, where there is room for it
		return aim;

	AimPoint gap{};
	const float s = (gqKey >= 0)? (gqPos - opos).dot(gqDir): 0.0f;
	if (s > 0.0f) {
		const float3 across = gqPos - gqDir * s;
		gap = {across.x, across.z};
	}
	const AimPoint to = KT1::Core::Move::OffWallAim(pos, {plain.x, plain.z}, {aim.x, aim.z}, (s > 0.0f)? &gap: nullptr, fits);
	return float3(to.x, aim.y, to.z);
}

// the nearest point to the waypoint (within a square and a half) where the footprint fits
float3 CSupComGroundMoveType::NearestFit(const float3& wp) const
{
	float3 fit = wp;

	if (FootprintBlocked(wp)) {
		for (const float3& o: NearOffsets()) {
			if (!FootprintBlocked(wp + o)) {
				fit = wp + o;
				break;
			}
		}
	}

	return fit;
}

float3 CSupComGroundMoveType::FitWaypoint(const float3& wp) const
{
	// PTH-008-E (L15810): round a wall row's end the path (1 x 1 planner) runs along the square boundary beside the end section,
	// so the centre square of a unit coming level with it is the section's: the step is refused by the structure, the next
	// frame moves a little, and the corner search below (terrain only) kept the straight line, so the unit stood at the
	// corner until its order ended. After a structure refusal the lines here also keep the engine's footprint off structure
	// squares. Switch SupComStructCorner, default 1
	const bool structures = StructCornerOn() && scStructFrames > 0;

	if (scBlockedFrames == 0) {
		// no point of the path can be driven at in a straight line (SmoothedWaypoint): the engine went on to one behind the corner while the unit
		// was still beside the gap. It slid along the wall, no step was refused, and it stayed there until its order ended (PTH-002-A with a
		// tank half as wide as the gap, L22929). Synced mod option SupComMendShut, default 0: with it a real tank arrives less often (7 10 10 8 3 of 10, seeds 1 to 5)
		static const SupComSimSwitch::Switch mendShut{"SupComMendShut", false};
		const float3 fit = NearestFit(wp);
		if (!mendShut || gqKey >= 0 || progressState != Active || pathID == 0 || smoothPathID != pathID || smoothReach > 0.0f)
			return fit;
		return WayInTo(fit, structures);
	}

	const int fast = CrowdFast();
	if ((fast & 2) == 0) {
		const float3 fit = NearestFit(wp);
		return LineFits(owner->pos, fit, structures)? fit: RoundCorner(fit, structures);
	}

	const float3 aim = PressedWaypoint(wp, structures);
	if ((fast & 4) != 0) {
		const float3 fit = NearestFit(wp);
		const float3 fresh = LineFits(owner->pos, fit, structures)? fit: RoundCorner(fit, structures);
		if (fresh.x != aim.x || fresh.z != aim.z)
			LOG_L(L_ERROR, "[KT1Crowd] MISMATCH pressed f=%d unit=%d (%.2f, %.2f) fresh (%.2f, %.2f)", gs->frameNum, owner->id, aim.x, aim.z, fresh.x, fresh.z);
	}
	return aim;
}

std::array<float, 12> CSupComGroundMoveType::GroundInputs(const float3& wp) const
{
	// the path bounds where they apply to this unit
	const MoveDef* md = owner->moveDef;
	const float3& pos = owner->pos;
	const auto& bounds = KT1::Core::TerrainTypes::PathBounds();
	const bool bounded = bounds.Applies(pos.x, pos.z, std::max(md->xsize, md->zsize) * SQUARE_SIZE);
	return {wp.x, wp.y, wp.z, pos.x, pos.y, pos.z, float(footprintX), float(footprintZ),
		bounded? bounds.x0: 1.0f, bounded? bounds.z0: 1.0f, bounded? bounds.x1: 0.0f, bounded? bounds.z1: 0.0f};
}

// march cost (KT1CrowdFast 2): a unit whose steps are refused asks the same way to the same point each step, over the whole of a long
// line. What the ground says is kept until the unit, its facing's axis, the point or the terrain changes. What structures say is asked
// each time: it changes with their state too, which nothing counts
float3 CSupComGroundMoveType::PressedWaypoint(const float3& wp, bool structures) const
{
	PressedMemo& m = pressedMemo;
	const std::array<float, 12> inputs = GroundInputs(wp);
	const bool alongX = (math::fabs(flatFrontDir.x) > math::fabs(flatFrontDir.z));
	const unsigned int terrain = KT1::Core::Move::terrainVersion;

	if (m.terrain != terrain || m.moveDef != owner->moveDef || m.alongX != alongX || m.inputs != inputs) {
		m.fit = NearestFit(wp);
		m.open = LineFits(owner->pos, m.fit);
		m.searched = false;
		m.inputs = inputs;
		m.moveDef = owner->moveDef;
		m.terrain = terrain;
		m.alongX = alongX;
	}

	if (m.open && (!structures || LineFits(owner->pos, m.fit, true, false)))
		return m.fit;
	if (structures)
		return RoundCorner(m.fit, true);
	if (!m.searched) {
		m.aim = RoundCorner(m.fit, false);
		m.searched = true;
	}
	return m.aim;
}

// the point itself where the line to it is open, else the place to turn in to it from (KT1::Core::Move::WayIn)
float3 CSupComGroundMoveType::WayInTo(const float3& fit, bool structures) const
{
	static constexpr int WAY_IN_SIDE = 6;   // DESIGN: lines looked at to the side of the unit, the last one through the point
	static constexpr int STEPS = 12;   // DESIGN: places looked at on each way, at most a square apart (cost); a point further off is the path's

	const float3& pos = owner->pos;
	const float3 way = (fit - pos) * XZVector;
	const float len = std::max(math::fabs(way.x), math::fabs(way.z));
	if (len > SQUARE_SIZE * STEPS || LineFits(pos, fit, structures))
		return fit;

	const auto place = [&](int w, int k, int m) {
		const float back = 1.0f - float(k) / STEPS, over = float(m) / WAY_IN_SIDE;
		return (w == 0)? float3(pos.x + way.x * back, fit.y, pos.z + way.z * over): float3(pos.x + way.x * over, fit.y, pos.z + way.z * back);
	};
	int w = 0, k = 0, m = 0;
	const bool found = KT1::Core::Move::WayIn(STEPS, WAY_IN_SIDE, (math::fabs(way.x) >= math::fabs(way.z))? 0: 1,
		[&](int i, int o) { return LineFits(place(i, STEPS, o), place(i, 0, o), structures) && LineFits(place(i, 0, o), fit, structures); },
		[&](int i, int n, int o) { return place(i, n, o).SqDistance2D(pos) >= 1.0f && LineFits(pos, place(i, n, o), structures); }, w, k, m);
	return found? place(w, k, m): RoundCorner(fit, structures);
}

// not reachable in a straight line from here (round a corner): first a point near the unit from which it is
float3 CSupComGroundMoveType::RoundCorner(const float3& fit, bool structures) const
{
	const float3& pos = owner->pos;
	// first the two axis-aligned corners (line up with a gap, or round a wall end), then points round the unit
	const float3 corners[2] = {{pos.x, pos.y, fit.z}, {fit.x, pos.y, pos.z}};

	for (const float3& p: corners) {
		// a corner on the unit itself would leave it steering nowhere
		if (p.SqDistance2D(pos) < 1.0f)
			continue;
		if (LineFits(pos, p, structures) && LineFits(p, fit, structures))
			return p;
	}

	for (const float3& o: NearOffsets()) {
		const float3 p = pos + o * 2.0f;

		if (LineFits(pos, p, structures) && LineFits(p, fit, structures))
			return p;
	}

	return fit;
}

// playtest bug 32 (owner 2026-12-26: "They should drive around the buildings and not directly through them"): a unit planned one square wide
// is led round a building's corner with half its body's width, where there is that much room. Switch SupComStructureRoom, default 1
void CSupComGroundMoveType::KeepOffStructures(float3& step, bool pushed) const
{
	static const SupComSimSwitch::Switch on{"SupComStructureRoom", true};
	const MoveDef* md = owner->moveDef;
	if (!on || md == nullptr || md->xsize != 1 || md->zsize != 1 || owner->model == nullptr)
		return;
	if (!pushed && progressState != Active)
		return;
	// on its own factory's platform the ramp's walls are nearer than that
	if (owner->exitFactoryId >= 0)
		return;

	constexpr float MOST = 1.0f * SQUARE_SIZE;             // DESIGN: no more, however wide the model
	constexpr float LEAST = 0.5f * SQUARE_SIZE - 0.1f;     // what a gap one square wide leaves
	const int thread = ThreadPool::GetThreadNum();
	const auto structure = [&](int x, int z) {
		if (x < 0 || z < 0 || x >= mapDims.mapx || z >= mapDims.mapy || groundBlockingObjectMap.GetCellUnsafeConst(z * mapDims.mapx + x).empty())
			return false;
		return CMoveMath::IsBlockedStructure(*md, x, z, owner, thread) != 0;
	};
	const float3 to = owner->pos + step;
	bool close = false;
	for (int z = int((to.z - MOST) / SQUARE_SIZE), z1 = int((to.z + MOST) / SQUARE_SIZE); z <= z1 && !close; z++)
		for (int x = int((to.x - MOST) / SQUARE_SIZE), x1 = int((to.x + MOST) / SQUARE_SIZE); x <= x1 && !close; x++)
			close = structure(x, z);
	if (!close)
		return;

	// the box round the parts of the model that are drawn, at its drawn size
	float halfWidth = footprintX * 0.5f, halfLength = footprintZ * 0.5f;
	for (const S3DModelPiece* piece: owner->model->pieceObjects) {
		if (!piece->HasGeometryData())
			continue;
		halfWidth = std::max({halfWidth, -(piece->goffset.x + piece->mins.x), piece->goffset.x + piece->maxs.x});
		halfLength = std::max({halfLength, -(piece->goffset.z + piece->mins.z), piece->goffset.z + piece->maxs.z});
	}
	const float width = std::min(halfWidth, MOST), least = std::min(width, LEAST);
	if (pushed) {
		// other units push it no nearer to a building than a gap one square wide leaves
		KT1::Core::Move::PushWithRoom(owner->pos.x, owner->pos.z, step.x, step.z, MOST, float(SQUARE_SIZE), [&](float, float) { return least; }, structure);
		return;
	}
	// a goal beside a building is driven to
	if (goalPos.SqDistance2D(owner->pos) < Square(width + SQUARE_SIZE))
		return;

	// a unit that stands beside the building leaves a lane one square wide: more room would lead into it, a step the standing rules
	// refuse, again and again (PTH-008-E2 on the grid, L24095)
	bool lane = false;
	QuadFieldQuery q;
	q.threadOwner = thread;
	const float half = std::max(md->xsize, md->zsize) * SQUARE_SIZE * 0.5f;
	quadField.GetUnitsExact(q, to, half * 2.0f + 2.0f * MOST, false);
	for (const CUnit* u: *q.units) {
		if (u == owner || u->moveDef == nullptr || u->IsFlying() || u->GetTransporter() != nullptr
				|| !KT1::Core::Move::StandsInTheWay(u->IsMoving(), u->moveType->progressState == AMoveType::Active))
			continue;
		const float reach = half + std::max(u->moveDef->xsize, u->moveDef->zsize) * SQUARE_SIZE * 0.5f + MOST;
		lane = lane || (math::fabs(to.x - u->pos.x) < reach && math::fabs(to.z - u->pos.z) < reach);
	}

	KT1::Core::Move::ReturnSide side;
	float sideTurn = 0.0f;
	if (const int rearFactory = ReturnPad(owner); rearFactory >= 0 && !lane && !useRawMovement) {
		const CUnit* f = unitHandler.GetUnit(rearFactory);
		if (ValidReturnPad(f, owner)) {
			const float3 p = to - f->pos;
			const float3 g = goalPos - f->pos;
			side = KT1::Core::Move::ReturningAlong(p.x, p.z, g.x, g.z, f->xsize * SQUARE_SIZE * 0.5f, f->zsize * SQUARE_SIZE * 0.5f, float(SQUARE_SIZE));
			sideTurn = KT1::Core::Move::TurnRoom(halfWidth, halfLength, float(SQUARE_SIZE));
		}
	}
	const float3 front = GetVectorFromHeading(owner->heading);
	// playtest bug 32, held for isolation (crossings of layouts 1 and 7 lost arrivals with it). Switch SupComCornerRoom, default 0
	static const SupComSimSwitch::Switch cornerRoom{"SupComCornerRoom", false};
	const bool corner = cornerRoom;
	const float turn = corner ? KT1::Core::Move::TurnRoom(halfWidth, halfLength, float(SQUARE_SIZE)) : 0.0f;
	KT1::Core::Move::StepWithRoom(owner->pos.x, owner->pos.z, step.x, step.z, MOST, least, float(SQUARE_SIZE),
		[&](float nx, float nz) {
			if (lane) return least;
			if (turn > 0.0f) return turn;
			if (sideTurn > 0.0f && side.Faces(nx, nz)) return sideTurn;
			return KT1::Core::Move::BoxRoom(halfWidth, halfLength, front.x, front.z, nx, nz, MOST);
		}, structure, corner);
}

float CSupComGroundMoveType::GridStep(float p, float d)
{
	// round a step to the float spacing at its start and end, so that the new position is exact and steps of
	// equal length stay equal once applied
	const float a = math::fabs(p);
	const float b = math::fabs(p + d);
	const float u = std::max(std::nextafter(a, std::numeric_limits<float>::infinity()) - a,
	                         std::nextafter(b, std::numeric_limits<float>::infinity()) - b);

	return (math::floor(d / u + 0.5f) * u);
}

void CSupComGroundMoveType::UpdateTurnRate()
{
	// a turn radius raises the turn rate limit with speed: v / r radians per frame
	float rate = baseTurnRate;

	if (turnRadius > 0.0f)
		rate = std::max(rate, (scSpeed / turnRadius) * (SPRING_CIRCLE_DIVS / math::TWOPI));

	// supcom_turn_in_place_rate (deg/s): a unit stopped or nearly stopped (under a tenth of its top speed) turns at
	// least this fast, so a moving turn radius above 0 keeps a standstill turn time
	if (inPlaceRate > 0.0f && math::fabs(scSpeed) <= maxSpeed * 0.1f)
		rate = std::max(rate, inPlaceRate);

	// MOV-PAR M-11: the body of a unit with a facing rate yaws at that rate, on the way no faster than its path turns
	if (facingRate > 0.0f && !HeadingLocked())
		rate = KT1::Core::Move::BodyTurnRate(rate, facingRate, progressState == Active);

	turnRate = std::clamp(rate, 1.0f, SPRING_CIRCLE_DIVS * 0.5f - 1.0f);
	turnAccel = turnRate * turnAccelFactor;
}


// PROBE-MOVE3-GOROUND-GOAL-FREED (L23308): a tank ended its move 6.9 elmos off a goal another one stood on, in the next cell. Only for a move to
// a point; HoldEarlyArrival and CoveredStopOnContact end it once it has not moved for more than 30 ticks. Switch SupComTakenCell, default 1
bool CSupComGroundMoveType::PressesAtTaken() const
{
	static const SupComSimSwitch::Switch takenCell{"SupComTakenCell", true};
	return takenCell && progressState == Active && coverTaken && crowdFrames < CROWD_MAX_FRAMES && !KT1::Core::Move::StuckAtRest(stillFrames, GAME_SPEED)
		&& !KT1::Core::Move::ThereWithin(true, true, owner->pos.x, owner->pos.z, goalPos.x, goalPos.z, SQUARE_SIZE) && PlainMoveTo(goalPos);
}

bool CSupComGroundMoveType::ThereByRadius() const
{
	return owner->pos.SqDistance2D(goalPos) <= Square(goalRadius + extraRadius) && !PressesAtTaken();
}

void CSupComGroundMoveType::HoldEarlyArrival()
{
	// the engine ends a move in a crowd outside the goal radius: on touching a unit at or near the goal, or with the
	// radius widened while the unit waits (PTH-004 A and B ended orders up to 6 squares short): the arrival waits
	if (!CrowdArriveOn() || progressState != Active || !pathingArrived || pathingFailed || crowdFrames >= CROWD_MAX_FRAMES)
		return;
	if (ThereByRadius())
		return;

	pathingArrived = false;
	atGoal = false;
	atEndOfPath = false;
	// MO3b. PARITY: faf-re ai/CAiPathNavigator.cpp:1833-1862: a touch ends no move. One short of its place ends once the unit has not moved at
	// all for more than 30 ticks. Switch SupComCrowdStill, default 1; 0 ends it after 5 s of touches, moving or not
	crowdFrames = !CrowdStillOn()? (crowdFrames + 1): KT1::Core::Move::StuckAtRest(stillFrames, GAME_SPEED)? CROWD_MAX_FRAMES: std::min(crowdFrames + 1, CROWD_MAX_FRAMES - 1);
	if (CoverLog() && crowdFrames >= CROWD_MAX_FRAMES)
		LOG("[SupComCover] f=%d unit %d crowd hold over %.2f elmos from its place, still for %d frames", gs->frameNum, owner->id, owner->pos.distance2D(goalPos), stillFrames);
}

// the standing units round a goal, as boxes
static std::vector<KT1::Core::Move::CoverBox> StandingRound(const CUnit* owner, const float3& g, float reach = COVER_LANE_REACH)
{
	std::vector<KT1::Core::Move::CoverBox> standing;
	QuadFieldQuery qf;
	qf.threadOwner = ThreadPool::GetThreadNum();
	quadField.GetUnitsExact(qf, g, reach + 4.0f * SQUARE_SIZE);

	for (const CUnit* u: *qf.units) {
		if (u == owner || u->isDead || u->moveDef == nullptr || u->IsFlying() || !u->IsBlocking())
			continue;
		if (u->IsMoving() || u->moveType == nullptr || u->moveType->progressState == AMoveType::Active)
			continue;
		KT1::Core::Move::CoverBox b = {u->pos.x, u->pos.z, 0.0f, 0.0f};
		FootHalf(u, b.hx, b.hz);
		standing.push_back(b);
	}
	return standing;
}

static float CoverHalf(const CUnit* owner, float half)
{
	float hx = 0.0f, hz = 0.0f;
	FootHalf(owner, hx, hz);
	return std::max(half, std::max(hx, hz));
}

// PTH-008 v5 R4e: to a clear goal inside a crowd the unit goes round the crowd, the shorter way, to the nearest gap wider than
// itself and in by it; the straight line would run through the standing units. Chosen once, when the unit comes to the crowd
bool CSupComGroundMoveType::CoverRouteAim(const float3& opos, float3& aim)
{
	if (coverRound <= 0.0f || progressState != Active || owner->moveDef == nullptr)
		return false;

	if (coverRoute.empty()) {
		const float dist = opos.distance2D(goalPos);
		// not there yet, or already inside the crowd (the ordinary way on to the goal)
		if (dist > coverRound + COVER_ROUTE_START || dist < coverRound - 1.0f * SQUARE_SIZE)
			return false;

		std::vector<KT1::Core::Move::CoverBox> lane;
		for (const KT1::Core::Move::CoverBox& b: StandingRound(owner, goalPos)) {
			if (Square(b.x - goalPos.x) + Square(b.z - goalPos.z) <= Square(COVER_LANE_REACH))
				lane.push_back(b);
		}
		const float half = CoverHalf(owner, HalfSize());
		for (const int side: {1, -1}) {
			std::vector<float3> way;
			float3 last = opos;
			for (const KT1::Core::Move::CoverPoint& p: KT1::Core::Move::CoverRoute(goalPos.x, goalPos.z, opos.x, opos.z, lane, half, side)) {
				const float3 next = {p.x, goalPos.y, p.z};
				if (!FootprintFitsAt(next) || !LineFits(last, next, true)) {
					way.clear();
					break;
				}
				way.push_back(next);
				last = next;
			}
			if (!way.empty() && (coverRoute.empty() || way.size() < coverRoute.size()))
				coverRoute = way;
		}
		coverRouteAt = 0;
		// no way round fits the ground: straight on, as before
		if (coverRoute.empty()) {
			coverRound = 0.0f;
			return false;
		}
		if (YieldLog())
			LOG("[SupComSteer] f=%d unit %d to the clear goal (%.0f, %.0f) inside a crowd: %d points round it (R4e)", gs->frameNum, owner->id, goalPos.x, goalPos.z, int(coverRoute.size()));
	}

	// held up on the way (a unit came into it): given up for this order
	if (scBlockedFrames >= GAME_SPEED) {
		coverRound = 0.0f;
		return false;
	}
	while (coverRouteAt + 1 < int(coverRoute.size()) && opos.SqDistance2D(coverRoute[coverRouteAt]) <= Square(SQUARE_SIZE))
		coverRouteAt++;
	aim = coverRoute[coverRouteAt];
	return true;
}

// one unit on the goal takes it only for these: of a guard, repair, reclaim, capture, boarding or attack the unit on the goal is the target
bool CSupComGroundMoveType::PlainMoveTo(const float3& g) const
{
	if (owner->commandAI == nullptr || owner->commandAI->commandQue.empty())
		return false;
	const Command& c = owner->commandAI->commandQue.front();
	if ((c.GetID() != CMD_MOVE && c.GetID() != CMD_FIGHT && c.GetID() != CMD_PATROL) || c.GetNumParams() < 3)
		return false;
	return g.SqDistance2D(c.GetPos(0)) <= Square(COVER_CONTACT_REACH);   // an attack-move that turns on an enemy goes elsewhere
}

// PTH-008 v4 R4, R4b, R4c with the R4e default (v5: only for a goal whose own place is not clear, or with no way in): read once at the order's start. The goal is covered when two
// or more standing units come within COVER_NEAR of it and it lies inside them (no line through the goal has them all on one
// side). Covered, it is R4 (cross) when a straight lane through the goal point has at least the crossing clearance to every
// standing unit near it, else R4b (stop at first contact with the crowd; the order ends). The units are read as a set (counts,
// minima and side tests only, no order): the same result on every client.
void CSupComGroundMoveType::ClassifyCoveredGoal(const float3& g, std::vector<float3>* crossWay)
{
	// the same order given again (a retry, a re-sent move) keeps its crossing: from the far side the way in would point back
	const bool again = (coverFor.same(g) && coveredGoal == COVERED_CROSS && coverCrossOk);
	if (!again) {
		coverCrossOk = false;
		coverHolding = false;
	}
	coverFor = g;
	coveredGoal = COVERED_NONE;
	coverPresses = false;
	coverRound = 0.0f;
	if (!CoveredGoalOn() || owner->moveDef == nullptr)
		return;

	// the standing units near the goal, classified by Core/Move/CoveredGoal.h (native case COVER-L20192)
	const std::vector<KT1::Core::Move::CoverBox> standing = StandingRound(owner, g);
	const float half = CoverHalf(owner, HalfSize());
	const KT1::Core::Move::CoverResult cr = KT1::Core::Move::ClassifyCover(g.x, g.z, standing, {COVER_NEAR, COVER_LANE_REACH, COVER_LANE_SHIFT, COVER_CLEARANCE, half});
	coverOpenLog = cr.open;
	if (CoverLog())
		LOG("[SupComCover] f=%d unit %d classify goal (%.2f, %.2f): standing %d, lane %d, cover %d, open lanes 0x%02x -> %s", gs->frameNum, owner->id, g.x, g.z,
			int(standing.size()), int(cr.lane.size()), int(cr.cover.size()), cr.open, (cr.cls == KT1::Core::Move::COVER_STOP)? "STOP": (cr.cls == KT1::Core::Move::COVER_CROSS)? "CROSS": (cr.cls == KT1::Core::Move::COVER_ARRIVE)? "ARRIVE": "NONE");
	// v5 R4e: a clear goal with a way in is an ordinary goal; CoverRouteAim steers round to that way
	if (cr.cls == KT1::Core::Move::COVER_ARRIVE)
		coverRound = KT1::Core::Move::CoverRoundRadius(g.x, g.z, cr.lane, half);
	if (cr.cls == KT1::Core::Move::COVER_NONE && CrowdStillOn() && PlainMoveTo(g) && KT1::Core::Move::GoalTaken(g.x, g.z, standing)) {
		coveredGoal = COVERED_STOP;
		coverPresses = CoverPressesOn();
		return;
	}
	if (cr.cls == KT1::Core::Move::COVER_NONE || cr.cls == KT1::Core::Move::COVER_ARRIVE)
		return;
	// lanes, inside test and shifts: see ClassifyCover (a lane may pass up to COVER_LANE_SHIFT to either side of the goal, the
	// goal-cell rest point; exact shut intervals, the open offset nearest the goal, the negative one on a tie)
	const int open = cr.open;
	const std::vector<KT1::Core::Move::CoverBox>& lane = cr.lane;
	const std::vector<KT1::Core::Move::CoverBox>& cover = cr.cover;
	float laneShift[8];
	for (int k = 0; k < 8; k++)
		laneShift[k] = cr.shift[k];
	coveredGoal = (open != 0)? COVERED_CROSS: COVERED_STOP;
	coverPresses = CoverPressesOn() && !cr.placeClear;

	// R4 (SLC-04): through the goal on the open lane most along the way in, to a stop beyond the crowd covering it (the farthest of
	// its footprints along the lane plus the mover's half footprint and a clearance), where the order is held. Switch
	// SupComCoverCross, default 1; where the stop does not fit, the move ends at the goal as before
	if (coveredGoal == COVERED_CROSS && CoverCrossOn() && !again) {
		const float3 in = ((g - owner->pos) * XZVector).SafeNormalize2D();
		int best = -1;
		float bestAlong = -1.0f;
		for (int k = 0; k < 8; k++) {
			if ((open & (1 << k)) == 0)
				continue;
			const float3 lane = float3(COVER_LANES[k][0], 0.0f, COVER_LANES[k][1]).SafeNormalize2D();
			const float along = math::fabs(lane.dot(in));
			if (along > bestAlong + 1e-4f) {
				bestAlong = along;
				best = k;
			}
		}
		// the lane's point beside the goal: (dx, dz) turned left by a quarter, times its shift (s = dx * pz - dz * px)
		const float3 lanePt = g + float3(-COVER_LANES[best][1], 0.0f, COVER_LANES[best][0]) * laneShift[best];
		float3 dir = float3(COVER_LANES[best][0], 0.0f, COVER_LANES[best][1]).SafeNormalize2D();
		if (dir.dot(in) < 0.0f)
			dir = -dir;
		float reach = 0.0f;
		for (const KT1::Core::Move::CoverBox& c: cover) {
			for (int k = 0; k < 4; k++) {
				const float3 p = float3(c.x + ((k & 1)? c.hx: -c.hx) - lanePt.x, 0.0f, c.z + ((k & 2)? c.hz: -c.hz) - lanePt.z);
				reach = std::max(reach, p.dot(dir));
			}
		}
		float ownHx = 0.0f, ownHz = 0.0f;
		FootHalf(owner, ownHx, ownHz);
		coverCross = lanePt + dir * (reach + std::max(HalfSize(), std::max(ownHx, ownHz)) + COVER_CROSS_CLEAR);
		coverCross.y = CGround::GetHeightReal(coverCross.x, coverCross.z);
		coverCrossOk = FootprintFitsAt(coverCross);
		if (crossWay != nullptr && coverCrossOk) {
			const KT1::Core::Move::CoverPoint e = KT1::Core::Move::CrossEntry(lanePt.x, lanePt.z, dir.x, dir.z, cover, std::max(HalfSize(), std::max(ownHx, ownHz)) + COVER_CROSS_CLEAR);
			const float3 entry = {e.x, g.y, e.z};
			if (FootprintFitsAt(entry) && LineFits(entry, coverCross, true))
				*crossWay = {entry, lanePt};
		}
	}

	if (YieldLog())
		LOG("[SupComSteer] f=%d unit %d covered goal (%.0f, %.0f): %d standing near, %d in reach, open lanes 0x%02x: %s", gs->frameNum, owner->id, g.x, g.z, int(cover.size()), int(lane.size()), open, (coveredGoal == COVERED_CROSS)? "cross (R4)": "stop at first contact (R4b)");
	if (YieldLog() && coveredGoal == COVERED_CROSS)
		LOG("[SupComSteer] f=%d unit %d covered goal: %s to (%.0f, %.0f) beyond the crowd", gs->frameNum, owner->id, coverCrossOk? "through it": "no stop beyond it fits; ends at the goal", coverCross.x, coverCross.z);
}

// PTH-008 v4 R4b, R4c: to a covered goal with no open lane the move ends at the first contact with a standing unit of its crowd,
// outside it (the stock arrival, from the move update's flag; no early-arrival hold)
float CSupComGroundMoveType::CoverReach() const { return std::max(COVER_CONTACT_REACH, coverReach); }

// MO3b: the crowd on one goal grows past COVER_CONTACT_REACH (400 tanks fill 130 elmos round it), and those held up outside it drove on and
// planned round it for good. So one that is slowed down further out looks how far the crowd joined to the goal reaches, a footprint beyond
// which it is at the goal too. Only the crowd on its own side counts, and it is measured again each time, so the reach shrinks with it. Looked
// at in rings, so that a goal with few on it costs one small look. Not while it crosses the crowd: its goal is then the stop beyond (R4)
void CSupComGroundMoveType::GrowCoverReach()
{
	const float dist = owner->pos.distance2D(goalPos);
	if (!CrowdStillOn() || dist <= COVER_CONTACT_REACH || coveredGoal == COVERED_CROSS || !PlainMoveTo(goalPos))
		return;
	if (coverReach <= COVER_CONTACT_REACH && owner->speed.w > maxSpeed * 0.5f)
		return;
	coverRecheckFrame = gs->frameNum;
	const float width = 2.0f * CoverHalf(owner, HalfSize());
	for (float r = COVER_CONTACT_REACH; ; r *= 2.0f) {
		coverReach = KT1::Core::Move::CrowdRadius(goalPos.x, goalPos.z, owner->pos.x, owner->pos.z, StandingRound(owner, goalPos, r), width) + width;
		if (coverReach < r || r >= dist)
			return;
	}
}

void CSupComGroundMoveType::CoveredStopOnContact()
{
	if (CoverLog() && owner->pos.SqDistance2D(goalPos) <= Square(COVER_CONTACT_REACH) && (progressState != Active || pathingArrived || pathingFailed))
		LOG("[SupComCover] f=%d unit %d gate: progress %d arrived %d failed %d stopped %d speed %.3f queue %d", gs->frameNum, owner->id, int(progressState), int(pathingArrived), int(pathingFailed),
			int(coverStopped), owner->speed.w, (owner->commandAI != nullptr)? int(owner->commandAI->commandQue.size()): -1);
	if (progressState != Active || pathingArrived || pathingFailed)
		return;
	// L20180 (parity: faf-re CAiPathNavigator, a goal whose cells cannot be occupied ends the move): a goal classified when the
	// order was given is looked at again while the mover is near it, since units sent there together arrive and stand after
	// the order. L20192: the recheck no longer waits for contact. While the goal reads NONE its crowd is not an obstacle
	// (GoalCrowdIsObstacle), so it never registers as contact and a mover held 13 elmos short stood with its move active.
	// Only a covered goal with no lane ends the move, at contact (the crowd counts once STOP); an open lane leaves the
	// ordinary arrival (no crossing is started mid-move)
	const bool due = (coverRecheckFrame < 0 || gs->frameNum - coverRecheckFrame >= COVER_RECHECK_FRAMES);
	if (due)
		GrowCoverReach();
	const bool inReach = (owner->pos.SqDistance2D(goalPos) <= Square(CoverReach()));
	const bool contact = (supcomStandingContact.SqLength2D() > 0.0f);
	const int before = coveredGoal;
	const bool recheck = KT1::Core::Move::CoverContactStep(coveredGoal, inReach, false, due).recheck;
	if (recheck) {
		coverRecheckFrame = gs->frameNum;
		ClassifyCoveredGoal(goalPos);
		coverTaken = coverTaken || (coveredGoal == COVERED_STOP && coverPresses);
		if (coveredGoal != COVERED_STOP) {
			coveredGoal = COVERED_NONE;
			coverCrossOk = false;
		}
	}
	// PARITY: faf-re CAiPathNavigator.cpp:1833-1888: a goal someone stands on is tried again every 10 ticks, the unit still steering for
	// it, and the order ends only once the unit has not moved at all for more than 30 ticks (R4e "not clear")
	const bool ends = !coverPresses || KT1::Core::Move::StuckAtRest(stillFrames, GAME_SPEED);
	const bool stop = KT1::Core::Move::CoverContactStep(coveredGoal, inReach, contact, false, ends).stop;
	if (CoverLog() && inReach) {
		// old31cb: what 31cb456bd2 did here (it returned before any recheck when there was no contact)
		const char* why = (before == COVERED_CROSS)? "skip: crossing": !due? "skip: not due": contact? "ran: due, contact": "ran: due, no contact";
		LOG("[SupComCover] f=%d unit %d goal (%.2f, %.2f) dist %.2f: cls %d->%d open 0x%02x recheck %s, old31cb %s, crowdObstacle %d, contact (%.3f, %.3f), stop %d",
			gs->frameNum, owner->id, goalPos.x, goalPos.z, owner->pos.distance2D(goalPos), before, coveredGoal, coverOpenLog, why,
			contact? "would recheck": "missed (no contact)", int(GoalCrowdIsObstacle()), supcomStandingContact.x, supcomStandingContact.z, int(stop));
	}
	if (!stop)
		return;

	pathingArrived = true;
	// L20208: the stop is the arrival, as StopMoving and an ordinary arrival mark it. Without this, if the order hold below did
	// not apply when the command AI asked, IsAtGoal fell through to atGoal (false) while IsMovingTowards (the same goal, no
	// progress check) kept the order from being re-sent: the Move stayed in the queue for good. A new order's path clears it
	atGoal = true;
	crowdFrames = CROWD_MAX_FRAMES;
	// the order to this goal is done (IsMovingTowards, IsAtGoal): without this the command AI re-sent it at once (KT1-T4-1321)
	coverStopped = true;
	coverFor = goalPos;
	coverStopTag = FrontCommandTag();
	if (YieldLog() || CoverLog())
		LOG("[SupComSteer] f=%d unit %d stops at the covered goal's crowd, %.1f elmos from the goal (R4b)", gs->frameNum, owner->id, owner->pos.distance2D(goalPos));
}

// PTH-008 v4 R4 (SLC-04): at its stop beyond the crowd the mover stands with its order still active ("well after it stopped"; how
// it would end has no released rule, PTH-002 v7 withdrawn): the arrival there is held back, so the command stays. DESIGN: with a
// further point queued behind it the order ends at the stop as before (a queue is never held up). A new order or a stop ends it
void CSupComGroundMoveType::CoverCrossHold()
{
	if (coveredGoal != COVERED_CROSS || !coverCrossOk || progressState != Active || !pathingArrived || pathingFailed)
		return;
	if (owner->commandAI == nullptr || owner->commandAI->commandQue.size() > 1)
		return;

	// DS-000002: the hold outlives its crowd no longer. Looked at again every COVER_RECHECK_FRAMES; once the goal is not
	// covered with an open lane, the move goes on to the goal itself (StartMoving classifies it anew)
	const bool due = (coverRecheckFrame < 0 || gs->frameNum - coverRecheckFrame >= COVER_RECHECK_FRAMES);
	if (KT1::Core::Move::CrossHoldRecheck(coverHolding, due)) {
		// this pass runs on worker threads, where a new move may not ask for its path: FlushCoverAsks looks, later in this step
		coverAsks.Add(owner->id);
	}

	pathingArrived = false;
	if (!coverHolding && YieldLog())
		LOG("[SupComSteer] f=%d unit %d at its stop beyond the covered goal (%.0f, %.0f): the order held (R4)", gs->frameNum, owner->id, coverFor.x, coverFor.z);
	coverHolding = true;
}

// the looks asked for by CoverCrossHold, serially after the move loop. Code review, 2 January 2027: two units released in one step asked
// for their paths at once from two threads, so the path numbers, and the order of the searches, hung on the threads
void CSupComGroundMoveType::FlushCoverAsks()
{
	for (const int id: coverAsks.Take()) {
		CUnit* u = unitHandler.GetUnit(id);
		if (u == nullptr || u->isDead)
			continue;
		if (CSupComGroundMoveType* mt = dynamic_cast<CSupComGroundMoveType*>(u->moveType); mt != nullptr)
			mt->CoverHoldLook();
	}
}

void CSupComGroundMoveType::CoverHoldLook()
{
	if (!coverHolding || coveredGoal != COVERED_CROSS || progressState != Active || owner->GetTransporter() != nullptr)
		return;   // the move ended since
	coverRecheckFrame = gs->frameNum;
	const float3 goal = coverFor;
	ClassifyCoveredGoal(goal);
	if (!KT1::Core::Move::CrossHoldReleases(coveredGoal))
		return;
	if (YieldLog())
		LOG("[SupComSteer] f=%d unit %d: the crowd at its covered goal (%.0f, %.0f) left: the hold ends, on to the goal", gs->frameNum, owner->id, goal.x, goal.z);
	coveredGoal = COVERED_NONE;
	coverCrossOk = false;
	coverHolding = false;
	StartMoving(goal, COVER_CROSS_RADIUS);
}

// KT1: near a goal that parked units cover. On the way there it goes round crowds and plans round those who stand in the way as to any goal: a
// commander closed in by tanks and sent to a taken goal never looked for a way out. PARITY: a taken goal is treated apart only on the path's
// last cell (faf-re ai/CAiPathNavigator.cpp:1872-1890). Switch SupComCoveredNear, default 1; 0: all the way from the order on
bool CSupComGroundMoveType::AtCoveredGoal() const
{
	static const SupComSimSwitch::Switch nearOnly{"SupComCoveredNear", true};
	// a crossing aims beyond the goal's crowd, so that crowd would count as one on the way: held off from as far out as CrowdDetour looks
	const float reach = CoverReach() + ((coveredGoal == COVERED_CROSS && coverCrossOk)? DETOUR_LOOK: 0.0f);
	return coveredGoal != COVERED_NONE && (!nearOnly || owner->pos.SqDistance2D(coverFor) <= Square(reach));
}

// KT1: at such a goal with no way in, near enough for CoveredStopOnContact to end the move. There the unit stepped into the parked ones and
// was put back each frame, or was pushed about by others held up like it, so it never stood still and its order never ended (pr-move-89).
// PARITY: with no step possible a unit stands, and over 30 still ticks end the move (faf-re ai/CAiPathNavigator.cpp:1833-1888); only a unit that moved looks whom it touches
// (unit/CUnitMotion.cpp:4340-4342). So here a step the parked ones put back is refused (PutBackByParked), it does not drive on closed in, and
// without a step it neither pushes nor is pushed by one at rest (HandleUnitCollisions). Switch SupComFullGoalRest, default 1
bool CSupComGroundMoveType::AtFullGoal() const
{
	static const SupComSimSwitch::Switch on{"SupComFullGoalRest", true};
	return on && progressState == Active && coveredGoal == COVERED_STOP && owner->pos.SqDistance2D(goalPos) <= Square(CoverReach());
}

bool CSupComGroundMoveType::GoalCrowdIsObstacle() const
{
	// also after the stop at first contact: a braking mover otherwise slid into the ring it stopped at (L15166: D2 stopped
	// 3.6 cells from the goal and slid to 1.95, inside the ring's edge at 3.0); the next order classifies its goal anew
	return (coveredGoal == COVERED_STOP);
}

// how far the unit faces the way it drives to the held goal: 1 straight at it, -1 straight away from it
float CSupComGroundMoveType::HeldLegAlign() const
{
	const float3 to = (goalPos - owner->pos) * XZVector;
	return to.dot(flatFrontDir) * (reversing? -1.0f: 1.0f) / std::max(to.Length2D(), 0.01f);
}

void CSupComGroundMoveType::HeldLegProgress()
{
	// a unit on a held last leg (HoldLastLeg) that circles the goal without getting closer (a turn circle wider than its goal
	// radius: base-cross L4813, tank orbiting 8.0 to 8.2 elmos from a goal radius of 8) gets the stock failure after a second of
	// no progress, from where it is (values: 1 s and 0.5 elmo are DESIGN, this function: well under one orbit, over float noise)
	if (holdBestDist < 0.0f)
		return;
	if (holdGoal != goalPos || progressState != Active || atGoal || pathingArrived || pathingFailed) {
		holdBestDist = -1.0f;
		return;
	}
	// PARITY: URS0201_script.lua TransformThread: held by its script (legs coming out, a gun unpacking), it keeps its order
	if (owner->kt1MotionLock) {
		holdBestFrame = gs->frameNum;
		return;
	}
	const float dist = owner->pos.distance2D(goalPos);
	if (dist < holdBestDist - 0.5f) {
		holdBestDist = dist;
		holdBestFrame = gs->frameNum;
		holdBestAlign = HeldLegAlign();
		return;
	}
	// OR1A-SHORT (L22129): a tank sent one map unit to its side turns on the spot for longer than the second below
	if (const float align = HeldLegAlign(); KT1::Core::Move::TurnsToGoal(holdBestAlign, align)) {
		holdBestAlign = align;
		holdBestFrame = gs->frameNum;
		return;
	}
	if (gs->frameNum - holdBestFrame <= GAME_SPEED)
		return;
	holdBestDist = -1.0f;
	pathingFailed = true;
}

// PTH-008 v4 R4: the move runs to the stop beyond the crowd (coverCross) while the order's point is the covered goal
bool CSupComGroundMoveType::CoverCrossing() const
{
	return (coveredGoal == COVERED_CROSS && coverCrossOk && progressState == Active);
}

// the command AI re-sends an order whose point is not the move's goal (MobileCAI ExecuteMove): during the crossing the order's
// point is the covered goal and the move's goal the stop beyond it, which is the same move, so it is not re-sent (each re-send
// classified the crowd and asked for a path again, every slow update)
bool CSupComGroundMoveType::IsMovingTowards(const float3& pos, float radius, bool checkProgress) const
{
	if (CoverCrossing() && (coverFor * XZVector).same(pos * XZVector))
		return true;
	if (CoverStopHolds(pos)) {
		if (CoverLog())
			LOG("[SupComCover] f=%d unit %d IsMovingTowards (%.2f, %.2f): R4b stop holds, no re-send", gs->frameNum, owner->id, pos.x, pos.z);
		return true;
	}

	return CGroundMoveType::IsMovingTowards(pos, radius, checkProgress);
}

// the command AI also finishes an order within the extended goal radius of its point (s > 0); during the crossing the move
// passes through that point on its way to the stop, where the order ends or is held (IsAtGoal), so that check gets no radius
float CSupComGroundMoveType::GetGoalRadius(float s) const
{
	if (s > 0.0f && CoverCrossing())
		return 0.0f;

	return CGroundMoveType::GetGoalRadius(s);
}

bool CSupComGroundMoveType::CoverStopHolds(const float3& pos) const
{
	// the command AI asks with the command's point; the stop recorded the move's goal (the same point, or the goal-cell rest
	// point a fraction of an elmo off it): within a square counts as the same order
	// keyed to the command stopped (its tag), not only the point: a further queued Move within a square of it is another
	// order (ExecuteMove finishes the first without StopMove, so coverStopped is still set when it asks)
	return KT1::Core::Move::CoverStopHoldsOrder(coverStopped && progressState != Active, pos.SqDistance2D(coverFor) <= Square(SQUARE_SIZE),
		owner->pos.SqDistance2D(coverFor) <= Square(CoverReach()), coverStopTag, FrontCommandTag());
}

long long CSupComGroundMoveType::FrontCommandTag() const
{
	if (owner->commandAI == nullptr || owner->commandAI->commandQue.empty())
		return -1;
	return (long long)owner->commandAI->commandQue.front().GetTag();
}

bool CSupComGroundMoveType::IsAtGoal() const
{
	// L20192: after the R4b stop the order is done (the command AI finishes it instead of re-sending it)
	if (CoverStopHolds(coverFor)) {
		if (CoverLog())
			LOG("[SupComCover] f=%d unit %d IsAtGoal: R4b stop, order finishes %.2f elmos from (%.2f, %.2f)", gs->frameNum, owner->id, owner->pos.distance2D(coverFor), coverFor.x, coverFor.z);
		return true;
	}

	if (CoverLog() && coverStopTag >= 0 && progressState != Active && owner->pos.SqDistance2D(coverFor) <= Square(COVER_CONTACT_REACH))
		LOG("[SupComCover] f=%d unit %d IsAtGoal: no R4b hold (stopped %d, tag %lld, front %lld, %.2f elmos from (%.2f, %.2f)), atGoal %d", gs->frameNum,
			owner->id, int(coverStopped), coverStopTag, FrontCommandTag(), owner->pos.distance2D(coverFor), coverFor.x, coverFor.z, int(atGoal));

	// PTH-008 v4 R4 (CoverCrossHold): at the stop beyond the crowd the order is held, unless a further point is queued
	if (CoverCrossing() && owner->commandAI != nullptr && owner->commandAI->commandQue.size() <= 1)
		return false;

	// the command AI finishes the order on this: a crowd arrival set by this frame's collisions waits as in HoldEarlyArrival
	if (atGoal && CrowdArriveOn() && progressState == Active && crowdFrames < CROWD_MAX_FRAMES)
		return ThereByRadius();

	return atGoal;
}

// MOV-021 v1 R2 with R1 (pathing fix 2026-11-25): a unit that starts in blocked space (a product on its factory's build point; the
// engine's positionStuck) may move out of it, but not into another obstacle: a step is refused when the move def's footprint at the
// new position covers a square blocked by an immobile object that does not already block a square under the footprint now.
// The objects are compared by pointer only for equality (no ordering), so the result is the same on every client.
static bool EntersNewObstacle(const CUnit* owner, const float3& from, const float3& to)
{
	const MoveDef* md = owner->moveDef;
	if (md == nullptr)
		return false;

	const auto Squares = [&](const float3& p, auto&& visit) {
		const int sx0 = std::clamp(int(p.x / SQUARE_SIZE) - md->xsizeh, 0, mapDims.mapxm1);
		const int sz0 = std::clamp(int(p.z / SQUARE_SIZE) - md->zsizeh, 0, mapDims.mapym1);
		const int sx1 = std::clamp(int(p.x / SQUARE_SIZE) + md->xsizeHi, 0, mapDims.mapxm1);
		const int sz1 = std::clamp(int(p.z / SQUARE_SIZE) + md->zsizeHi, 0, mapDims.mapym1);
		for (int sz = sz0; sz <= sz1; sz++) {
			for (int sx = sx0; sx <= sx1; sx++) {
				const auto cell = groundBlockingObjectMap.GetCellUnsafeConst(sz * mapDims.mapx + sx);
				if (KT1::Core::Move::AnyOccupant(cell, visit))
					return true;
			}
		}
		return false;
	};

	std::vector<const CSolidObject*> here;
	Squares(from, [&](const CSolidObject* o) {
		if (o == nullptr || o == owner || !o->immobile || CMoveMath::IgnoresStructure(*md, o))
			return false;
		if (std::find(here.begin(), here.end(), o) == here.end()) here.push_back(o);
		return false;
	});

	// raised platforms (03-056): the selected deck at the destination does not count as a new
	// obstacle while any footprint corner there lifts off the ground; only on the snap path that
	// adds the lift (not a submarine, not FloatOnWater non-hover, with a footprint)
	const CSupComGroundMoveType* smt = dynamic_cast<const CSupComGroundMoveType*>(owner->moveType);
	const float fx = (smt != nullptr)? smt->GetFootprintX(): (float(md->xsize) * SQUARE_SIZE);
	const float fz = (smt != nullptr)? smt->GetFootprintZ(): (float(md->zsize) * SQUARE_SIZE);
	const bool hover = (md->speedModClass == MoveDef::Hover && smt != nullptr && smt->GetHoverHeight() > 0.0f);
	const CUnit* platform = nullptr;
	bool onDeck = false;

	// playtest bug 32: a factory's deck carries the unit it built; to every other it is a building (a crowd's slide led one up the ramp
	// and to the middle, L24031 cross2)
	const auto carries = [owner](const CUnit* u) { return u != nullptr && (!u->unitDef->IsFactoryUnit() || owner->exitFactoryId == u->id); };
	if (smt != nullptr && !smt->IsSubmarine() && !(smt != nullptr && KT1::Core::Move::LayerTransition::UsesShipSnap(owner->FloatOnWater(), md->speedModClass == MoveDef::Hover, smt->GetHoverHeight(), CGround::GetHeightReal(to.x, to.z), smt->GetLayerChangeOffset())) && fx > 0.0f && fz > 0.0f)
		platform = CMoveMath::SupComRaisedPlatformAt(owner, to, 0.5f * std::max(fx, fz) * 2.02f + SQUARE_SIZE * 1.02f);

	if (const KT1::FactoryDeck deck(carries(platform)? platform: nullptr, owner); !deck.quads.empty()) {
		const float3 fDir = GetVectorFromHeading(owner->heading);
		const float3 rDir = float3{-fDir.z, 0.0f, fDir.x};
		const float3 fOff = fDir * (fz * 0.5f);
		const float3 rOff = rDir * (fx * 0.5f);
		const float3 corners[4] = {to + fOff + rOff, to + fOff - rOff, to - fOff + rOff, to - fOff - rOff};

		for (const float3& c : corners) {
			if (deck.Lift(c.x, c.z) > 0.0f) {
				onDeck = true;
				break;
			}
		}
	}

	return Squares(to, [&](const CSolidObject* o) {
		if (o == nullptr || o == owner || !o->immobile || CMoveMath::IgnoresStructure(*md, o))
			return false;
		if (onDeck && o == static_cast<const CSolidObject*>(platform))
			return false;
		return std::find(here.begin(), here.end(), o) == here.end();
	});
}

// Some recovery and collision moves bypass the ordinary passability check. Terrain overlap
// alone cannot prevent a clear step over a scripted limit.
static void ClipPlayableStep(const CUnit* unit, float3& step)
{
	const auto& bounds = KT1::Core::TerrainTypes::PathBounds();
	if (!bounds.bounded || unit->moveDef == nullptr) return;
	const auto& md = *unit->moveDef;
	bounds.ClipPush(unit->pos.x, unit->pos.z, std::max(md.xsize, md.zsize) * SQUARE_SIZE, step.x, step.z);
}

void CSupComGroundMoveType::PushTickEnd()
{
	namespace Cap = KT1::Core::Move::PushCap;
	if (!Cap::TickEnds(scPushStep, GAME_SPEED))
		return;
	if (scPushNextKeep < 1.0f) {
		scPushBack = Cap::Pushed(scPushNext, scPushNextKeep, scPushBack, SupComPushCap::Limit(maxSpeed));
		scPushNextKeep = 1.0f;
		scPushOverlap = true;
	}
	if (Cap::PushOver(scPushBack.Length2D(), maxSpeedDef)) {
		// PARITY: faf-re ai/CAiPathSpline.cpp:1321-1327, what is left of it is the speed the unit drives on with
		scPushStep = -1;
		scSpeed = std::max(0.0f, scPushBack.dot(flatFrontDir) * scDir);
	}
}

void CSupComGroundMoveType::TakeOverlapPush()
{
	namespace Cap = KT1::Core::Move::PushCap;
	if (overlapKeep[0] < 1.0f) {
		// scPushBack: still pushed, or until the end of this step
		const float3 old = (scPushStep >= 0 || scPushBack.SqLength2D() > 0.0f)? scPushBack: float3(owner->speed) * XZVector;
		scPushBack = Cap::Pushed(overlapPush[0], overlapKeep[0], old, SupComPushCap::Limit(maxSpeed));
		scPushStep = Cap::TickSteps(GAME_SPEED) - 1;
		scPushOverlap = true;
		scPushNextKeep = 1.0f;
	}
	if (overlapKeep[1] < 1.0f) {
		scPushNext = overlapPush[1];
		scPushNextKeep = overlapKeep[1];
	}
	overlapKeep[0] = overlapKeep[1] = 1.0f;
}

void CSupComGroundMoveType::UpdateUnitPosition()
{
	RECOIL_DETAILED_TRACY_ZONE;

	// PTH-002 R8: since when it has been idle; its own to write here, read by the others in the collision pass that follows
	if (!HoldsAgainstPush())
		scRestSince = KT1::Core::Move::NOT_RESTED;
	else if (scRestSince == KT1::Core::Move::NOT_RESTED)
		scRestSince = gs->frameNum;

	if (progressState != Active)
		closedInStep = false;

	// KT1 (FRM-001 R15): backing up with its formation, no step of its own
	if (KT1BackStep()) {
		scPushStep = -1;   // no push moves it
		ClipPlayableStep(owner, resultantForces);
		scSpeed = 0.0f;
		scPhase = PHASE_DRIVE;
		UpdateTurnRate();
		return;
	}

	// before the engine acts on this frame's arrival flags (UpdatePreCollisions)
	CoveredStopOnContact();
	CoverCrossHold();
	HoldEarlyArrival();
	HeldLegProgress();
	// SupComRouteFollow (PTH-007 v2, PTH-002 v7 R9-R13): the aim point, searches, waits and the end of a blocked order, made
	// serially after the move loop (FlushRouteOps): it reads other units' cells, which the move workers are changing
	RouteFollowAsk();

	if (owner->UnderFirstPersonControl()) {
		scPushStep = -1;   // no push moves it
		CGroundMoveType::UpdateUnitPosition();
		ClipPlayableStep(owner, resultantForces);

		scSpeed = math::fabs(owner->speed.dot(flatFrontDir));
		scPhase = PHASE_DRIVE;
		return;
	}

	// MOV-007 v3 R2 and R3, MOV-021 v1 R1 and case A (pathing fix 4): on the blocked step the unit stays at its old position with speed 0
	// (L11389: MOV-007-B moved -0.113 elmos in the blocked step itself); the push back moves it from the next tick on, with no step of
	// its own (it is being pushed), and the restart at v_restart (scRestart, kept) follows once the push has died away
	// pathing fix 8 (MOV-007-D, L11575): the push back is for an obstacle that is still there; a structure removed after the blocked step
	// (or a step that fits again) drops it, so the unit restarts at v_restart on this frame. Switch SupComPushBackRecheck, default 1
	if (scPushBack.SqLength2D() > 0.0f && !scPushOverlap && PushBackRecheckOn()) {
		const float3 dir = scPushBack * (-1.0f / scPushBack.Length2D());
		const float3 next = owner->pos + dir * std::max(maxSpeed, 1.0f);
		const bool still = (CMoveMath::IsBlockedStructure(*owner->moveDef, int(next.x / SQUARE_SIZE), int(next.z / SQUARE_SIZE), owner, ThreadPool::GetThreadNum()) != 0)
			|| FootprintOnStructure(next) || FootprintBlocked(next);
		if (!still)
			scPushStep = -1;
	}
	// KT1 hook: M20P (sim-10hz-sites.tsv), the push is a velocity that dies away: whole ticks of the original, at any rate
	if (scPushStep < 0 || owner->IsSkidding() || owner->GetTransporter() != nullptr) {
		scPushStep = -1;
		scPushBack = ZeroVector;
		scPushNextKeep = 1.0f;
	} else {
		namespace Cap = KT1::Core::Move::PushCap;
		++scPushStep;
		scSpeed = 0.0f;
		scPhase = PHASE_DRIVE;
		owner->SetVelocityAndSpeed(ZeroVector);
		const float pushSpeed = scPushBack.Length2D();
		const float left = Cap::PushSpeed(scPushStep, pushSpeed, decRate, GAME_SPEED);
		if (left != pushSpeed)
			scPushBack *= left / pushSpeed;
		resultantForces = Cap::PushStands(scPushStep, GAME_SPEED)? ZeroVector: scPushBack;
		if (scPushOverlap) {
			// the rules the collision pass holds its own pushes to
			ClipStanding(resultantForces);
			float3 open;
			UpdatePos(owner, resultantForces, open, ThreadPool::GetThreadNum());
			resultantForces = open;
		}
		ClipPlayableStep(owner, resultantForces);
		{ static const SupComSimSwitch::Switch on21{"SupComNoDeeperPushBack", true}; if (on21) ClipCollisionForce(resultantForces); } // switch SupComNoDeeperPushBack, default 1 // pathing fix 21 (PTH-004-E): the push back obeys the no-deeper rule of fix 20
		PushTickEnd();
		UpdateTurnRate();
		return;
	}

	// MOV-021 v1 R4 (pathing fix): a unit pushed harder than push_clear_speed_fraction of its top speed last frame does not follow its route
	// this frame (no step of its own); an idle unit is never pushed (SupComGoRound), so this only holds movers being separated
	const bool pushedState = (SupComPushCap::On() && progressState == Active && scPushLen > SupComPushCap::PushClearFrac() * maxSpeed);
	if (pushedState) {
		scSpeed = 0.0f;
		scPhase = PHASE_DRIVE;
		owner->SetVelocityAndSpeed(ZeroVector);
		resultantForces = ZeroVector;
		UpdateTurnRate();
		return;
	}

	// refused by a structure for half a second while following a path: the planner, with the move class's
	// square-offset footprint, cut the corner of a structure that the engine's own position test then refuses (a mex
	// beside a factory exit, Q100), and this move type's exact steps cannot get round it. The engine's own ground
	// movement slides along the structure, as stock units do, until the unit has moved two squares or two seconds pass.
	// MOV-021 v1 R1 (pathing fix): no part of a blocked step is kept along the obstacle, so with SupComNoSlide the handover is not started
	if (!SupComPushCap::NoSlide() && scHandoverFrames == 0 && scStructFrames >= STRUCT_HANDOVER_FRAMES && progressState == Active) {
		scHandoverFrames = STRUCT_HANDOVER_TIME;
		scHandoverFrom = owner->pos;
		scStructFrames = 0;
	}
	if (scHandoverFrames > 0) {
		if (progressState == Active && owner->pos.SqDistance2D(scHandoverFrom) < Square(SQUARE_SIZE * 2.0f)) {
			scHandoverFrames--;
			const float3 before = owner->pos;
			CGroundMoveType::UpdateUnitPosition();

			// PTH-004-E (L5987): the engine's slide (its own square footprint) took a unit held at a block in a one-cell gap
			// up to 6 elmos sideways into the wall cells; a slide that puts this move type's footprint onto impassable
			// squares it was not on is undone
			// pathing fix: the stock step only sets resultantForces (UpdateOwnerPos; applied in UpdatePreCollisions), so the
			// slide is tested where it would take the unit; the earlier test compared the unmoved position and never fired
			if (FootprintBlocked(before + resultantForces) && !FootprintBlocked(before)) {
				resultantForces = ZeroVector;
				owner->SetVelocityAndSpeed(ZeroVector);
			}
			// pathing fix 21 (PTH-004-E, L11984 seeds 1 and 3: 22 held frames 1.85 elmos deep after fix 20): a slide that starts on
			// impassable squares may not go deeper or add overlap either (the test above only covers a slide from a clear spot)
			{ static const SupComSimSwitch::Switch on21{"SupComNoDeeperSlide", true}; if (on21) ClipCollisionForce(resultantForces); } // switch SupComNoDeeperSlide, default 1

			scSpeed = math::fabs(owner->speed.dot(flatFrontDir));
			scPhase = PHASE_DRIVE;
			scBraking = false;
			scRestart = false;
			return;
		}

		scHandoverFrames = 0;
		scBlockedFrames = 0;
	}

	// pushed by a crowd partly onto impassable squares and blocked there for a second: the engine's own ground
	// movement (it side-steps and is pushed out by the terrain collision response) until the footprint is clear;
	// this move type's exact steps cannot leave such a spot, and the engine's idle check then failed the order. A
	// unit standing at an obstacle without overlapping it (MOV-007) keeps this move type.
	if (scBlockedFrames >= BLOCKED_HANDOVER_FRAMES) {
		if (FootprintBlocked(owner->pos) && progressState == Active) {
			CGroundMoveType::UpdateUnitPosition();
			// pathing fix 21 (PTH-004-E): the stock step that is to free the footprint may not take it deeper or add overlap
			{
				// SupComNoDeeperFreeDepthOnly (default 0, test): only a step that goes deeper is dropped, added overlap is allowed;
				// SupComNoDeeperLog (default 0) logs each free step that would add depth or overlap
				static const SupComSimSwitch::Switch noDeeper{"SupComNoDeeper", true};
				static const SupComSimSwitch::Switch noDeeperFree{"SupComNoDeeperFree", true};
				const bool on21 = noDeeper && noDeeperFree;
				static const SupComSimSwitch::Switch depthOnly{"SupComNoDeeperFreeDepthOnly", false};
				static const SupComSimSwitch::Switch log21{"SupComNoDeeperLog", false};
				const float3 nx = owner->pos + resultantForces;
				const float d0 = FootprintDepth(owner->pos), d1 = FootprintDepth(nx), a0 = FootprintOverlapArea(owner->pos), a1 = FootprintOverlapArea(nx);
				const bool deeper = (d1 > d0 + 1e-3f), more = (a1 > a0 + 1e-3f);
				if (log21 && resultantForces.SqLength2D() > 0.0f && FootprintBlocked(nx) && (deeper || more))
					LOG("[SupComNoDeeper] f=%d unit %d free step (%.2f, %.2f) at (%.2f, %.2f) cells: depth %.2f -> %.2f, area %.1f -> %.1f", gs->frameNum, owner->id,
						resultantForces.x, resultantForces.z, owner->pos.x / SQUARE_SIZE, owner->pos.z / SQUARE_SIZE, d0, d1, a0, a1);
				if (on21 && resultantForces.SqLength2D() > 0.0f && FootprintBlocked(nx) && (deeper || (!depthOnly && more))) {
					// L12032 (PTH-003-C): the stock step of a unit touching a wall (depth 0) slides along it with a 0.06 elmo inward
					// part; dropping the whole step held the unit there for good. Switch SupComNoDeeperFreeAxis (default 1): the step's
					// x or z part alone is kept when it does not go deeper or add overlap (x first, then z); else the step is dropped
					static const SupComSimSwitch::Switch axis21{"SupComNoDeeperFreeAxis", true};
					const float3 full = resultantForces;
					resultantForces = ZeroVector;
					if (axis21) {
						const float3 parts[2] = {float3(full.x, 0.0f, 0.0f), float3(0.0f, 0.0f, full.z)};
						for (const float3& part: parts) {
							if (part.SqLength2D() <= 0.0f)
								continue;
							const float3 px = owner->pos + part;
							if (!FootprintBlocked(px) || (FootprintDepth(px) <= d0 + 1e-3f && (depthOnly || FootprintOverlapArea(px) <= a0 + 1e-3f))) {
								resultantForces = part;
								break;
							}
						}
					}
				}
			} // pathing fix 21: switch SupComNoDeeperFree, default 1
			ClipPlayableStep(owner, resultantForces);

			scSpeed = math::fabs(owner->speed.dot(flatFrontDir));
			scPhase = PHASE_DRIVE;
			scBraking = false;
			scRestart = false;
			return;
		}

		// rr-012: the place stays remembered (SupComBlockMemory). Forgotten, a unit pressed on a structure got its push back again every
		// second, so it never was at rest for the 3 s that end its order
		scBlockedFrames = KT1::Core::Move::RefusedAfterLook(BlockMemoryOn());
	}

	resultantForces = ZeroVector;

	if (owner->IsSkidding())
		return;

	// KT1 ORD-004 v11 (owner play-test 2026-12-09, replay L17285): a coast that no next move picks up glided straight on at the
	// dip speed (28 s, ~130 elmos off the patrol route): the patrol's reach-walk move finished with a reclaim next, which starts
	// no move. The coast ends, and the unit brakes, when the front order has no point to move on to or one command-AI slow
	// update after the dip (the next move order comes ~12 frames after the stop)
	if (wpCoast && progressState == Done && owner->commandAI != nullptr) {
		const auto& q = owner->commandAI->commandQue;
		const bool frontMoves = !q.empty() && q.front().GetNumParams() >= 3 && KT1::Core::Move::TravelOrder(q.front().GetID());
		if (!frontMoves || gs->frameNum > wpDipUntil + UNIT_SLOWUPDATE_RATE) {
			wpCoast = false;
			wpThrough = false;
			scStopNow = true;
		}
	}

	// MOV-020 R3/R4 (courses L6040, ord_orders): the move type arrives (Done) at a point while the next one is still
	// queued, and the game's waypoint step only starts about 12 frames later; a unit with the waypoint dip does not
	// brake for that arrival but takes the dip there and coasts at the dip speed until the next order starts
	// (KT1 ORD-004 v11: and the front order has a point; a reclaim or build in reach starts no move, so no coast: L17351)
	if (progressState == Done && !wpCoast && !scStopNow && wpDip > 0.0f && wpDipFrames > 0 && scSpeed > 0.0f && owner->commandAI != nullptr && HasFurtherPoint()) {
		wpCoast = true;
		scSpeed = std::min(scSpeed, wpDip * maxSpeed);
		wpDipUntil = gs->frameNum + wpDipFrames; dipCap = wpDip;
		wpThrough = true;
	}
	bool stop = scStopNow && !wpCoast;
	bool wantReverse = false;

	switch (setHeading) {
		case HEADING_CHANGED_MOVE: {
			wantReverse = !HeadingLocked() && WantReverseTurnGo(waypointDir, flatFrontDir);
			backTurn = !wantReverse && WantBackTurn();
			UpdateBackShut();

			// MOV-020 R4 (courses L5937, commander 150 deg turn-back): moved on to a new point while driving (the dip), the unit
			// keeps driving forwards and turns while moving, with no reverse and no back-turn to rest, until the goal is no
			// longer behind it or it has stopped
			if (wpThrough) {
				const float3 toGoal = (SteerGoal() - owner->pos) * XZVector;
				if (scSpeed <= 0.0f || toGoal.SqLength2D() <= 1e-6f || toGoal.dot(flatFrontDir) >= 0.0f) {
					wpThrough = false;
				} else {
					wantReverse = false;
					backTurn = false;
				}
			}
		} break;
		case HEADING_CHANGED_STOP: {
			stop = !wpCoast;
		} break;
		case HEADING_CHANGED_STUN: {
			stop = true;
		} break;
		default: {
			stop |= (progressState != Active && !(wpCoast && progressState == Done));
		} break;
	}

	setHeading = HEADING_CHANGED_NONE;

	if (owner->GetTransporter() != nullptr)
		return;
	if (owner->beingBuilt)
		return;

	const int wantDir = (wantReverse || backTurn)? -1: 1;

	float topSpeed = (wantReverse || backTurn)? maxReverseSpeed: maxSpeed;

	// 03-121: from Down until Top the multiplier applies to drive and braking.
	if (submarine)
		topSpeed *= SubSpeedFactor();

	// under water, the move class's depth speed rule (depthModParams), the same one the engine's own ground movement
	// applies through its terrain speed: one rule for both move types (the game's default is no slowdown)
	// on the sea floor (amphibious) or on water (hover), the unit's water speed factor (MOV-009 R7); ships and
	// submarines keep their speed (MOV-011 R1)
	{
		const MoveDef* md = owner->moveDef;
		const float terrain = CGround::GetHeightReal(owner->pos.x, owner->pos.z);

		if (!md->FloatOnWater())
			topSpeed *= md->GetDepthMod(terrain);
		// hover units over water; amphibious units on the sea floor (their layer, MOV-009 R8)
		const bool inWaterLayer = (md->speedModClass == MoveDef::Hover)? KT1::Core::Move::LayerTransition::Wet(terrain, layerChangeOffset): KT1::Core::Move::SeabedAtHeight(terrain, seabedSwitchDepth);

		const float landFactor = (stayInWaterCapable && !stayInWater && !inWaterLayer)
			? CustomParam(owner->unitDef, "supcom_land_speed_factor", 1.0f) : 1.0f;
		topSpeed *= KT1::Core::Move::WaterSpeedFactor(inWaterLayer, submarine || md->speedModClass == MoveDef::Ship, waterSpeedFactor, landFactor); // KT1 hook: Q-WATERPACK
		if (md->speedModClass == MoveDef::Hover || stayInWaterCapable)
			topSpeed *= KT1::Core::Move::WadeShare(terrain, layerChangeOffset);
	}

	if (maxWantedSpeed > 0.0f)
		topSpeed = std::min(topSpeed, maxWantedSpeed);
	const float stepTop = topSpeed;   // the most a whole step may be (StepCap): not lowered for a corner or one that crosses

	// MOV-020 R3: during the dip after moving on to a new point, no faster than the dip speed
	if (gs->frameNum < wpDipUntil || wpCoast)
		topSpeed = std::min(topSpeed, dipCap * maxSpeed);

	// corner speed. PARITY: faf-re ai/CAiPathSpline.cpp:1431-1475 with unit/core/Unit.cpp:14798-14848: with a further travel order queued a unit
	// drives at its top speed through the goal, slowed only by the turn circle to the point it drives to. It does not know the next leg:
	// no braking for the turn after the goal
	if (MakeWayOn() && !stop && owner->commandAI != nullptr) {
		if (CornerLog() && (gs->frameNum + owner->id) % GAME_SPEED == 0) {
			const CCommandQueue& q = owner->commandAI->commandQue;
			LOG("[SupComCorner] f=%d u=%d q=%d ids %d %d goal (%.0f,%.0f) top %.3f turnRate %.1f", gs->frameNum, owner->id, int(q.size()), q.empty()? 0: q[0].GetID(), (q.size() < 2)? 0: q[1].GetID(), goalPos.x, goalPos.z, topSpeed, turnRate);
		}

		const float3 p0 = SteerGoal() * XZVector;

		// path corner (recheck 03-100 #2): the unit steers at the engine's path waypoint, so a bend in the path short of the
		// goal is a corner as well, with no queued point to key it to. PARITY: the original makes each path waypoint the
		// destination of its steering spline and caps the speed by the turn circle and the stop toward that destination on
		// every step; here, while steering at a path waypoint more than a square short of the goal, that waypoint gets the
		// corner arc's cap and braking shape (turning onto the leg to the next path waypoint) and the turn-circle cap.
		bool steerAtPathWp = false;
		float3 w0, pathNext = -OnesVector;
		float pathFloor = 0.0f; // the path corner arc speed below which the turn-circle cap to w0 must not go
		if (earlyCurrWayPoint.y != -1.0f && scDetourSide == 0 && !GetDirectSteer() && !(RouteFollowOn() && rfActive && rfAimIdx >= 0)) {
			// steering at a point further along the path: that one is the corner; the last one is the goal, capped below
			const bool ahead = SteersAhead();
			w0 = (ahead? smoothTarget: earlyCurrWayPoint) * XZVector;
			pathNext = ahead? smoothNext: earlyNextWayPoint;
			steerAtPathWp = (w0.distance2D(p0) > SQUARE_SIZE) && !(ahead && smoothNext.y == -1.0f);
		}
		if (steerAtPathWp && pathNext.y != -1.0f) {
			const float3 w1 = pathNext * XZVector;
			if (w1.distance2D(w0) > SQUARE_SIZE) {
				const float3 here = owner->pos * XZVector;
				const float3 in = (w0 - here).SafeNormalize2D();
				const float3 out = (w1 - w0).SafeNormalize2D();
				const float arrival = std::max(goalRadius, float(SQUARE_SIZE));
				// PARITY: capped from the travel turn rate, as the turn circle (CAiPathSpline mTurnRate, recheck 03-102 #1)
				const float w = baseTurnRate * math::TWOPI / SPRING_CIRCLE_DIVS;
				const float cap = KT1::Core::Move::PathCornerCap(in.x, in.z, out.x, out.z, arrival, w);
				if (cap > 0.0f) {
					const float allow = KT1::Core::Move::BrakeAllow(cap, decRate, (w0 - here).Length2D() - arrival);
					// MOV-020 R4: no slower than the waypoint dip speed
					const float dipFloor = (wpDip > 0.0f && wpDipFrames > 0)? wpDip * maxSpeed: 0.0f;
					if (CornerLog() && (gs->frameNum + owner->id) % 5 == 0)
						LOG("[SupComCorner] f=%d u=%d path corner (%.0f,%.0f) cap %.3f allow %.3f top %.3f speed %.3f", gs->frameNum, owner->id, w0.x, w0.z, cap, allow, topSpeed, scSpeed);
					topSpeed = std::min(topSpeed, std::max({allow, cap, dipFloor}));
					pathFloor = std::max(cap, dipFloor);
				}
			}
		}

		// turn circle (courses trace L5070: a tank arriving on the heading its last turn left it with, 16 deg against a 60 deg
		// leg, had the next point inside its turn circle and looped round it at full speed): a target at distance D and angle
		// phi off the heading lies inside the circle of radius R tangent to the heading when D < 2 R sin(phi), so the speed
		// is capped at TURN_CIRCLE_SHARE x turnRate x D / (2 sin phi) for the goal.
		// MOV-PAR M-3 (parity plan 3): about half the speed the turn rate allows on that circle
		// (was 0.9), with no floor (was a tenth of the top speed) and no dead zone ahead (was 15 deg; a target nearly ahead
		// has a huge circle, so no cap in effect).
		{
			const float3 here = owner->pos * XZVector;
			// PARITY: the circle is tangent to the travel direction and turned at the travel rate (CAiPathSpline mTurnRate);
			// a hover's body facing rate applies only to the body afterwards (recheck 03-102 #1)
			const float3 fwd = (MotionDir() * XZVector).SafeNormalize2D();
			const float w = baseTurnRate * math::TWOPI / SPRING_CIRCLE_DIVS;
			const auto CircleCap = [&](const float3& target) {
				const float3 rel = (target * XZVector) - here;
				const float D = rel.Length2D();
				if (D <= 1e-3f)
					return topSpeed;
				const float sinPhi = math::fabs(fwd.x * rel.z - fwd.z * rel.x) / D;
				if (sinPhi < 1e-3f)
					return topSpeed;
				return TURN_CIRCLE_SHARE * w * D / (2.0f * sinPhi);
			};

			float circ = CircleCap(p0);
			// recheck 03-100 #2: the path waypoint being steered at is a destination too, kept above its corner arc speed
			if (steerAtPathWp)
				circ = std::min(circ, std::max(CircleCap(w0), std::min(pathFloor, topSpeed)));
			if (CornerLog() && circ < topSpeed && (gs->frameNum + owner->id) % 5 == 0)
				LOG("[SupComCorner] f=%d u=%d circle cap %.3f (top %.3f, speed %.3f)", gs->frameNum, owner->id, circ, topSpeed, scSpeed);
			topSpeed = std::min(topSpeed, circ);
		}
	}

	// MO5: a wide turner slows with the angle to its point, measured from the stern when it backs straight to it
	if (turnsWide && !stop) {
		float d = 0.0f;
		const float align = GoalAlign(d);
		topSpeed *= KT1::Core::Move::WideTurnSpeed(wantReverse? -align: align);
	}

	if (crossCap >= 0.0f)
		topSpeed = std::min(topSpeed, crossCap);

	wantedSpeed = topSpeed * (1 - stop);

	// distance left to the point where the unit should be at rest: the goal itself
	// for move orders, the goal radius for orders that only need to come within reach
	float stopDist = NO_STOP;

	// FRM-006: a follower brakes for its place, which moves: never through it, and off again as soon as it is far enough on
	const bool follows = FollowingLeader();
	const bool through = !follows && (wpCoast || SpeedThroughQueued(owner));
	if (KT1::Core::Move::ResumeTravel(scBraking, stop || scStopNow, gqHeld, through)) {
		scBraking = false;
		scPhase = PHASE_DRIVE;
	}
	if (!stop && follows) {
		stopDist = followAim.distance2D(owner->pos);
		if (scBraking && stopDist > StoppingDistance(scSpeed) + GAPQ_RESUME)
			scBraking = false;
	} else if (!stop && !through) {
		const float stopRadius = ((goalRadius > SQUARE_SIZE)? goalRadius: 0.0f) + extraRadius;

		stopDist = goalPos.distance2D(owner->pos) - stopRadius;

		// at rest well short of the stopping point (pushed away, or the path bent): go again
		if (scBraking && KT1::Core::Move::DrivesAgain(scSpeed, stopDist, (goalRadiusParam >= 0.0f || goalRadius < SQUARE_SIZE)? std::max(goalRadius, 0.5f): std::max(goalRadius, float(SQUARE_SIZE)), PressesAtTaken()))
			scBraking = false;
	}

	if (CornerLog() && (gs->frameNum + owner->id) % 3 == 0)
		LOG("[SupComSpeed] f=%d u=%d top %.3f wanted %.3f speed %.3f stop %d stopDist %.1f brk %d phase %d q %d gq %d dir %d want %d through %d progress %d coast %d nowstop %d", gs->frameNum, owner->id, topSpeed, wantedSpeed, scSpeed, int(stop), (stopDist == NO_STOP)? -1.0f: stopDist, int(scBraking), int(scPhase), int(owner->commandAI->commandQue.size()), int(gqAhead), scDir, wantDir, int(wpThrough), int(progressState), int(wpCoast), int(scStopNow));

	// SupComGapQueue: at rest no nearer the gap than a footprint behind the unit queued before this one
	if (!stop && gqAhead) {
		const float room = std::max(gqRoom, 0.0f);
		const float need = StoppingDistance(scSpeed) + GAPQ_RESUME;

		// braking for the queue, not for the goal: drive again once the room ahead exceeds the stopping distance
		if (gqHeld && scBraking && room > need && stopDist > need)
			scBraking = false;

		gqHeld = (room < stopDist && room <= need + scSpeed);
		stopDist = std::min(stopDist, room);
	} else if (gqHeld) {
		if (scBraking && !stop && stopDist > StoppingDistance(scSpeed) + GAPQ_RESUME)
			scBraking = false;

		gqHeld = false;
	}

	float dist = 0.0f;

	// supcom_blocked_restart_delay: held against the map edge (blocked there, or resting there), the next movement from rest waits this long (counted from the first
	// frame it wants to move again; a new goal restarts the count)
	bool deadHold = false;
	// resting with the footprint against the map edge counts as held there (an order that ended on arrival at the edge)
	if (restartDelay > 0 && scSpeed <= 0.0f && !blockedSinceMove && FootprintAtMapEdge())
		blockedSinceMove = true;
	// at rest against the map edge with an order: the edge blocked the last step, so the next one is a blocked restart (MOV-007 R3)
	if (blockedRestart > 0.0f && scSpeed <= 0.0f && !stop && !scBraking && FootprintAtMapEdge())
		scRestart = true;
	if (restartDelay > 0 && blockedSinceMove && !stop && scSpeed <= 0.0f) {
		if (!goalPos.equals(deadGoal)) {
			deadGoal = goalPos;
			deadUntil = -1;
		}
		if (deadUntil < 0)
			deadUntil = gs->frameNum + restartDelay;
		if (gs->frameNum < deadUntil) {
			deadHold = true;
		} else {
			// the hold ends as a blocked restart: the first step is taken at the restart speed
			blockedSinceMove = false;
			deadUntil = -1;
			scRestart = !scBraking;
		}
	}

	if (deadHold) {
		scSpeed = 0.0f;
		dist = 0.0f;
	} else if (scRestart && blockedRestart > 0.0f && !stop && !scBraking) {
		// recheck 03-113: with no restart speed (the default 0) a blocked step is followed by the ordinary advance from rest
		// the step after a blocked one is taken at the restart speed, once any turn on the spot from rest is done
		scDir = wantDir;
		if (scSpeed <= 0.0f && !backTurn && HoldForTurn(wantDir)) {
			dist = 0.0f;
		} else {
			scPhase = PHASE_DRIVE;
			scSpeed = KT1::Core::Move::RestartStep(blockedRestart * maxSpeed, topSpeed, stopDist);
			dist = scSpeed;
		}
	} else if (scSpeed > 0.0f && wantDir != scDir) {
		// change of direction: brake to rest first
		dist = Advance(topSpeed, NO_STOP, true);
	} else {
		if (scSpeed <= 0.0f)
			scDir = wantDir;

		// SupComTurnGo: from rest, turn on the spot until the heading (backwards when reversing) is within the move-off
		// angle of the way; the base class turns the heading meanwhile
		if (scSpeed <= 0.0f && !stop && !backTurn && HoldForTurn(wantDir))
			dist = 0.0f;
		// PARITY: faf-re CAiPathSpline.cpp:279-295, RUnitBlueprint.cpp:374: under half its top speed a unit that turns on the
		// spot has a speed cap of 0 until its front is on the way, so it brakes for the turn as well
		else if (scSpeed > 0.0f && scSpeed < 0.5f * maxSpeed && !stop && !backTurn && HoldForTurn(wantDir))
			dist = Advance(topSpeed, NO_STOP, true);
		else
			dist = Advance(topSpeed, stopDist, stop);
	}

	// a pending restart waits through frames at rest (turning on the spot, the edge dead time) for the first step taken
	if (dist > 0.0f || stop || scBraking || blockedRestart <= 0.0f)
		scRestart = false;

	// MOV-PAR M-11: with a facing rate the path direction turns at the def's turn rate towards the way while the body yaws
	// after it at the facing rate; at rest the path direction is the body's. Recheck 03-100 #3: heading-free (a hover body
	// handed to the hull-turn rule) the path direction turns the same way while the body faces elsewhere. PARITY: the
	// original's spline turns its travel at max(turn rate, speed / turn radius) whatever the body does.
	if (facingRate > 0.0f || HeadingLocked()) {
		// backing straight to a goal the rear faces the way; between backing and going on forwards (at rest for a frame, the order
		// still under way) the path direction stays its own, the slower body follows it
		const float3 w = waypointDir * (wantReverse? -1.0f: 1.0f) * XZVector;
		if (dist <= 0.0f && scSpeed <= 0.0f && (stop || progressState != Active)) {
			travelHeading = owner->heading;
		} else if (w.SqLength2D() > 1e-6f) {
			const short want = GetHeadingFromVector(w.x, w.z);
			const float rate = KT1::Core::Move::TravelTurnLimit(baseTurnRate, scSpeed, turnRadius, SPRING_CIRCLE_DIVS / math::TWOPI);
			const int limit = std::max(1, int(rate));
			travelHeading = KT1::Core::Move::TurnHeadingToward(short(travelHeading), want, limit);
		}
	} else {
		// the path direction is the body's, so a switch to heading-free starts from where the unit faces
		travelHeading = owner->heading;
	}

	const float3 motionDir = MotionDir();
	float3 moveRequest = motionDir * (dist * scDir);

	// PARITY: CAiPathSpline.cpp:1424-1437 sideways grip: the part of the last step across the new direction carries over, shrunk by at
	// most the steer force each frame (a unit slides wide in turns; one with high grip barely). Not from a line-up below: that is no travel
	// of the unit's own, the original has none. Carried over, it took a tank past the gap's line and back for good (PTH-002-A, L22214)
	const bool fromLineUp = std::exchange(linedUp, false);
	if (!moveRequest.same(ZeroVector) && KT1::Core::Move::CarriesSide(fromLineUp)) {
		float sideX = 0.0f, sideZ = 0.0f;
		KT1::Core::Move::SideCarry(owner->speed.x, owner->speed.z, motionDir.x, motionDir.z, steerForce, sideX, sideZ);
		moveRequest.x += sideX;
		moveRequest.z += sideZ;
		// Switch SupComStepCap, default 1 (0: the slide comes on top of the way forwards)
		static const SupComSimSwitch::Switch stepCapOn{"SupComStepCap", true};
		if (stepCapOn)
			KT1::Core::Move::StepCap(moveRequest.x, moveRequest.z, std::max(stepTop, dist));
	}

	if (!stop && dist > 0.0f) {
		KT1::Core::Move::RoomWait wait{roomPos.x, roomPos.z, roomSince, roomSeen, roomOff};
		const bool keeps = wait.Keeps(owner->pos.x, owner->pos.z, gs->frameNum, GAME_SPEED, float(SQUARE_SIZE));
		roomPos = float3(wait.x, 0.0f, wait.z);
		roomSince = wait.since; roomSeen = wait.seen; roomOff = wait.off;
		if (keeps)
			KeepOffStructures(moveRequest);
	}

	moveRequest.x = GridStep(owner->pos.x, moveRequest.x);
	moveRequest.z = GridStep(owner->pos.z, moveRequest.z);

	if (!moveRequest.same(ZeroVector)) {
		bool blocked = false;
		bool byStructure = false;

		// MOV-021 R2 (pathing fix): out of the blocked space the unit started in, never into another obstacle
		if (positionStuck && SupComPushCap::On() && EntersNewObstacle(owner, owner->pos, owner->pos + moveRequest)) {
			blocked = true;
			byStructure = true;
		}

		// PTH-004-E: positionStuck lets the unit leave a structure, not enter
		// impassable terrain. Keep the same depth and area limits on a slide.
		const auto entersTerrain = [&](const float3& step) {
			const float3 next = owner->pos + step;
			if (!FootprintBlocked(next))
				return false;
			return !FootprintBlocked(owner->pos)
				|| FootprintDepth(next) > FootprintDepth(owner->pos) + 1e-3f
				|| FootprintOverlapArea(next) > FootprintOverlapArea(owner->pos) + 1e-3f;
		};
		blocked = blocked || entersTerrain(moveRequest);

		if (!positionStuck) {
			// a refused step lines up first (PTH-002: a unit at a gap its own width, a few elmos off its line, or
			// grazing the wall face by a hundredth of an elmo, was refused every step): the nearest sideways offset,
			// across the step's main axis, from which the forward part of the step fits, approached by at most the
			// step's length. Nearest first, the positive side first on a tie (deterministic).
			if (blocked && MakeWayOn()) {
				linedUp = true;
				const bool alongX = (math::fabs(moveRequest.x) >= math::fabs(moveRequest.z));
				const float3 fwd = alongX? float3(moveRequest.x, 0.0f, 0.0f): float3(0.0f, 0.0f, moveRequest.z);
				const float3 lat = alongX? float3(0.0f, 0.0f, 1.0f): float3(1.0f, 0.0f, 0.0f);
				const float stepLen = moveRequest.Length2D();

				// candidates: 0 (the forward part alone: a heading a little off a gap's axis grazes its walls), then the
				// footprint's lower edge snapped onto the square boundary below or above it (a gap exactly its own width
				// leaves only FOOTPRINT_SIDE_EPS of play), the smaller shift first, then a grid either side
				const float latPos = alongX? owner->pos.z: owner->pos.x;
				const float lowEdge = latPos - std::max(footprintX, footprintZ) * 0.5f + FOOTPRINT_SIDE_EPS;
				const float below = math::floor(lowEdge / SQUARE_SIZE) * SQUARE_SIZE - lowEdge + 0.001f;
				const float above = below + SQUARE_SIZE;
				// march speed: the same list as before (0, the two edge shifts, then the grid either side), worked out per index so a blocked step allocates nothing
				const bool belowFirst = math::fabs(below) <= math::fabs(above);
				const size_t candCount = 3 + size_t(int(LINEUP_MAX / LINEUP_STEP) * 2);
				const auto cand = [&](size_t i) -> float {
					if (i == 0) return 0.0f;
					if (i == 1) return belowFirst? below: above;
					if (i == 2) return belowFirst? above: below;
					const int g = int(i) - 2;
					return LINEUP_STEP * float((g + 1) / 2) * ((g & 1)? 1.0f: -1.0f);
				};

				for (size_t k = 0; k < candCount && blocked; k++) {
					const float d = cand(k);
					const float3 off = lat * d;

					if (math::fabs(d) > LINEUP_MAX)
						continue;
					if (FootprintBlocked(owner->pos + off + fwd) || (k > 0 && !LineFits(owner->pos, owner->pos + off)))
						continue;

					const float m = std::min(math::fabs(d), stepLen);
					moveRequest = (k == 0)? fwd: lat * ((d > 0.0f)? m: -m);
					moveRequest.x = GridStep(owner->pos.x, moveRequest.x);
					moveRequest.z = GridStep(owner->pos.z, moveRequest.z);
					blocked = FootprintBlocked(owner->pos + moveRequest);
				}

				// no line-up within reach (pressed against a wall face further from the gap): the step's other part alone,
				// along the wall towards where the unit steers; the line-up above takes over once it is near the gap's line
				if (blocked) {
					const float3 side = alongX? float3(0.0f, 0.0f, moveRequest.z): float3(moveRequest.x, 0.0f, 0.0f);

					if (!side.same(ZeroVector) && !FootprintBlocked(owner->pos + side)) {
						moveRequest = side;
						blocked = false;
					}
				}
			}

			// pathing fix 8 (L11603: refusing the whole step broke PTH-002-J, PTH-004-B, where a unit slides round arrived units): only the
			// part of the step into a standing unit in contact is taken off (MOV-007 R1 occupied space); sliding along it is kept, and a step
			// with nothing left is refused
			bool headOnSlide = false;
			// MO14 (KT1::Core::Move::ClosedIn): on the same map squares as standing units all round it, a unit drives on; what it touches
			// pushes. Never into terrain or another structure. Switch SupComClosedIn, default 1
			static const SupComSimSwitch::Switch closedInOn{"SupComClosedIn", true};
			// asked: the whole step it wanted; margin: 0 for footprints that overlap, a square for those that only share map squares, which
			// the engine refuses as well (L22118: the commander stood 8.1 and 7.9 between four tanks, one of them overlapped)
			const float3 asked = moveRequest;
			// Only the check below starts it (ClosedIn). It goes on until the unit is off every one too light to push it, or its order is over: past
			// the first it stood on that tank alone, no longer closed in, and every step but the one back was refused (full-goal ESCAPE, seed 3).
			// PARITY: a unit with less than a tenth of the pair's weight against it takes no push and keeps its speed and line (faf-re Sim
			// DoCollisionsFor, sim/Sim.cpp:26805, 26823-26830, kMinPushFactor), and no step is refused for a mobile unit
			// (ai/CAiSteeringImpl.cpp:906-910). DESIGN: that it ends once off them, and that the parked one stays where it is (the original
			// shoves it aside). Switch SupComClosedInNoShove, default 1
			static const SupComSimSwitch::Switch untilOff{"SupComClosedInNoShove", true};
			const bool wasClosedIn = std::exchange(closedInStep, false);
			const auto closedIn = [&](float margin) {
				if (!closedInOn || stop || progressState != Active || owner->moveDef == nullptr || AtFullGoal())
					return false;
				QuadFieldQuery q;
				q.threadOwner = ThreadPool::GetThreadNum();
				const float half = std::max(owner->moveDef->xsize, owner->moveDef->zsize) * SQUARE_SIZE * 0.5f;
				quadField.GetUnitsExact(q, owner->pos, half * 2.0f + 2.0f * SQUARE_SIZE, false);
				const auto shares = [&](const CUnit* u) {
					if (u == owner || u->moveDef == nullptr || u->IsFlying() || u->GetTransporter() != nullptr
							|| !KT1::Core::Move::StandsInTheWay(u->IsMoving(), u->moveType->progressState == AMoveType::Active))
						return false;
					const float reach = half + std::max(u->moveDef->xsize, u->moveDef->zsize) * SQUARE_SIZE * 0.5f + margin;
					return math::fabs(owner->pos.x - u->pos.x) < reach && math::fabs(owner->pos.z - u->pos.z) < reach;
				};
				std::array<float3, 16> places;   // DESIGN: more than fit round one unit
				int count = 0;
				bool allLight = true;
				for (const CUnit* u: *q.units) {
					if (!shares(u))
						continue;
					allLight = allLight && KT1TooLightToPush(owner, u);
					if (count < static_cast<int>(places.size()))
						places[count++] = owner->pos - u->pos;
				}
				const bool goesOn = untilOff && wasClosedIn && count > 0 && allLight && !entersTerrain(asked);
				closedInStep = (goesOn || KT1::Core::Move::ClosedIn(count, [&](int i) { return places[i]; }))
					&& !EntersNewObstacle(owner, owner->pos, owner->pos + asked);
				return closedInStep;
			};
			// KT1::Core::Move::StaysClear, AlongSide: past parked units, the part of the step that keeps the footprints as they stand apart. A
			// contact counts from half a square off and points from centre to centre, so between two of them, or steered at a corner, it took
			// the whole step. Less than a tenth left is head on, below. Switch SupComPassBeside, default 1
			static const SupComSimSwitch::Switch passBesideOn{"SupComPassBeside", true};
			// Switch SupComPassTowards, default 1 (0: a step along the parked one's side is taken wherever it leads)
			static const SupComSimSwitch::Switch passTowardsOn{"SupComPassTowards", true};
			const auto passesBeside = [&]() {
				if (!passBesideOn || stop || progressState != Active || owner->moveDef == nullptr)
					return false;
				QuadFieldQuery q;
				q.threadOwner = ThreadPool::GetThreadNum();
				const float half = std::max(owner->moveDef->xsize, owner->moveDef->zsize) * SQUARE_SIZE * 0.5f;
				quadField.GetUnitsExact(q, owner->pos, half * 2.0f + 2.0f * SQUARE_SIZE, false);
				float3 step = moveRequest;
				const float3 ways[3] = {currWayPoint - owner->pos, nextWayPoint - owner->pos, goalPos - owner->pos};
				bool leadsOn = true;
				for (const CUnit* u: *q.units) {   // a part once taken off stays off, so the order they come in does not matter
					if (u == owner || u->moveDef == nullptr || u->IsFlying() || u->GetTransporter() != nullptr)
						continue;
					const float reach = half + std::max(u->moveDef->xsize, u->moveDef->zsize) * SQUARE_SIZE * 0.5f;
					float3 along = moveRequest;
					if (!KT1::Core::Move::AlongSide(owner->pos.x - u->pos.x, owner->pos.z - u->pos.z, along.x, along.z, reach))
						return false;
					if (along.x == 0.0f) step.x = 0.0f;
					if (along.z == 0.0f) step.z = 0.0f;
					const bool offX = (along.x != moveRequest.x), offZ = (along.z != moveRequest.z);
					if (offX || offZ) {
						leadsOn = leadsOn && std::any_of(std::begin(ways), std::end(ways), [&](const float3& way) {
							return offX? KT1::Core::Move::SlidesOn(along.z, way.z, owner->pos.z - u->pos.z, reach)
								: KT1::Core::Move::SlidesOn(along.x, way.x, owner->pos.x - u->pos.x, reach);
						});
					}
				}
				if (passTowardsOn && !leadsOn)
					return false;
				if (step.SqLength2D() < Square(0.1f * moveRequest.Length2D()) || FootprintBlocked(owner->pos + step) || EntersNewObstacle(owner, owner->pos, owner->pos + step))
					return false;
				moveRequest = step;
				return true;
			};
			// KT1::Core::Move::WayOut: the step leads out of the parked units it overlaps. The two refusals below judge a step by the goal and by the
			// side of an earlier slide; a tank that had clipped a corner stood there until its order ended, because its way out led a little away
			// from the goal (PTH-004-A, seed 6). DESIGN; PARITY: in the original no step is refused for a mobile unit
			// (faf-re ai/CAiSteeringImpl.cpp:906-910). Switch SupComSlideOutKept, default 1
			static const SupComSimSwitch::Switch slideOutKept{"SupComSlideOutKept", true};
			const auto leadsOut = [&](const float3& step) {
				if (!slideOutKept || stop || progressState != Active || owner->moveDef == nullptr)
					return false;
				QuadFieldQuery q;
				q.threadOwner = ThreadPool::GetThreadNum();
				const float half = std::max(owner->moveDef->xsize, owner->moveDef->zsize) * SQUARE_SIZE * 0.5f;
				quadField.GetUnitsExact(q, owner->pos, half * 2.0f + 2.0f * SQUARE_SIZE, false);
				KT1::Core::Move::WayOut way;
				for (const CUnit* u: *q.units) {
					if (u == owner || u->moveDef == nullptr || u->IsFlying() || u->GetTransporter() != nullptr)
						continue;
					way.Look(owner->pos.x - u->pos.x, owner->pos.z - u->pos.z, step.x, step.z,
						half + std::max(u->moveDef->xsize, u->moveDef->zsize) * SQUARE_SIZE * 0.5f);
				}
				return way.Leads();
			};
			// asked only where a step loses something: at a contact here, at a refusal below
			const bool drivesOut = !blocked && supcomStandingContact.SqLength2D() > 0.0f && closedIn(0.0f);
			if (!blocked && !drivesOut && StandingBlocksOn() && supcomStandingContact.SqLength2D() > 0.0f && !passesBeside()) {
				const float3 n = supcomStandingContact * (1.0f / supcomStandingContact.Length2D());
				const float into = moveRequest.x * n.x + moveRequest.z * n.z;
				if (into < 0.0f) {
					const float3 wanted = moveRequest;
					ForgetSlideSide();
					moveRequest.x -= n.x * into;
					moveRequest.z -= n.z * into;
					moveRequest.x = GridStep(owner->pos.x, moveRequest.x);
					moveRequest.z = GridStep(owner->pos.z, moveRequest.z);
					blocked = (moveRequest.SqLength2D() < Square(0.01f));
					// PTH-008 v2 R3 (G0-PTHSLIDE [crowd_short]: a crowd of four standing units short of the goal was gone round on one
					// side by every kind, none stopped): against two standing units side by side the contact normal points straight
					// back, the step lost all of it and was refused every frame until the order ended short of the crowd. A head-on
					// step (less than a tenth left) slides along the contact face instead, at the step's length: on the side already
					// chosen for this goal, else to the right of the step (DESIGN: R2 gives no side for a centred start). Switch
					// SupComStandingHeadOnSlide, default 1
					if (HeadOnSlideOn() && progressState == Active && moveRequest.SqLength2D() < Square(0.1f * wanted.Length2D())) {
						if (!scSlideGoal.same(goalPos)) { scSlideGoal = goalPos; scSlideSide = 0; }
						const float len = wanted.Length2D();
						// along the face, perpendicular to n; the side sign of a slide d is sign(d.z * n.x - d.x * n.z), as below
						const float3 alongA = float3(-n.z, 0.0f, n.x) * len;      // side sign -1
						const float3 alongB = float3(n.z, 0.0f, -n.x) * len;      // side sign +1
						const float3 right = float3(-wanted.z, 0.0f, wanted.x);
						const int rightSign = ((alongA.x * right.x + alongA.z * right.z) >= 0.0f)? -1: 1;
						int want = (scSlideSide != 0)? scSlideSide: rightSign;
						// A slide gets the unit nowhere where a structure or terrain stands beside the one in its way: a tank before an engineer at
						// work in the only gap slid off its line, came round to its corner and shoved it out (PROBE-MOVE2-WORKER-ONLY-WAY, L23277).
						// The other side then, if none is chosen yet, else none. PARITY: in the original it stands there until its order ends
						// (faf-re ai/CAiPathNavigator.cpp:1833-1875). Switch SupComSlideOpenSide, default 1
						static const SupComSimSwitch::Switch openSideOn{"SupComSlideOpenSide", true};
						const auto openSide = [&](int sign) {
							QuadFieldQuery q;
							q.threadOwner = ThreadPool::GetThreadNum();
							quadField.GetUnitsExact(q, owner->pos, HalfSize() * 2.0f + 2.0f * SQUARE_SIZE, false);
							const float3 dir = ((sign < 0)? alongA: alongB) * (1.0f / std::max(len, 1e-3f));
							const CUnit* ahead = nullptr;   // the one most straight ahead, the lowest id of two alike
							float least = 0.0f;
							for (const CUnit* u: *q.units) {
								if (u == owner || u->moveDef == nullptr || u->IsFlying() || u->GetTransporter() != nullptr)
									continue;
								const float3 to = (u->pos - owner->pos) * XZVector;
								if (to.dot(n) >= 0.0f)
									continue;
								const float off = math::fabs(to.dot(dir));
								if (ahead == nullptr || off < least || (off == least && u->id < ahead->id)) {
									ahead = u;
									least = off;
								}
							}
							if (ahead == nullptr)
								return true;
							const float reach = HalfSize() + std::max(ahead->moveDef->xsize, ahead->moveDef->zsize) * SQUARE_SIZE * 0.5f;
							const float3 beside = ahead->pos + dir * reach;
							return !FootprintBlocked(beside) && !FootprintOnStructure(beside);
						};
						const bool noWay = openSideOn && !openSide(want) && (scSlideSide != 0 || !openSide(want = -want));
						// wedged in the seam of two standing units, a step straight along the face runs into the second one: back out
						// at 45 degrees, away from the contact and to the chosen side, so the next step touches one unit and slides on it
						float3 slide = ((want < 0)? alongA: alongB) + n * len;
						slide *= len / std::max(slide.Length2D(), 1e-3f);
						slide.x = GridStep(owner->pos.x, slide.x);
						slide.z = GridStep(owner->pos.z, slide.z);
						if (!noWay && slide.SqLength2D() >= Square(0.01f) && !FootprintBlocked(owner->pos + slide)) {
							moveRequest = slide;
							blocked = false;
							headOnSlide = true;
						}
					}
					// pathing fix 12 (L11677 PTH-006-E: a line-up step along the wall face towards a held gap, its inward part taken off,
					// left a step back and away; the mover took it, left the contact margin and stepped in again): a step that keeps
					// less than half its reach along its own line is refused. Switch SupComStandingKeepHalf, default 1
					// pathing fix 14 (L11698: fix 13 lost PTH-006-E: its sideways steps come from the path line-up, not the terrain make-way):
					// the test is the goal instead: a step that, its inward part off, moves away from the goal (more than a tenth of its
					// length) is refused; a slide across the goal line (PTH-002-I round an idle unit) is kept
					const float3 toGoal = (SteerGoal() - owner->pos) * XZVector;
					const float goalLen = toGoal.Length2D();
					bool ledOut = false;   // such a step is no slide round a unit: its side is not kept
					if (!blocked && !headOnSlide && StandingKeepHalfOn() && goalLen > 0.0f
							&& (moveRequest.x * toGoal.x + moveRequest.z * toGoal.z) / goalLen < -0.1f * moveRequest.Length2D()) {
						ledOut = leadsOut(moveRequest);
						blocked = !ledOut;
					}
					// pathing fix 15 (L11764 PTH-006-E seed 3: the mover slid along the wall face to one side of the unit in the gap, the
					// line-up brought it back across the path line and it slid out to the other side, about every 400 frames): the side of
					// the slide round a standing unit is kept for the goal; a slide to the other side is refused. Switch
					// SupComStandingSlideOnce, default 1. PTH-008 v1 R1, R2, R6 (G0-PTHSLIDE [pass_side]: side_switches 0 in every case, the side
					// follows the start offset): the side chosen at first contact is kept, never switched
					if (!blocked && StandingSlideOnceOn()) {
						if (!scSlideGoal.same(goalPos)) { scSlideGoal = goalPos; scSlideSide = 0; }
						const float side = moveRequest.z * n.x - moveRequest.x * n.z;
						const int sideSign = (side > 0.1f * moveRequest.Length2D())? 1: ((side < -0.1f * moveRequest.Length2D())? -1: 0);
						if (sideSign != 0) {
							if (scSlideSide != 0 && sideSign != scSlideSide)
								blocked = !ledOut && !leadsOut(moveRequest);
							else if (!ledOut)
								scSlideSide = sideSign;
						}
					}
					// The projected step can now point across a wall beside the obstacle.
					blocked = blocked || entersTerrain(moveRequest);
					// closed in, what the contact leaves of the step may lead back into the one behind it: the whole step then
					if (blocked && closedIn(SQUARE_SIZE)) {
						moveRequest = asked;
						blocked = false;
						headOnSlide = false;
					}
				}
			}

			if (!blocked && !drivesOut) {
				float3 resultantMove;
				UpdatePos(owner, moveRequest, resultantMove, ThreadPool::GetThreadNum());
				blocked = !resultantMove.same(moveRequest);
				if (blocked && !headOnSlide && closedIn(SQUARE_SIZE)) {   // between two beside it there is no contact ahead
					moveRequest = asked;
					blocked = false;
				}

				// PTH-008 v2 R3 (L14625 yield log): a mover already inside two standing units (the collision pass let it in) has every
				// step into a new square refused by UpdatePos (GroundMoveType.cpp isSquareOpen: TestMovePositionForObjects finds their
				// squares under the footprint), the step away from them too, and stood there until its order ended. The head-on slide's
				// step is taken when it moves away from every standing unit it overlaps and the footprint fits the terrain
				if (blocked && headOnSlide && !FootprintBlocked(owner->pos + moveRequest)) {
					QuadFieldQuery q;
					q.threadOwner = ThreadPool::GetThreadNum();
					quadField.GetUnitsExact(q, owner->pos, HalfSize() * 2.0f + SQUARE_SIZE, false);
					const float3 next = owner->pos + moveRequest;
					bool away = true;
					int overlapped = 0;
					for (const CUnit* u: *q.units) {
						if (u == owner || u->moveDef == nullptr || u->IsMoving())
							continue;
						const float reach = HalfSize() + std::max(u->moveDef->xsize, u->moveDef->zsize) * SQUARE_SIZE * 0.5f;
						const float now = owner->pos.SqDistance2D(u->pos);
						if (now >= Square(reach))
							continue;
						overlapped++;
						if (next.SqDistance2D(u->pos) <= now)
							away = false;
					}
					// never onto a structure: a tank slid through the wall beside one that stood in its gap (PTH-008-E3, L22138)
					if (away && overlapped > 0 && !EntersNewObstacle(owner, owner->pos, next)) {
						resultantMove = moveRequest;
						blocked = false;
					}
				}

				// PTH-009-B (KT1::Core::Move::KeepsOff): right against a standing unit, not overlapping it but on the same map squares,
				// a step that comes no closer to any standing unit there is taken; never onto a structure or into terrain. Switch
				// SupComSlideOffSquares, default 1
				static const SupComSimSwitch::Switch slideOffOn{"SupComSlideOffSquares", true};
				if (blocked && passesBeside()) {
					resultantMove = moveRequest;
					blocked = false;
				}
				if (blocked && slideOffOn && supcomStandingContact.SqLength2D() > 0.0f && owner->moveDef != nullptr
						&& !FootprintBlocked(owner->pos + moveRequest) && !EntersNewObstacle(owner, owner->pos, owner->pos + moveRequest)) {
					QuadFieldQuery q;
					q.threadOwner = ThreadPool::GetThreadNum();
					const float half = std::max(owner->moveDef->xsize, owner->moveDef->zsize) * SQUARE_SIZE * 0.5f;
					quadField.GetUnitsExact(q, owner->pos, half * 2.0f + 2.0f * SQUARE_SIZE, false);
					// Switch SupComSlideOut, default 0: no case needs it beside SupComSlideOutKept
					static const SupComSimSwitch::Switch slideOut{"SupComSlideOut", false};
					bool keepsOff = true;
					int touching = 0;
					for (const CUnit* u: *q.units) {
						if (u == owner || u->moveDef == nullptr || u->IsFlying())
							continue;
						// both footprints snap to whole squares, so two units share squares up to one square further out than their boxes
						const float reach = half + std::max(u->moveDef->xsize, u->moveDef->zsize) * SQUARE_SIZE * 0.5f + SQUARE_SIZE;
						const float dx = owner->pos.x - u->pos.x, dz = owner->pos.z - u->pos.z;
						if (math::fabs(dx) >= reach || math::fabs(dz) >= reach)
							continue;
						touching++;
						if (u->IsMoving() || !(KT1::Core::Move::KeepsOff(dx, dz, moveRequest.x, moveRequest.z)
								|| (slideOut && KT1::Core::Move::NoDeeper(dx, dz, moveRequest.x, moveRequest.z, reach - SQUARE_SIZE))))
							keepsOff = false;
					}
					if (keepsOff && touching > 0) {
						resultantMove = moveRequest;
						blocked = false;
					}
				}

				// AI-005-F: overlapping a structure already, a step away from every structure it overlaps is taken (terrain permitting)
				if (blocked && StructEscapeOn() && owner->moveDef != nullptr && !FootprintBlocked(owner->pos + moveRequest)) {
					QuadFieldQuery q;
					q.threadOwner = ThreadPool::GetThreadNum();
					const float ohx = owner->moveDef->xsize * SQUARE_SIZE * 0.5f, ohz = owner->moveDef->zsize * SQUARE_SIZE * 0.5f;
					quadField.GetUnitsExact(q, owner->pos, ohx + ohz + 16.0f * SQUARE_SIZE, false);
					const float3 next = owner->pos + moveRequest;
					bool away = true;
					int overlapped = 0;
					for (const CUnit* u: *q.units) {
						if (u == owner || u->moveDef != nullptr || !u->IsBlocking())
							continue;
						const float shx = u->xsize * SQUARE_SIZE * 0.5f, shz = u->zsize * SQUARE_SIZE * 0.5f;
						if (math::fabs(owner->pos.x - u->pos.x) >= ohx + shx || math::fabs(owner->pos.z - u->pos.z) >= ohz + shz)
							continue;
						overlapped++;
						if (next.SqDistance2D(u->pos) <= owner->pos.SqDistance2D(u->pos))
							away = false;
					}
					if (away && overlapped > 0) {
						if (YieldLog())
							LOG("[SupComYield] f=%d unit %d on %d structure footprint(s): the step away is taken", gs->frameNum, owner->id, overlapped);
						blocked = false;
					}
				}

				// refused by a structure under the engine's own footprint (not by terrain or a unit)
				if (blocked) {
					const float3 next = owner->pos + moveRequest;
					const int nsx = int(next.x / SQUARE_SIZE);
					const int nsz = int(next.z / SQUARE_SIZE);

					byStructure = (CMoveMath::IsBlockedStructure(*owner->moveDef, nsx, nsz, owner, ThreadPool::GetThreadNum()) != 0);

					// courses L5866 lane 12 (MOV-020): a tank 4 elmos clear of a structure was refused by the engine's square
					// footprint (the move def's size) while its own footprint (supcom_footprint_x/z) touched no structure square;
					// this move type's footprint decides, so the step is taken
					// pathing fix (PATHING-ROOT-CAUSE cause 5): with SupComOneFootprint (mod option, default 1) the engine's footprint,
					// the one the collision response and the planner use, decides structure contact too, so no step is taken that the
					// collision pass then pushes back; 0: this move type's smaller footprint decides, as before
					if (!OneFootprintOn() && byStructure && !FootprintBlocked(next) && !FootprintOnStructure(next)) {
						byStructure = false;
						blocked = false;
					}
				}
			}
		}

		// at a full goal a step the parked units put back is no step (AtFullGoal)
		if (AtFullGoal() && !blocked && !stop && PutBackByParked(moveRequest))
			blocked = true;

		// AI-005-F wave 2 (L16521: 22138, 25506): a unit whose footprint already overlaps an impassable terrain square (speed mod 0,
		// a hill's side) had every step refused, steps away from it included. It steps straight away from the squares it overlaps,
		// whatever it wanted, until clear. DESIGN; switch SupComTerrainEscape, default 1
		if (blocked && !stop && TerrainEscapeOn() && owner->moveDef != nullptr) {
			float cx = 0.0f, cz = 0.0f;
			const int now = BlockedSquares(owner->pos, &cx, &cz);
			if (now > 0) {
				float3 away(owner->pos.x - cx, 0.0f, owner->pos.z - cz);
				away *= std::max(moveRequest.Length2D(), KT1::Core::Move::LeastEscape(GAME_SPEED)) / std::max(away.Length2D(), 1e-3f);
				// PTH-004-E: the same square count can mean a deeper overlap with the opposite wall.
				// Keep the ordinary step's depth and area limits while escaping a slope.
				const float3 escape = owner->pos + away;
				const int remaining = BlockedSquares(escape, nullptr, nullptr);
				if (remaining == 0 || (remaining <= now && FootprintDepth(escape) <= FootprintDepth(owner->pos) + 1e-3f
						&& FootprintOverlapArea(escape) <= FootprintOverlapArea(owner->pos) + 1e-3f)) {
					if (YieldLog())
						LOG("[SupComYield] f=%d unit %d on %d impassable terrain square(s): the step away is taken", gs->frameNum, owner->id, now);
					moveRequest = away;
					blocked = false;
				}
			}
		}

		// Same collision refusal as a step onto a blocked square, including a same-square step.
		// arty-stands-in-base: turned aside along the wall or to the gap's line (Core/Move/StructureRoom.h TurnOffWall). One that gets no
		// further than a square in half a second is let through for three squares, before its order ends for standing still (StuckAtRest):
		// the squares it blocks still decide. Not beside its goal: it stops there. Switch SupComWallAside, default 1
		if (!blocked && DeepensFixedProxy(owner, footprintX, footprintZ, moveRequest)) {
			static const SupComSimSwitch::Switch wallAside{"SupComWallAside", true};
			blocked = true;
			byStructure = true;
			if (wallAside && !stop && progressState == Active && !positionStuck) {
				KT1::Core::Move::RoomWait wait{wallPos.x, wallPos.z, wallSince, wallSeen, wallOff};
				const bool holds = wait.Keeps(owner->pos.x, owner->pos.z, gs->frameNum, GAME_SPEED / 2, float(SQUARE_SIZE));
				wallPos = float3(wait.x, 0.0f, wait.z);
				wallSince = wait.since; wallSeen = wait.seen; wallOff = wait.off;
				const auto clear = [&](float x, float z) {
					const float3 step(GridStep(owner->pos.x, x), 0.0f, GridStep(owner->pos.z, z));
					if (supcomStandingContact.SqLength2D() > 0.0f && step.x * supcomStandingContact.x + step.z * supcomStandingContact.z < 0.0f)
						return false;
					if (DeepensFixedProxy(owner, footprintX, footprintZ, step) || entersTerrain(step))
						return false;
					float3 taken;
					UpdatePos(owner, step, taken, ThreadPool::GetThreadNum());
					return taken.same(step);
				};
				if (!holds && goalPos.SqDistance2D(owner->pos) >= Square(2.0f * SQUARE_SIZE)) {
					blocked = false;
				} else if (KT1::Core::Move::TurnOffWall(moveRequest.x, moveRequest.z, clear)) {
					moveRequest.x = GridStep(owner->pos.x, moveRequest.x);
					moveRequest.z = GridStep(owner->pos.z, moveRequest.z);
					blocked = false;
				}
				byStructure = blocked;
				if (YieldLog())
					LOG("[SupComYield] f=%d unit %d at a wall: %s (%.2f, %.2f)", gs->frameNum, owner->id, blocked? "refused": holds? "aside": "let through", moveRequest.x, moveRequest.z);
			}
		}

		if (blocked) {
			if (YieldLog() && scBlockedFrames == 0 && !stop) {
				const float3 next = owner->pos + moveRequest;
				yieldLogSquares = true; FootprintBlocked(next); FootprintBlocked(owner->pos); yieldLogSquares = false;
				QuadFieldQuery q;
				q.threadOwner = ThreadPool::GetThreadNum(); // supcom: own per-thread query slot (desync 11460)
				quadField.GetUnitsExact(q, next, HalfSize() + SQUARE_SIZE, false);
				std::string near;
				for (const CUnit* u: *q.units) { if (u != owner) near += " " + std::to_string(u->id) + "@(" + std::to_string(int(u->pos.x)) + "," + std::to_string(int(u->pos.z)) + ")"; }
				LOG("[SupComYield] f=%d unit %d wanted step (%.2f, %.2f) to (%.1f, %.1f); our footprint %s; units near:%s", gs->frameNum, owner->id, moveRequest.x, moveRequest.z, next.x, next.z, FootprintBlocked(next)? "blocked": "fits", near.c_str());
			}
			// MOV-021 v1 R1 (pathing fix): a small push back along the line the unit tried to move, unless it is being pushed; it
			// changes position by less than one step at top speed and never into blocked squares
			const bool byTerrainStep = FootprintBlocked(owner->pos + moveRequest);
			const bool pressedSamePlace = (BlockMemoryOn() && scBlockedFrames > 0 && owner->pos.SqDistance2D(scBlockPos) < Square(SQUARE_SIZE));
			if (SupComPushCap::On() && !stop && scPushLen <= 0.0f && !(TerrainNoPushBackOn() && byTerrainStep) && !(PushBackOnceOn() && pressedSamePlace) && !(PushBackStructOnlyOn() && !byStructure)) {
				const float len = std::sqrt(moveRequest.x * moveRequest.x + moveRequest.z * moveRequest.z);
				if (len > 0.0f) {
					const float3 back = float3(-moveRequest.x / len, 0.0f, -moveRequest.z / len) * (SupComPushCap::PushBackFrac() * maxSpeed);
					if (!FootprintBlocked(owner->pos + back)) {
						scPushBack = back;
						scPushStep = 0;
						scPushOverlap = false;
						PushTickEnd();
					}
				}
			}
			// the step is not taken and the speed is lost
			moveRequest = ZeroVector;
			scSpeed = 0.0f;
			scPhase = PHASE_DRIVE;
			scRestart = (!stop && !scBraking);
			// the restart delay is for a unit held against the map edge only (window B); a step blocked by a unit or a
			// structure inland (a walker under a transport, a queue) keeps moving off as before
			if (!stop && FootprintAtMapEdge()) {
				blockedSinceMove = true;
				deadUntil = -1;
			}
			if (YieldLog() && scBlockedFrames == 0 && !stop) {
				const bool byTerrain = FootprintBlocked(owner->pos + moveRequest) && !FootprintBlocked(owner->pos);
				LOG("[SupComYield] f=%d unit %d step refused by %s at (%.1f, %.1f) heading (%.2f, %.2f) step (%.2f, %.2f) wp (%.0f, %.0f)", gs->frameNum, owner->id,
					byStructure? "a structure": (byTerrain? "terrain": "a unit or the engine"), owner->pos.x, owner->pos.z, flatFrontDir.x, flatFrontDir.z, moveRequest.x, moveRequest.z,
					static_cast<float>(currWayPoint.x), static_cast<float>(currWayPoint.z));
			}
			scBlockedFrames += int(!stop);
			scBlockPos = owner->pos;
			scStructFrames = (byStructure && !stop)? scStructFrames + 1: 0;

			ReRequestPath(false);
		} else {
			positionStuck = false;
			if (YieldLog() && scBlockedFrames > 0)
				LOG("[SupComYield] f=%d unit %d moves again after %d refused frames", gs->frameNum, owner->id, scBlockedFrames);
			if (!BlockMemoryOn() || scBlockedFrames == 0 || owner->pos.SqDistance2D(scBlockPos) >= Square(SQUARE_SIZE))
				scBlockedFrames = 0;
			if (!StructMemoryOn() || owner->pos.SqDistance2D(scBlockPos) >= Square(SQUARE_SIZE))
				scStructFrames = 0;
		}
	}

	ClipPlayableStep(owner, moveRequest);
	oldSpeed = owner->speed.dot(motionDir);
	newSpeed = moveRequest.dot(motionDir);

	// reported velocity is the step's displacement
	owner->SetVelocityAndSpeed(moveRequest);
	resultantForces = moveRequest;

	UpdateTurnRate();
}

float CSupComGroundMoveType::CurrentDepth() const
{
	// PARITY: CUnitMotion SnapToWater stores the floor-clamped elevation in mSubElevation, so a shallow-floor lift is
	// kept after the water deepens again, until the next dive order (recheck 03-119 #1)
	if (!IsDiving())
		return (liftDepth >= 0.0f)? std::min(liftDepth, depthTo): depthTo;

	return KT1::Core::SubDive::DepthNow(depthFrom, depthTo, gs->frameNum - depthStartFrame, depthFrames);
}

bool CSupComGroundMoveType::IsDiving() const
{
	return KT1::Core::SubDive::Timing(gs->frameNum - depthStartFrame, depthFrames).changing;
}

bool CSupComGroundMoveType::DepthMoving() const
{
	return submarine && KT1::Core::SubDive::Timing(gs->frameNum - depthStartFrame, depthFrames).needsUpdate;
}

bool CSupComGroundMoveType::BelowSurface() const
{
	return submarine && diveDepth > 0.0f && KT1::Core::SubDive::BelowSurface(subOrdered, IsDiving());
}

// reads only what no step changes for this frame (partFrom), so any thread may ask while others take their steps
bool CSupComGroundMoveType::OtherPart(const CUnit& a, const CUnit& b)
{
	using namespace KT1::Core::SubDive;
	const auto part = [](const CUnit& u) {
		if (u.moveDef != nullptr && u.moveDef->isSubmarine) {
			if (const auto* mt = dynamic_cast<const CSupComGroundMoveType*>(u.moveType); mt != nullptr && mt->submarine)
				return PartOf(true, mt->diveDepth > 0.0f && DownFor(gs->frameNum, mt->partFrom, mt->subOrdered, mt->diveFromSub), false);
		}
		return PartOf(false, false, u.IsUnderWater());
	};
	return part(a) != part(b);
}

bool CSupComGroundMoveType::DivedPast(const CSolidObject* a, const CSolidObject* b)
{
	if (a == nullptr || b == nullptr || a->moveDef == nullptr || b->moveDef == nullptr || !(a->moveDef->isSubmarine || b->moveDef->isSubmarine))
		return false;
	return OtherPart(*static_cast<const CUnit*>(a), *static_cast<const CUnit*>(b));   // a solid object with a move def is a unit
}

bool CSupComGroundMoveType::DeckGunShut(float openFrames) const
{
	return submarine && diveDepth > 0.0f && KT1::Core::SubDive::DeckGunShut(subOrdered, diveFromSub, gs->frameNum - depthStartFrame, depthFrames, openFrames);
}

float CSupComGroundMoveType::SubSpeedFactor() const
{
	return KT1::Core::Move::SubSpeedFactor(BelowSurface(), subSpeedMult);
}

void CSupComGroundMoveType::StartDive(bool submerge)
{
	const float from = CurrentDepth();
	liftDepth = -1.0f;
	const float to = submerge? diveDepth: 0.0f;

	// the layer a transition reports is the one it left from; a reversal part-way keeps it (03-071/081)
	if (!IsDiving())
		diveFromSub = (diveDepth > 0.0f && depthTo >= diveDepth);

	subOrdered = submerge;
	depthFrom = from;
	depthTo = to;
	depthStartFrame = gs->frameNum;

	// a reversal part-way takes the matching part of the full time
	depthFrames = (diveDepth > 0.0f)? std::min(diveFrames, diveFrames * math::fabs(to - from) / diveDepth): 0.0f;
	partFrom = KT1::Core::SubDive::PartFrame(depthStartFrame, depthFrames);
}

bool CSupComGroundMoveType::ParityReverse() const
{
	return (ParityReverseOn() && reverseAngle <= 0.0f);
}

bool CSupComGroundMoveType::CanBackUp() const
{
	// PARITY: faf-re CAiPathSpline.cpp:1339 asks only for a reverse speed: a hover unit with a facing rate backs up as well
	return (!HeadingLocked() && !backShut && owner->unitDef->rSpeed > 0.0f && maxReverseSpeed > 0.0f);
}

float CSupComGroundMoveType::GoalAlign(float& d) const
{
	const float3 toGoal = (SteerGoal() - owner->pos) * XZVector;
	d = toGoal.Length2D();
	if (d <= 1e-3f)
		return 1.0f;

	// The original measures to the point its path makes for (CAiPathNavigator.cpp:1496), not to the goal behind a wall: beyond the
	// back-up distance, or where the way leaves the straight line to the goal, the way itself counts. The path direction is
	// the body's except for a unit with a facing rate.
	float3 way = toGoal / d;
	const float3 wp = waypointDir * XZVector;
	if (wp.SqLength2D() > 1e-6f) {
		const float3 wpDir = wp / wp.Length2D();
		if (d >= backUpDist || wpDir.dot(way) < 0.5f)
			way = wpDir;
	}
	return way.dot(MotionDir());
}

bool CSupComGroundMoveType::ReverseMayStart() const
{
	// already backing (a reverse or a three-point turn under way) or slow enough. PARITY:03-111 the radius clause (any speed when
	// the turn radius lifts the rate above the def's) is gone: it held for every baked tank, so full-speed units braked to reverse
	// MO5: the two numbers as the blueprint gives them, map units against degrees a second (TurnsWide), hold for the two naval giants only
	return KT1::Core::Move::ReverseMayStart(scDir < 0, math::fabs(scSpeed), maxSpeed, turnsWide);
}

bool CSupComGroundMoveType::NoRoomAhead() const
{
	// the footprint's length plus the braking distance ahead along the front
	const float probe = std::max(footprintX, footprintZ) + StoppingDistance(scSpeed);
	if (FootprintBlocked(owner->pos + flatFrontDir * probe) && !FootprintBlocked(owner->pos))
		return true;
	if (!turnsWide)
		return false;
	// PARITY: faf-re CAiPathSpline.cpp:1614: for a wide turner a standing unit there is no room either
	QuadFieldQuery q;
	q.threadOwner = ThreadPool::GetThreadNum();
	quadField.GetUnitsExact(q, owner->pos + flatFrontDir * probe, 0.5f * std::min(footprintX, footprintZ), false);
	return std::any_of(q.units->begin(), q.units->end(), [this](const CUnit* u) {
		return u != owner && !u->IsFlying() && CMoveMath::SupComStandingUnit(u, owner);
	});
}

bool CSupComGroundMoveType::NoRoomBehind() const
{
	const float probe = std::max(footprintX, footprintZ) + StoppingDistance(scSpeed);
	return (FootprintBlocked(owner->pos - flatFrontDir * probe) && !FootprintBlocked(owner->pos));
}

void CSupComGroundMoveType::UpdateBackShut()
{
	if (!ParityReverse())
		return;
	// PARITY: faf-re CAiPathSpline.cpp:1580-1599: backing ends where the unit does not fit behind, and it goes on forwards
	if (backTurn && NoRoomBehind() && !NoRoomAhead()) {
		backShut = true;
		backTurn = false;
	} else if (backShut) {
		float d = 0.0f;
		backShut = (GoalAlign(d) < 0.0f && !NoRoomAhead());
	}
}

bool CSupComGroundMoveType::WantReverseTurnGo(const float3& wpDir, const float3& ffDir) const
{
	if (ParityReverse())
		return WantReverse(wpDir, ffDir);
	if (reverseAngle > 0.0f && reverseDist > 0.0f)
		return WantReverse(wpDir, ffDir);
	// a reverse distance set: reverse exactly when the goal is behind (more than 90 degrees off the facing) and within it
	if (!TurnGoOn() || reverseDist <= 0.0f)
		return WantReverse(wpDir, ffDir);
	if (owner->unitDef->rSpeed <= 0.0f || maxReverseSpeed <= 0.0f)
		return false;

	const float3 toGoal = (SteerGoal() - owner->pos) * XZVector;
	const float d = toGoal.Length2D();

	if (d <= 1e-3f || d > reverseDist)
		return false;

	return ((toGoal / d).dot(ffDir) < 0.0f);
}

bool CSupComGroundMoveType::WantReverse(const float3& wpDir, const float3& ffDir) const
{
	// MOV-005 R5: with supcom_reverse_angle the reverse choice (which also sets the heading: rear or front towards the way) is
	// measured to the goal, not to the current waypoint (the engine's maxReverseDist reads the waypoint, always near)
	if (ParityReverse()) {
		// MOV-PAR M-4: back straight to a goal well behind (over 120 degrees off the front) within the back-up distance
		if (!CanBackUp() || backTurn)
			return false;
		float d = 0.0f;
		const float align = GoalAlign(d);
		return KT1::Core::Move::SelectReverse(d, align, backUpDist, ReverseMayStart(), backTurn) == KT1::Core::Move::ReverseChoice::Straight;
	}
	if (reverseAngle <= 0.0f || reverseDist <= 0.0f)
		return CGroundMoveType::WantReverse(wpDir, ffDir);
	if (owner->unitDef->rSpeed <= 0.0f || maxReverseSpeed <= 0.0f)
		return false;

	const float3 toGoal = (SteerGoal() - owner->pos) * XZVector;
	const float d = toGoal.Length2D();

	if (d <= 1e-3f || d > reverseDist)
		return false;

	return ((toGoal / d).dot(ffDir) <= -math::cos((180.0f - reverseAngle) * math::DEG_TO_RAD) + 1e-6f);
}

bool CSupComGroundMoveType::WantBackTurn() const
{
	// MOV-PAR M-4: swing the front around while backing to a nearby goal or clearing a blocked turn.
	if (ParityReverse()) {
		if (!CanBackUp())
			return false;
		float d = 0.0f;
		const float align = GoalAlign(d);
		using KT1::Core::Move::ReverseChoice;
		const auto choice = KT1::Core::Move::SelectReverse(d, align, backUpDist, ReverseMayStart(), backTurn);
		return choice == ReverseChoice::Swing || (choice == ReverseChoice::CheckClearance && NoRoomAhead());
	}
	// MOV-005 R5, second branch: the goal behind (more than a right angle off the heading) but not a reverse goal
	if (reverseAngle <= 0.0f || reverseDist <= 0.0f || HeadingLocked())
		return false;
	if (owner->unitDef->rSpeed <= 0.0f || maxReverseSpeed <= 0.0f)
		return false;

	const float3 toGoal = (SteerGoal() - owner->pos) * XZVector;
	const float d = toGoal.Length2D();

	return (d > 1e-3f && (toGoal / d).dot(flatFrontDir) < 0.0f);
}

bool CSupComGroundMoveType::HoldForTurn(int dir) const
{
	if (!TurnGoOn() || turnGoCos > 1.0f || HeadingLocked())
		return false;

	float3 w = waypointDir * XZVector;

	if (w.SqLength2D() <= 1e-6f)
		return false;

	w.SafeNormalize2D();
	return ((flatFrontDir * float(dir)).dot(w) < turnGoCos);
}

bool CSupComGroundMoveType::HeadingLocked() const
{
	return (headingFree && owner->moveDef != nullptr && owner->moveDef->speedModClass == MoveDef::Hover);
}

float3 CSupComGroundMoveType::MotionDir() const
{
	// MOV-PAR M-11: a unit with a facing rate moves along its path direction, not its body's
	// recheck 03-100 #3: heading-free too, along the turn-limited path direction (was the raw way, never turn-limited)
	if (facingRate > 0.0f || HeadingLocked())
		return GetVectorFromHeading(short(travelHeading));

	return flatFrontDir;
}

bool CSupComGroundMoveType::SetHeadingFree(bool on)
{
	static const unsigned int HEADING_FREE_HASH = spring::LiteHash("supcomHeadingFree", sizeof("supcomHeadingFree") - 1, 0);
	return SetMemberValue(HEADING_FREE_HASH, &on);
}

void CSupComGroundMoveType::AddRecoil(float x, float y, float z)
{
	// synced callers only (03-068): the wobble enters the synced orientation in AdjustCornersToWaterLine (and, for surface ships, AdjustPosToWaterLine: 03-089)
	KT1::Core::Recoil::Add(recoilTilt, x, y, z, owner->frontdir.x, owner->frontdir.y, owner->frontdir.z, KT1::Core::Recoil::BLEND);
}

bool CSupComGroundMoveType::SetMemberValue(unsigned int memberHash, void* memberValue)
{
	static const unsigned int SUBMERGED_HASH = spring::LiteHash("submerged", sizeof("submerged") - 1, 0);
	static const unsigned int HEADING_FREE_HASH = spring::LiteHash("supcomHeadingFree", sizeof("supcomHeadingFree") - 1, 0);
	static const unsigned int ROUTE_SCRIPT_HASH = spring::LiteHash("supcomRouteScript", sizeof("supcomRouteScript") - 1, 0);
	static const unsigned int STAY_IN_WATER_HASH = spring::LiteHash("supcomStayInWater", sizeof("supcomStayInWater") - 1, 0);

	// SupComRouteFollow test hook (Spring.MoveCtrl.SetGroundMoveTypeData(u, "supcomRouteScript", k)): appends one scripted result
	// for the unit's next route search (0 empty, k > 0 a route of k points that reaches the goal, -k k points that do not reach the
	// old route); -999 clears the script. Tests only; the game never sets it.
	if (memberHash == ROUTE_SCRIPT_HASH) {
		const float v = *(reinterpret_cast<float*>(memberValue));
		if (v <= -999.0f) {
			rfScript.clear();
			rfScriptPos = 0;
		} else {
			rfScript.push_back(int(v));
		}
		return true;
	}

	if (memberHash == HEADING_FREE_HASH) {
		if (owner->moveDef == nullptr || owner->moveDef->speedModClass != MoveDef::Hover)
			return false;

		headingFree = *(reinterpret_cast<bool*>(memberValue));
		return true;
	}

	if (memberHash == SUBMERGED_HASH) {
		if (!submarine)
			return false;

		const bool submerge = *(reinterpret_cast<bool*>(memberValue));

		// a dive order is ignored while the depth is still changing (03-084)
		if (IsDiving())
			return true;

		if (submerge != subOrdered)
			StartDive(submerge);

		return true;
	}

	if (memberHash == STAY_IN_WATER_HASH) {
		if (!stayInWaterCapable)
			return false;

		const bool stay = *(reinterpret_cast<bool*>(memberValue));

		if (stay == stayInWater)
			return true;

		if (stay && !KT1::Core::Move::LayerTransition::CanLockToWater(
				CGround::GetHeightReal(owner->pos.x, owner->pos.z), layerChangeOffset, waterMoveDef->depth))
			return false;

		stayInWater = stay;
		{
			// the unit is as large as its move def (CGroundMoveType's constructor): off the blocking map in the old size, back in the new
			const bool blocked = owner->IsBlocking();
			owner->UnBlock();
			owner->moveDef = (stay? waterMoveDef: amphibMoveDef);
			owner->xsize = owner->moveDef->xsize;
			owner->zsize = owner->moveDef->zsize;
			ownerRadius = owner->moveDef->CalcFootPrintMinExteriorRadius();
			if (blocked)
				owner->Block();
		}

		// the old path was made with the other move def: drop it and let the move repath under the new one
		if (pathID != 0) {
			pathManager->DeletePath(pathID, true);
			pathID = 0;
		}
		// a pending path requested under the old def would be adopted as-is: drop it too (as StopEngine does)
		if (nextPathId != 0) {
			pathManager->DeletePath(nextPathId, true);
			nextPathId = 0;
		}
		RouteReset();
		directCheckFrame = -1;
		directClear = false;
		smoothFrame = -1;
		smoothPathID = 0;
		smoothPts.clear();
		gqFrame = gqKey = gqDoneKey = -1;
		gqAhead = gqHeld = false;
		return true;
	}

	return CGroundMoveType::SetMemberValue(memberHash, memberValue);
}

// KT1 N1 (parity: the original's FireTargetLayerCaps judge the target's layer now): a submarine carries the surface category on the
// Water layer and the underwater one on the Sub layer, so weapon target categories follow its layer. Deterministic: the layer is synced.
void CSupComGroundMoveType::SyncSubCategory()
{
	if (!submarine)
		return;
	if (!subCatInit) {
		// surfacenh (surface, not hovering) is the one torpedoes ask for: a surfaced submarine carries both, as a ship does
		subCatSurface = CCategoryHandler::Instance()->GetCategories("surface surfacenh");
		subCatUnder = CCategoryHandler::Instance()->GetCategory("underwater");
		subCatInit = true;
	}
	const bool under = std::string_view(GetLayerName()) == "sub";
	owner->category = KT1::Core::SubDive::SubLayerCategory(owner->category, subCatSurface, subCatUnder, under);
}

const char* CSupComGroundMoveType::GetLayerName() const
{
	// a dive or surfacing keeps the layer it started in until it ends (Sub only at full depth)
	if (submarine) {
		if (IsDiving())
			return (diveFromSub? "sub": "water");

		return ((subOrdered && diveDepth > 0.0f && depthTo >= diveDepth)? "sub": "water");
	}

	const MoveDef* md = owner->moveDef;

	if (md->speedModClass == MoveDef::Ship)
		return "water";

	if (md->speedModClass == MoveDef::Hover) {
		const float terrain = CGround::GetHeightReal(owner->pos.x, owner->pos.z);
		return KT1::Core::Move::LayerTransition::Wet(terrain, layerChangeOffset)? "water": "land";
	}

	return (OnSeabed()? "seabed": "land");
}

bool CSupComGroundMoveType::OnSeabed() const
{
	return KT1::Core::Move::SeabedAtHeight(CGround::GetHeightReal(owner->pos.x, owner->pos.z), seabedSwitchDepth); // KT1 hook: Q-WATERPACK
}

// immobile or stunned: a hover unit so held takes no move step of its own (HoverLean.h HoldFrame, LayerTransition.h ShowsBlend)
static bool KT1HeldStill(const CUnit* u) { return u->kt1MotionLock || u->IsStunned(); }

bool CSupComGroundMoveType::LayerTransitionActive() const
{
	return (layerTransFrames > 0 && layerTransStart >= 0 && KT1::Core::Move::LayerTransition::Share(gs->frameNum - layerTransStart, layerTransFrames) < 1.0f);
}

void CSupComGroundMoveType::AdjustPosToWaterLine()
{
	// 03-070, 03-075: a def with a transition time blends its height and up vector from the last layer's snap to the
	// new one's over that time when the layer flips (the drive is held meanwhile, Update); without one the snap is as before
	if (layerTransFrames <= 0 || submarine || owner->IsFalling() || owner->IsFlying()) {
		SnapToLayer();
		return;
	}
	namespace LT = KT1::Core::Move::LayerTransition;
	const float fromY = owner->pos.y;
	const float3 fromUp = owner->updir;
	const int wet = LT::Wet(CGround::GetHeightReal(owner->pos.x, owner->pos.z), layerChangeOffset)? 1: 0;
	if (layerTransWet < 0) {
		layerTransWet = wet;
		SnapToLayer();
		return;
	}
	if (wet != layerTransWet) {
		layerTransWet = wet;
		layerTransStart = gs->frameNum;
		layerTransFromY = fromY;
		layerTransFromUp = fromUp;
		// PARITY (faf-re unit/CUnitMotion.cpp:2624-2661): entering the water steps the recoil spring once, leaving it does not;
		// from here to the end of the transition nothing steps it (SnapToLayer)
		if (wet != 0)
			KT1::Core::Recoil::EnterWater(recoilTilt);
	}
	SnapToLayer();
	if (layerTransStart < 0)
		return;
	const float share = LT::Share(gs->frameNum - layerTransStart, layerTransFrames);
	if (share >= 1.0f) {
		layerTransStart = -1;
		return;
	}
	const bool hover = (owner->moveDef->speedModClass == MoveDef::Hover && hoverHeight > 0.0f);
	if (!LT::ShowsBlend(hover, KT1HeldStill(owner)))
		return;
	const float y = LT::Blend(layerTransFromY, owner->pos.y, share);
	const float3 up = (layerTransFromUp + (owner->updir - layerTransFromUp) * share).SafeNormalize();
	owner->Move(UpVector * (y - owner->pos.y), true);
	owner->UpdateDirVectors(up);
	owner->UpdateMidAndAimPos();
}

void CSupComGroundMoveType::SnapToLayer()
{
	RECOIL_DETAILED_TRACY_ZONE;

	if (owner->IsFalling())
		return;
	if (owner->IsFlying())
		return;

	onTerrain = false; // set again below by the snap to the land's corners
	onDeck = -1;

	if (submarine) {
		// the water surface is at height 0; in shallow water the dive holds floorClearance above the floor (MOV-011 R7).
		// A giant's hull that follows the floor is its script's (UnitScript HullFrame): the unit stays (row MO6).
		const float floor = CGround::GetHeightReal(owner->pos.x, owner->pos.z);
		// PARITY: CUnitMotion HandleDivingAndSurfacing commits the dive once the floor-limited depth is reached; a
		// dive over a shallow floor ends there and counts as dived, holding that depth (03-071/081/084)
		if (subOrdered && IsDiving() && KT1::Core::SubDive::FloorEndsDive(true, CurrentDepth(), depthTo, floor, floorClearance)) {
			liftDepth = KT1::Core::SubDive::AvailableDepth(floor, floorClearance);
			depthFrames = 0.0f;
			partFrom = KT1::Core::SubDive::PartFrameFloor(gs->frameNum);
		}
		const float height = KT1::Core::SubDive::TargetHeight(floor, -CurrentDepth(), floorClearance, 0.0f);
		if (subOrdered && !IsDiving() && height > -CurrentDepth())
			liftDepth = std::max(0.0f, -height);
		owner->Move(UpVector * (height - owner->pos.y), true);
		return;
	}

	const bool hover = (owner->moveDef->speedModClass == MoveDef::Hover && hoverHeight > 0.0f);

	// DS-000063: a hover-height-0 floater (amphibious) on land takes the corner snap below, not the ship path
	if (KT1::Core::Move::LayerTransition::UsesShipSnap(owner->FloatOnWater(), owner->moveDef->speedModClass == MoveDef::Hover, hoverHeight, CGround::GetHeightReal(owner->pos.x, owner->pos.z), layerChangeOffset)) {
		// a ship's ride height comes from the base step (moveDef waterline; Y only). After it, a surface ship
		// (non-submarine: submarines returned above) steps the recoil wobble once and hangs it on the hull up
		// normal here, as the water snap's roll did (03-089), so a stopped hull keeps settling. A zero tilt
		// keeps the existing path bitwise. UpdateDirVectors rebuilds frontdir/rightdir from heading, so the
		// heading (and the front direction's course) survive the roll; only the up vector leans.
		CGroundMoveType::AdjustPosToWaterLine();
		// 03-075: an amphibious hull with a lowered shoreline walks through the shallows until the
		// same threshold used by its layer, speed and timed height blend. Ordinary hovercraft stay above it.
		if (layerChangeOffset < 0.0f && owner->moveDef->speedModClass == MoveDef::Hover) {
			const float terrain = CGround::GetHeightReal(owner->pos.x, owner->pos.z);
			const float height = KT1::Core::Move::LayerTransition::FloatingHeight(terrain, layerChangeOffset, owner->pos.y);
			if (height != owner->pos.y)
				owner->Move(UpVector * (height - owner->pos.y), true);
		}
		if (!submarine) {
			KT1::Core::Recoil::StepFrame(recoilTilt, gs->frameNum, layerTransStart < 0);
			const KT1::Core::Recoil::Tilt shown = KT1::Core::Recoil::ShownTilt(recoilTilt, gs->frameNum);
			if (shown.rx != 0.0f || shown.rz != 0.0f) {
				float up[3];
				KT1::Core::Recoil::UpNormal(shown, up);
				owner->UpdateDirVectors(float3{up[0], up[1], up[2]});
				owner->UpdateMidAndAimPos();
			}
		}
		return;
	}

	if (footprintX <= 0.0f || footprintZ <= 0.0f) {
		CGroundMoveType::AdjustPosToWaterLine();
		return;
	}

	// Exact reuse (SupComExactVerify.h; perf 2026-12-07): the footprint step below is a function of the words SnapWaterLine
	// takes (position, direction vectors, mid and aim points and their offsets, contact lift, heading, footprint, sink and hover
	// settings) and of the synced heights under the footprint. While the words are bitwise the same and no height under the
	// footprint changed since (SupComHeightStamp), the step again gives what it gave, so it is not taken. Kept are the steps
	// that changed the direction vectors at most (WaterLineReuse.h); those are written again. Not on the unit's creation frame (Move copies the transform then). The record is a
	// cache, not saved and free to differ between clients: a unit without one takes the step. supcomexactverify = 1 takes
	// the step where it would be skipped and checks that it gives the same.
	if (!WaterLineMemoOn() || gs->frameNum == owner->creationFrame) {
		AdjustCornersToWaterLine(hover);
		return;
	}
	if (owner->id < 0) {
		AdjustCornersToWaterLine(hover);
		return;
	}
	// raised platforms (03-056): a deck under the footprint is refound on every snap, never memoised
	if (CMoveMath::SupComRaisedPlatformAt(owner, owner->pos, HalfSize() * 2.02f + SQUARE_SIZE * 1.02f) != nullptr) {
		AdjustCornersToWaterLine(hover);
		return;
	}
	if (owner->id >= (int)waterLineMemos.size())
		waterLineMemos.resize(owner->id + 1);
	WaterLineMemo& wlMemo = waterLineMemos[owner->id];
	// march cost: a unit under way matches no record, so none is looked up or made until it stands
	if ((CrowdFast() & 32) != 0 && (wlMemo.x != owner->pos.x || wlMemo.z != owner->pos.z)) {
		wlMemo.x = owner->pos.x;
		wlMemo.z = owner->pos.z;
		wlMemo.valid = false;
		AdjustCornersToWaterLine(hover, nullptr, false);
		return;
	}
	WaterLineWords pre;
	SnapWaterLine(pre, hover);
	const float reach = 0.5f * std::sqrt(footprintX * footprintX + footprintZ * footprintZ);   // the corners' distance
	const float3& p0 = owner->pos;
	// 03-064: a wobble re-roll tick must take the step even at a fixed point, where every word is unchanged: the
	// memo key has no tick phase, so without this the target would never re-roll while the unit stays put
	namespace Reuse = KT1::Core::Move::WaterLineReuse;
	const bool hit = wlMemo.valid && wlMemo.match == SupComMatch::Number() && pre == wlMemo.words
		&& SupComHeightStamp::Latest(p0.x - reach, p0.z - reach, p0.x + reach, p0.z + reach) <= wlMemo.stamp
		&& !(hover && hoverLeanWobbleFactor != 0.0f && KT1::Core::Move::HoverLean::RerollDue(gs->frameNum));
	if (hit && !SupComExactVerify::On()) {
		float3 dirs[3];
		static_assert(sizeof(dirs) == sizeof(wlMemo.dirs));
		std::memcpy(dirs, wlMemo.dirs.data(), sizeof(dirs));
		owner->SetDirs(dirs[0], dirs[1], dirs[2]);
		onTerrain = !hover;
		return;
	}
	const std::uint64_t stamp = SupComHeightStamp::Now();
	AdjustCornersToWaterLine(hover, nullptr, false);
	WaterLineWords post;
	SnapWaterLine(post, hover);
	const bool same = Reuse::OnlyDirsChanged(pre, post);
	if (hit) {
		SupComExactVerify::Check(SupComExactVerify::WATERLINE, same && Reuse::DirsOf(post) == wlMemo.dirs, owner->id);
		return;
	}
	// tilt and lean step once a tick of the original: unless all is at rest, only a tick that changed nothing shows a fixed point
	wlMemo.valid = same && (KT1::Core::Recoil::TickDue(gs->frameNum) || (!hover && KT1::Core::Recoil::AtRest(recoilTilt)));
	if (wlMemo.valid) {
		wlMemo.words = pre;
		wlMemo.dirs = Reuse::DirsOf(post);
		wlMemo.stamp = stamp;
		wlMemo.match = SupComMatch::Number();
	}
}

void CSupComGroundMoveType::SnapWaterLine(WaterLineWords& w, bool hover) const
{
	size_t i = 0;
	const auto F = [&](float v) { std::uint32_t b; std::memcpy(&b, &v, sizeof(b)); w[i++] = b; };
	const auto V = [&](const float3& v) { F(v.x); F(v.y); F(v.z); };
	V(owner->pos); V(owner->midPos); V(owner->aimPos);
	V(owner->frontdir); V(owner->rightdir); V(owner->updir);
	V(owner->relMidPos); V(owner->relAimPos);
	F(contactLift); F(footprintX); F(footprintZ); F(uprightSink); F(hoverHeight);
	F(recoilTilt.rx); F(recoilTilt.rz); F(recoilTilt.vx); F(recoilTilt.vz); F(recoilTilt.fromX); F(recoilTilt.fromZ);   // 03-068: the wobble is an input of the step
	F(hoverLean.wobOffX); F(hoverLean.wobOffZ);   // 03-064: the wobble is an input of the step
	F(hoverLean.wobVelX); F(hoverLean.wobVelZ); F(hoverLean.wobTgtX); F(hoverLean.wobTgtZ);
	F(hoverLean.prevVelX); F(hoverLean.prevVelZ);
	F(owner->speed.x); F(owner->speed.z);   // 03-064: the lean tick's dv is against the current speed
	w[i++] = hoverLean.rng;
	w[i++] = std::uint32_t(std::uint16_t(static_cast<short>(owner->heading)));
	w[i++] = (owner->upright ? 1u : 0u) | (sinkLower ? 2u : 0u) | (hover ? 4u : 0u) | (hover && KT1HeldStill(owner) ? 8u : 0u);   // held: lean and wobble do not step
}

// The script mover owns x/z and heading during the drive. Use the disconnected
// ground mover for the same footprint and contact normal as a player rally.
void CSupComGroundMoveType::SnapToFactoryDeck(const CUnit* factory)
{
	contactLift = 0.0f;
	onTerrain = false;
	onDeck = -1;
	if (factory == nullptr || footprintX <= 0.0f || footprintZ <= 0.0f)
		return;
	const bool hover = (owner->moveDef->speedModClass == MoveDef::Hover && hoverHeight > 0.0f);
	AdjustCornersToWaterLine(hover, factory);
}

static bool facesWanted = false;     // kt1hashonce 16 in this step
static bool looksHold = false;       // and its notes hold, but for those near oddTurns
// kt1hashonce 4: how the turns went since the last line of the log: own steps given and asked for; looks given; why not: no note, notes over,
// one near ended its turn otherwise, itself did, a guess was wrong
static std::array<int, 8> aheadTold{};
static bool stepsMade = false;       // kt1hashonce 8 in this step: a note is of this step only
static bool standsFast = false;   // a ground mover that others may not push away
static bool stepLoop = false;        // inside the serial ground loop
static uint32_t stepOutside = 0;     // crowdOutside at its start

// kt1crowdfast 2048: the ground under each unit's footprint and the way it tilts the unit, read on all threads before the serial ground
// loop, for the place its step takes it to. The water line step takes them only where it finds the unit at that very place, with that
// heading and footprint, and no height changed since: then they are what it would read itself. By unit id; not saved
namespace {
	struct WaterAhead {
		int step = 0;
		float x = 0.0f, z = 0.0f, footprintX = 0.0f, footprintZ = 0.0f;
		short heading = 0;
		float centre = 0.0f, corner[4] = {};
		float3 up, front, right;   // of the plain tilt; up 0: none worked out
	};
	std::vector<WaterAhead> waterAhead;
	int waterAheadStep = 0;
	std::uint64_t waterAheadStamp = 0;
	constexpr int WATER_AHEAD = 2048;

	bool SameBits(const float3& a, const float3& b) { return std::memcmp(&a, &b, sizeof(float3)) == 0; }

	// front right, front left, rear right, rear left
	std::array<float3, 4> FootCorners(const float3& pos, short heading, float footprintX, float footprintZ)
	{
		const float3 fDir = GetVectorFromHeading(heading);
		const float3 rDir = float3{-fDir.z, 0.0f, fDir.x};
		const float3 fOff = fDir * (footprintZ * 0.5f);
		const float3 rOff = rDir * (footprintX * 0.5f);
		return {pos + fOff + rOff, pos + fOff - rOff, pos - fOff + rOff, pos - fOff - rOff};
	}
	// the normal of the plane spanned by the two diagonals, not of length 1; zero: none
	float3 CornerNormal(const std::array<float3, 4>& corners)
	{
		const float3 normal = (corners[0] - corners[3]).cross(corners[1] - corners[2]);
		return (normal.y < 0.0f)? -normal: normal;
	}
}

bool CSupComGroundMoveType::BeginWaterLineAhead()
{
	if ((CrowdFast() & WATER_AHEAD) == 0)
		return false;
	waterAheadStep++;
	waterAheadStamp = SupComHeightStamp::Now();
	if (int(waterAhead.size()) < int(unitHandler.MaxUnits()))
		waterAhead.resize(unitHandler.MaxUnits());
	return true;
}

// writes this unit's own entry and nothing else. A unit that stands is left to its water line record (SnapToLayer)
void CSupComGroundMoveType::WaterLineAhead() const
{
	if (resultantForces.SqLength() <= 0.0f || submarine || footprintX <= 0.0f || footprintZ <= 0.0f
			|| owner->GetTransporter() != nullptr || owner->IsSkidding() || owner->IsFalling() || owner->IsFlying())
		return;
	WaterAhead& w = waterAhead[owner->id];
	const float3 pos = owner->pos + resultantForces;
	w.x = pos.x;
	w.z = pos.z;
	w.footprintX = footprintX;
	w.footprintZ = footprintZ;
	w.heading = owner->heading;
	w.centre = CGround::GetHeightReal(pos.x, pos.z);
	const bool hover = (owner->moveDef->speedModClass == MoveDef::Hover && hoverHeight > 0.0f);
	std::array<float3, 4> corners = FootCorners(pos, w.heading, footprintX, footprintZ);
	for (int i = 0; i < 4; ++i) {
		w.corner[i] = CGround::GetHeightReal(corners[i].x, corners[i].z);
		corners[i].y = hover? std::max(w.corner[i], 0.0f): w.corner[i];
	}
	w.up = ZeroVector;
	if (float3 normal = CornerNormal(corners); !owner->upright && normal.SqLength() > 0.0f) {
		w.up = normal.Normalize();
		std::tie(w.front, w.right) = CSolidObject::TiltedDirs(w.heading, w.up);
	}
	w.step = waterAheadStep;
}

void CSupComGroundMoveType::AdjustCornersToWaterLine(bool hover, const CUnit* factory, bool lookForDeck)
{
	const float3& pos = owner->pos;

	// The recoil spring (03-068) does not run on the ground, nor for a hover unit (RecoilTilt.h). A hover unit's lean and wobble
	// (03-064) step once per 0.1 s tick, with the velocity change since the last tick, also while its layer changes, but not while it is held still
	if (!hover)
		KT1::Core::Recoil::StepFrame(recoilTilt, gs->frameNum, false);
	else if (KT1HeldStill(owner))
		KT1::Core::Move::HoverLean::HoldFrame(hoverLean, recoilTilt, owner->speed.x, owner->speed.z, gs->frameNum);
	else
		KT1::Core::Move::HoverLean::StepFrame(hoverLean, recoilTilt, owner->speed.x, owner->speed.z, gs->frameNum, hoverLeanSlope, hoverLeanMaxAccel, hoverLeanWobbleFactor, hoverLeanWobbleSpeed); // KT1 hook: HoverLean (03-065)

	// footprint corners: front right, front left, rear right, rear left
	std::array<float3, 4> corners = FootCorners(pos, owner->heading, footprintX, footprintZ);

	const WaterAhead* ahead = nullptr;
	if ((CrowdFast() & WATER_AHEAD) != 0 && size_t(owner->id) < waterAhead.size()) {
		const WaterAhead& w = waterAhead[owner->id];
		if (w.step == waterAheadStep && w.x == pos.x && w.z == pos.z && w.heading == owner->heading && w.footprintX == footprintX
				&& w.footprintZ == footprintZ && waterAheadStamp == SupComHeightStamp::Now())
			ahead = &w;
		if (ahead != nullptr && (CrowdFast() & 4) != 0) {
			bool same = ahead->centre == CGround::GetHeightReal(pos.x, pos.z);
			for (int i = 0; i < 4; ++i)
				same = same && ahead->corner[i] == CGround::GetHeightReal(corners[i].x, corners[i].z);
			if (ahead->up.y > 0.0f) {
				const auto [front, right] = CSolidObject::TiltedDirs(owner->heading, ahead->up);
				same = same && SameBits(front, ahead->front) && SameBits(right, ahead->right);
			}
			if (!same)
				LOG_L(L_WARNING, "[KT1Crowd] MISMATCH water line f=%d unit=%d", gs->frameNum, owner->id);
		}
	}

	// raised platforms (03-056): the nearest immobile owner with quads near the footprint, refound
	// every snap (no saved state); each corner and the centre sample that one deck only
	const KT1::FactoryDeck deck((factory != nullptr || !lookForDeck) ? factory :
		CMoveMath::SupComRaisedPlatformAt(owner, pos, HalfSize() * 2.02f + SQUARE_SIZE * 1.02f), owner);

	float hMean = 0.0f;
	const float centreGround = (ahead != nullptr)? ahead->centre: CGround::GetHeightReal(pos.x, pos.z);
	const float centreLift = deck.Lift(pos.x, pos.z);
	const float centreHeight = (hover? std::max(centreGround, 0.0f): centreGround) + centreLift;
	bool supported = centreLift > 0.0f;
	float hMin = centreHeight;
	float hMax = hMin;

	for (int i = 0; i < 4; ++i) {
		float3& c = corners[i];
		// hover units: the higher of the terrain and the water surface (height 0) under each corner
		c.y = (ahead != nullptr)? ahead->corner[i]: CGround::GetHeightReal(c.x, c.z);
		c.y = hover? std::max(c.y, 0.0f): c.y;
		const float lift = deck.Lift(c.x, c.z);
		supported |= lift > 0.0f;
		c.y += lift;
		hMean += c.y * 0.25f;
		hMin = std::min(hMin, c.y);
		hMax = std::max(hMax, c.y);
	}

	if (factory != nullptr && !supported)
		return; // the scripted pose already follows terrain beyond the ramp

	onTerrain = !hover && !(deck.platen > 0.0f && supported);
	onDeck = (onTerrain && supported)? deck.owner->id: -1;   // the feet stand on it, not on the land under it (GroundStance)
	float height = hMean;

	// playtest bug 32: on every deck, not the Hatchery's alone; the mean of the corners sank a unit into the edge between platform and ramp
	if (supported) {
		height = KT1::Core::Move::DeckSupport(centreHeight, corners[0].y, corners[1].y, corners[2].y, corners[3].y, owner->upright);
		if (hover) height += hoverHeight;
	} else if (hover) {
		height += hoverHeight;
	} else {
		height -= KT1::Core::Move::UprightSinkDrop(false, owner->upright, sinkLower, uprightSink, hMin, hMax);   // 03-076/078
	}

	// KT1 hook: fit the rigid soles to the gate before applying the normal ground contact step.
	float3 gateNormal;
	const bool onGate = deck.quads.data() == KT1::Core::MusterGate::QUADS && KT1::MusterGate::Surface(*deck.owner, pos, centreGround, height, gateNormal);
	owner->Move(UpVector * (height - pos.y), true);

	// the hover height and the footprint's height above the surface under the centre are contact, not flight: an
	// object the engine thinks is in the air gets no terrain collision response and is not avoided by other units
	contactLift = KT1::Core::Move::ContactLift(owner->pos.y, centreGround, hover);

	if (onGate) {
		onTerrain = false;   // its own fit already set the soles
		owner->UpdateDirVectors(gateNormal);
		owner->UpdateMidAndAimPos();
		return;
	}

	if (owner->upright)
		return;

	// tilt: the normal of the plane spanned by the two diagonals
	float3 normal = CornerNormal(corners);

	if (normal.SqLength() <= 0.0f)
		return;

	// hover lean and wobble (03-064, skipped for upright above): the offset is in unit up space (the original adds it to (0,1,0)),
	// so it joins the unit plane normal, not the unnormalised cross product; a zero one keeps the existing path bitwise
	float3 upDir = normal.Normalize();
	const KT1::Core::Recoil::Tilt shown = KT1::Core::Move::HoverLean::ShownOnGround(hover, hoverLean, recoilTilt, gs->frameNum);
	if (shown.rx != 0.0f || shown.rz != 0.0f)
		upDir = (upDir + float3{shown.rx, 0.0f, shown.rz}).Normalize();

	if (ahead != nullptr && SameBits(upDir, ahead->up)) {
		KT1::Core::Move::CrowdTouch(owner->id);   // as UpdateDirVectors
		owner->SetDirs(ahead->front, ahead->right, upDir);
	} else {
		owner->UpdateDirVectors(upDir);
	}
	owner->UpdateMidAndAimPos();
}


// The serial turn of a unit has two halves. TakeStep is its own step: it reads this unit, the ground, and what does not move (structures,
// the factory it leaves), and writes this unit only, so it may be worked out ahead (StepAhead.h). LookRound reads the other movers as they are
// by this unit's turn: those before it in the loop's order have had theirs, those after it have not.
bool CSupComGroundMoveType::Update()
{
	int step = 0;
	if (!StepWorkedOut(step))
		step = TakeStep();
	return (step & STEP_GOES_ON) != 0 && LookRound((step & STEP_MOVED) != 0, (step & STEP_NO_GAP) != 0);
}

// the memory a unit's own step writes: its place and speed, its directions and points, its mover and its water line record (the mover holds no
// memory elsewhere that the step changes). Not the marks of the quad field's searches, which other threads write
std::array<KT1::Core::Move::StepSpan, 4> CSupComGroundMoveType::StepSpans()
{
	const auto span = [](void* first, void* last, size_t lastSize) {
		return KT1::Core::Move::StepSpan{first, size_t(static_cast<char*>(last) - static_cast<char*>(first)) + lastSize};
	};
	static_assert(sizeof(CSupComGroundMoveType) % 4 == 0);
	return {span(&owner->pos, &owner->speed, sizeof(owner->speed)), span(&owner->frontdir, &owner->aimPos, sizeof(owner->aimPos)),
		KT1::Core::Move::StepSpan{static_cast<void*>(this), sizeof(CSupComGroundMoveType)},
		KT1::Core::Move::StepSpan{&waterLineMemos[owner->id], sizeof(waterLineMemos[0])}};   // as many as units: BeginStepsAhead
}

bool CSupComGroundMoveType::BeginStepsAhead(int units)
{
	using namespace KT1::Core::Move;
	stepsMade = false;
	// without the step's copies (kt1crowdfast 8) nobody counts the writes to other units
	if ((matchSpeed.hashOnce & HASH_STEPS) == 0 || (CrowdFast() & 8) == 0 || !hashOnce.On() || (units < LISTEN_FEW && (matchSpeed.hashOnce & HASH_CHECK) == 0) || SupComExactVerify::On() || YieldLog())
		return false;
	stepAhead.Begin(unitHandler.MaxUnits(), ThreadPool::MAX_THREADS);
	if (waterLineMemos.size() < unitHandler.MaxUnits())
		waterLineMemos.resize(unitHandler.MaxUnits());
	standsFast = false;
	stepsMade = true;
	return true;
}

// before the steps. A unit that others may not push away counts as a structure in their steps (CMoveMath::ObjectBlockType), and it moves itself:
// this ground step is taken in turns
void CSupComGroundMoveType::StandsFast()
{
	standsFast = true;
}

// any thread. The units left out take their step in their turn: it may write more than the spans, a synced value outside HashOnce, or something shared
void CSupComGroundMoveType::WorkOutStep()
{
	using namespace KT1::Core::Move;
	if (typeid(*this) != typeid(CSupComGroundMoveType) || submarine || owner->GetTransporter() != nullptr || owner->IsSkidding()
			|| owner->IsFalling() || owner->IsFlying() || owner->exitFactoryId >= 0 || owner->requestRemoveUnloadTransportId || ReturnPad(owner) >= 0
			|| gs->frameNum == owner->creationFrame || !WaypointsSynced())
		return;

	const auto spans = StepSpans();
	const bool check = (matchSpeed.hashOnce & HASH_CHECK) != 0;
	// checking: nothing else of the unit changes either
	const unsigned char* unit = reinterpret_cast<const unsigned char*>(static_cast<const CUnit*>(owner));
	std::vector<unsigned char> whole;
	if (check)
		whole.assign(unit, unit + sizeof(CUnit));

	NoteStanding();
	stepAhead.Take(owner->id, ThreadPool::GetThreadNum(), spans, hashOnce.MarkOf(owner->id, static_cast<const CSolidObject*>(owner)), [this] {
		int step = TakeStep();
		if ((step & STEP_GOES_ON) != 0 && NoGapOnWay())
			step |= STEP_NO_GAP;
		NoteStepped();
		return step;
	});
	owner->Kt1Mirror();   // it stands where it stood, for the others

	if (!check)
		return;
	const auto in = [&](size_t i, const void* first, size_t bytes) {
		const size_t from = static_cast<const unsigned char*>(first) - unit;
		return i >= from && i < from + bytes;
	};
	for (size_t i = 0; i < sizeof(CUnit); ++i) {
		if (unit[i] != whole[i] && !in(i, &owner->mtTempNum, sizeof(owner->mtTempNum))) {
			LOG_L(L_WARNING, "[KT1HashOnce] MISMATCH step outside f=%d unit=%d byte=%d of %d", gs->frameNum, owner->id, int(i), int(sizeof(CUnit)));
			break;
		}
	}
}

// in this unit's turn: its step as it was worked out, if that still holds
bool CSupComGroundMoveType::StepWorkedOut(int& step)
{
	using namespace KT1::Core::Move;
	if ((matchSpeed.hashOnce & HASH_STEPS) == 0 || !stepLoop || !stepsMade)
		return false;
	aheadTold[1]++;
	if (stepOutside != crowdOutside || !stepAhead.Holds(owner->id))
		return false;
	aheadTold[0]++;
	if ((matchSpeed.hashOnce & HASH_CHECK) != 0) {
		bool same = false;
		step = stepAhead.Check(owner->id, StepSpans(), [this] {
			const int now = TakeStep();
			return ((now & STEP_GOES_ON) != 0 && NoGapOnWay())? now | STEP_NO_GAP: now;
		}, same);
		if (!same)
			LOG_L(L_WARNING, "[KT1HashOnce] MISMATCH step f=%d unit=%d", gs->frameNum, owner->id);
		return true;
	}
	step = stepAhead.Give(owner->id);
	owner->Kt1Mirror();
	return true;
}

int CSupComGroundMoveType::TakeStep()
{
	// DESIGN: retire beyond three squares from the footprint, past the
	// ordinary ramp target and first turn. Never extend exitFactoryId.
	if (const int rearFactory = ReturnPad(owner); rearFactory >= 0) {
		const CUnit* f = unitHandler.GetUnit(rearFactory);
		if (progressState != Active || owner->GetTransporter() != nullptr || !ValidReturnPad(f, owner) ||
		    math::fabs(owner->pos.x - f->pos.x) > (f->xsize * 0.5f + 3.0f) * SQUARE_SIZE ||
		    math::fabs(owner->pos.z - f->pos.z) > (f->zsize * 0.5f + 3.0f) * SQUARE_SIZE)
			SetReturnPad(owner, -1);
	}
	// diagnosis (PTH-004-E): with the footprint on impassable squares, where the unit was moved: between updates (the
	// collision pass) or in this update
	SyncSubCategory();
	const float3 updStart = owner->pos;
	if (YieldLog() && FootprintBlocked(owner->pos) && updStart.SqDistance2D(dbgEndPos) > 1e-4f)
		LOG("[SupComYield] f=%d unit %d on impassable squares: moved between updates (%.2f, %.2f) to (%.1f, %.1f)", gs->frameNum, owner->id, updStart.x - dbgEndPos.x, updStart.z - dbgEndPos.z, updStart.x, updStart.z);

	// pathing fix (game PATHING-ROOT-CAUSE causes 3, 4): this frame's collision push (resultantForces, computed after the step was
	// applied) is limited so the step and the push together stay within the original's multiple of top speed (SupComPushCap)
	TakeOverlapPush();   // KT1 hook: M21P
	const float3 originalPush = resultantForces;
	SupComPushCap::Clamp(resultantForces, owner->speed, maxSpeed);
	ClipPlayableStep(owner, resultantForces);
	// A shortened corner push can land on a wall even if its original endpoint was clear.
	if (resultantForces.x != originalPush.x || resultantForces.z != originalPush.z)
		ClipCollisionForce(resultantForces);
	// pathing fix 4 (MOV-021 v1 R2 extended to idle units; the stock static push of HandleStaticObjectCollision): a unit with no
	// active move is not pushed where its footprint covers another immobile obstacle or impassable ground it is not on now (an idle
	// tank overlapping a factory edge was pushed onto the power plant beside it); SupComIdleNoPushIn, default on
	if (IdleNoPushInOn() && progressState != Active && resultantForces.SqLength2D() > 0.0f) {
		const float3 to = owner->pos + resultantForces;
		if (EntersNewObstacle(owner, owner->pos, to) || (FootprintBlocked(to) && !FootprintBlocked(owner->pos))) {
			resultantForces = ZeroVector;
			owner->SetVelocityAndSpeed(ZeroVector);
		}
	}
	scPushLen = std::sqrt(resultantForces.x * resultantForces.x + resultantForces.z * resultantForces.z);
	// pathing fix 5 (L11400-L11402: MOV-007-D, PTH-002-J, PTH-004-B/D pass only with the pushed state off): MOV-021 R4's pushed state is
	// a unit shoved by moving units; contact with a unit that stands (an idle unit holding against the push, a jammed neighbour) is
	// not, and it held the unit in the pushed state at every frame of the contact, so it never restarted. Only the push from moving
	// collidees counts (switch SupComPushFromMovers, default 1)
	if (PushFromMoversOn())
		scPushLen = std::min(scPushLen, supcomPushFromMovers.Length2D());

	// 03-070, 03-075: the drive is held while a timed layer transition runs; only the blend steps
	if (LayerTransitionActive() && owner->GetTransporter() == nullptr) {
		owner->SetVelocityAndSpeed(ZeroVector);
		AdjustPosToWaterLine();
		return 0;
	}

	bool moved;
	{
		KT1::StepCosts::Slice timer(KT1::StepCosts::GBase, KT1::StepCosts::Sample(gs->frameNum, owner->id));
		moved = CGroundMoveType::Update();
	}
	if (YieldLog() && FootprintBlocked(owner->pos) && owner->pos.SqDistance2D(updStart) > 1e-4f)
		LOG("[SupComYield] f=%d unit %d on impassable squares: moved in its update (%.2f, %.2f) to (%.1f, %.1f) brk %d ho %d blk %d", gs->frameNum, owner->id, owner->pos.x - updStart.x, owner->pos.z - updStart.z, owner->pos.x, owner->pos.z, int(scBraking), scHandoverFrames, scBlockedFrames);
	dbgEndPos = owner->pos;
	return STEP_GOES_ON | (moved? STEP_MOVED: 0);
}

// noGap: UpdateGapQueue's look for a gap has been made already and found none
bool CSupComGroundMoveType::LookRound(bool moved, bool noGap)
{
	// MOV-020 R1 (courses L6087, commander course 3 advance 1.1 elmos): while a unit with the waypoint dip coasts between
	// queued points, the game's inserted waypoint step is first polled at the command AI's slow update (up to 15 frames
	// later, the unit long past the advance radius); the command AI is polled every frame of the coast, as an arrival does
	// (deferred to after the move-type loop: a poll here ran Lua callins inside the loop and killed the engine when they
	// spawned units, m3 formations L6122/L6125)
	if (wpCoast && owner->commandAI != nullptr && progressState == Done)
		coastPolls.push_back(owner->id);

	// MOV-020-A (path-courses L6274-L6293): arrival is tested in the plan stage on the position the unit had before this
	// frame's move, and reported a frame later; with the game's finish check one more frame on, the waypoint step finished
	// 3.0 elmos from the point against R2's 4. A unit with the waypoint dip and a further queued point arrives on the frame
	// its move takes it inside the goal radius (after the loop, in order, like the coast poll).
	if (wpDip > 0.0f && progressState == Active && owner->commandAI != nullptr && !atGoal &&
	    owner->pos.SqDistance2D(goalPos) <= Square(goalRadius + extraRadius) && ArrivalAllowed() && HasFurtherPoint())
		arrivePolls.push_back(owner->id);

	// Keep the saved layer snapshot current. Live queries also work before this first update (03-074).
	if (seabedSwitchDepth > 0.0f) {
		SupComMoveTimers::Section st(SupComMoveTimers::GSeabed);
		const float depth = -CGround::GetHeightReal(owner->pos.x, owner->pos.z);

		onSeabed = KT1::Core::Move::NextOnSeabed(onSeabed, depth, seabedSwitchDepth); // KT1 hook: Q-WATERPACK
	}

	// a ship on dry ground is on a layer its movement cannot use: 1% of its max health per tick (03-078/083)
	if (owner->moveDef != nullptr && owner->moveDef->speedModClass == MoveDef::Ship && !submarine &&
	    CGround::GetHeightReal(owner->pos.x, owner->pos.z) > 0.0f && !owner->isDead) {
		KT1::Core::Move::stepAhead.Stale(); // KT1 hook: march cost; whatever listens may do anything
		owner->DoDamage(DamageArray(KT1::Core::Move::LayerTransition::DryShipDamage(owner->maxHealth, TICK_STEPS)), ZeroVector, nullptr, -CSolidObject::DAMAGE_EXTSOURCE_WATER, -1);
	}

	// arrived (or stopped) after making way: an ordinary idle unit again
	if (scYielding && progressState != Active) {
		scYielding = false;
		if (yieldReturning) {
			yieldReturning = false;
			yieldMover = -1;
		}
		if (YieldLog())
			LOG("[SupComYield] f=%d unit %d done making way at (%.0f, %.0f)", gs->frameNum, owner->id, owner->pos.x, owner->pos.z);
	}

	{
	SupComMoveTimers::Section st(SupComMoveTimers::GGapQueue);
	const bool sample=KT1::StepCosts::Sample(gs->frameNum,owner->id);
	{
		KT1::StepCosts::Slice timer(KT1::StepCosts::Gap,sample);
		UpdateGapQueue(noGap);
	}
	{
		KT1::StepCosts::Slice timer(KT1::StepCosts::Crossing,sample);
		UpdateCrossing();
		UpdateLane();
		if (LaneLog() && progressState == Active)
			LOG("[SupComLane] f=%d u=%d at (%.2f, %.2f) step %.3f of %.3f head %d want %d wall %d lane %d (%.1f, %.1f) dir (%.2f, %.2f) cap %.3f to %d push (%.2f, %.2f) blk %d brk %d", gs->frameNum, owner->id,
				owner->pos.x, owner->pos.z, scSpeed, wantedSpeed, owner->heading / 182, GetWantedHeading() / 182, FootprintBlocked(owner->pos), laneOn, lanePt.x, lanePt.z, laneDir.x, laneDir.z,
				crossCap, crossYieldTo, scPushBack.x, scPushBack.z, scBlockedFrames, scBraking);
		ReplanRoundStander();
		ReplanShutWay();
	}
	}
	// held behind a queue that moves (a stuck unit ahead is passed over): not idle, so the engine neither re-plans nor
	// fails the order (it failed units waiting their turn after eight seconds, PTH-002-B)
	if ((gqHeld && gqAhead) || WaitsForOpposed() || owner->kt1MotionLock) {   // nor is one that its script holds still
		numIdlingUpdates = 0;
		numIdlingSlowUpdates = 0;
		stillFrames = 0;
	}
	SupComMoveTimers::Section st(SupComMoveTimers::GYield);
	KT1::StepCosts::Slice yieldTimer(KT1::StepCosts::Yield,KT1::StepCosts::Sample(gs->frameNum,owner->id));
	CheckYield();
	if (yieldMover >= 0)
		UpdateYieldReturn();
	return moved;
}

// PTH-002 R4: a short opening for two units side by side is one to take turns at while a group comes the other way. With real tanks 23 of 400 came
// through PTH-002-B, all in and before the gap at once (KardashevMac, seeds 6 to 25). DESIGN: the original takes no turns.
// Switch SupComTwoWideTurns, default 1. Read in the serial update
static bool TwoWideOn() { static const SupComSimSwitch::Switch on{"SupComTwoWideTurns", true}; return on && GapRouteOn() && GapTurnsOn() && GapAsideOn(); }
static constexpr int TWO_WIDE = 2;

int CSupComGroundMoveType::FindGap(const float3& wp, float3& at) const
{
	// the waypoint, or the nearest point to it where the footprint fits
	at = wp;

	if (FootprintBlocked(at)) {
		bool found = false;

		for (const float3& o: NearOffsets()) {
			if (!FootprintBlocked(wp + o)) {
				at = wp + o;
				found = true;
				break;
			}
		}
		if (!found)
			return -1;
	}

	const float w = HalfSize() * 2.0f;
	const float3 axes[2] = {float3(1.0f, 0.0f, 0.0f), float3(0.0f, 0.0f, 1.0f)};

	for (int k = 0; k < 2; k++) {
		const float3& ax = axes[k];
		const float3& lat = axes[1 - k];

		// walls on both sides across the axis, open ground before and after along it
		if (!FootprintBlocked(at + lat * w) || !FootprintBlocked(at - lat * w))
			continue;
		if (FootprintBlocked(at + ax * w) || FootprintBlocked(at - ax * w))
			continue;

		// one place for one gap, wherever in it the point lay: units found it from different points and queued apart
		if (GapRouteOn()) {
			const float alongMid = KT1::Core::Move::GapMiddle(at.dot(ax), w * 2.0f, [&](float d) {
				return FootprintBlocked(at + ax * d + lat * w) && FootprintBlocked(at + ax * d - lat * w); });
			float3 mid = at + ax * (alongMid - at.dot(ax));
			const auto play = KT1::Core::Move::PlayInGap(w, [&](float d) { return !FootprintBlocked(mid + lat * d); });
			if (KT1::Core::Move::FitsTwoAbreast(play, w))
				continue;
			const float acrossMid = KT1::Core::Move::GapMiddle(at.dot(lat), play);
			mid += lat * (acrossMid - at.dot(lat));
			if (!FootprintBlocked(mid))
				at = mid;
		}
		return k;
	}

	return TwoWideOn()? FindTwoWide(at, at): -1;
}

// A short opening that two units fit in side by side, not three: its axis with TWO_WIDE, else -1. p: a place where the footprint fits, in either half
int CSupComGroundMoveType::FindTwoWide(const float3& p, float3& at) const
{
	const float w = HalfSize() * 2.0f;
	const float3 axes[2] = {float3(1.0f, 0.0f, 0.0f), float3(0.0f, 0.0f, 1.0f)};
	const float3 from = p;

	for (int k = 0; k < 2; k++) {
		const float3& ax = axes[k];
		const float3& lat = axes[1 - k];

		// one of its walls is within a unit's width of any place in it
		if (!FootprintBlocked(from + lat * w) && !FootprintBlocked(from - lat * w))
			continue;
		const auto across = KT1::Core::Move::PlayInGap(w * 2.0f, [&](float d) { return !FootprintBlocked(from + lat * d); });
		if (!KT1::Core::Move::FitsTwoOnly(across, w))
			continue;
		float3 mid = from + lat * (KT1::Core::Move::GapMiddle(from.dot(lat), across) - from.dot(lat));
		// both its ends within four widths: a longer one is a corridor, with a lane for each side (UpdateLane)
		const float most = w * 4.0f;
		const auto along = KT1::Core::Move::PlayInGap(most, [&](float d) {
			return FootprintBlocked(mid + ax * d + lat * w) && FootprintBlocked(mid + ax * d - lat * w); });
		if (along.hi + 1.0f > most || along.lo - 1.0f < -most || !FootprintBlocked(mid + lat * w) || !FootprintBlocked(mid - lat * w))
			continue;
		mid += ax * (KT1::Core::Move::GapMiddle(mid.dot(ax), along) - mid.dot(ax));
		if (FootprintBlocked(mid))
			continue;
		at = mid;
		return k | TWO_WIDE;
	}
	return -1;
}

// PTH-002 R4: whether a group comes the other way through the opening at `at` that this unit goes through along `dir`. Serial, as UpdateGapQueue
bool CSupComGroundMoveType::GroupComesThrough(const float3& at, const float3& dir) const
{
	int own = 1, others = 0;
	QuadFieldQuery q;
	q.threadOwner = ThreadPool::GetThreadNum();
	quadField.GetUnitsExact(q, at, std::max(GAPQ_REACH * 3.0f, HalfSize() * 2.0f * KT1::Core::Move::LANE_LOOK), false);
	for (const CUnit* u: *q.units) {
		if (u == owner || u->allyteam != owner->allyteam || !SupComMover(u, owner))
			continue;
		const CSupComGroundMoveType* mt = TrafficMover(u->moveType);
		if (mt == nullptr || mt->progressState != Active)
			continue;
		// one that waits its turn there may face anywhere
		const bool queued = mt->gqKey >= 0 && mt->gqPos.SqDistance2D(at) < Square(HalfSize() * 2.0f);
		const float facing = queued? mt->gqDir.dot(dir): TravelDirOf(u).dot(dir);
		const float before = (at - u->pos).dot(dir);
		if (facing > 0.7f && before > 0.0f)
			own++;
		else if (facing < -0.7f && before < HalfSize() * 2.0f && (mt->goalPos - at).dot(dir) < 0.0f)
			others++;
	}
	return KT1::Core::Move::TurnsAbreast(own, others);
}

int CSupComGroundMoveType::RememberedGap(const float3& wp, float3& at) const
{
	// what FootprintBlocked reads besides the terrain: the facing axis, the footprint, the move type, and the path bounds
	// where they apply to this unit
	const MoveDef* md = owner->moveDef;
	const auto& bounds = KT1::Core::TerrainTypes::PathBounds();
	const bool bounded = bounds.Applies(owner->pos.x, owner->pos.z, std::max(md->xsize, md->zsize) * SQUARE_SIZE);
	const std::array<float, 9> inputs = {wp.x, wp.y, wp.z, float(footprintX), float(footprintZ),
		bounded? bounds.x0: 1.0f, bounded? bounds.z0: 1.0f, bounded? bounds.x1: 0.0f, bounded? bounds.z1: 0.0f};
	const bool alongX = (math::fabs(flatFrontDir.x) > math::fabs(flatFrontDir.z));
	const unsigned int terrain = KT1::Core::Move::terrainVersion;

	for (const GapMemo& m: gapMemo) {
		if (m.terrain == terrain && m.moveDef == md && m.alongX == alongX && m.inputs == inputs) {
			at = m.at;
			return m.axis;
		}
	}

	GapMemo& m = gapMemo[gapMemoNext];
	gapMemoNext ^= 1;
	m.axis = FindGap(wp, m.at);
	m.inputs = inputs;
	m.moveDef = md;
	m.terrain = terrain;
	m.alongX = alongX;
	at = m.at;
	return m.axis;
}

// kt1crowdfast 64: FindGap finds nothing at any place within `within` of p, since the terrain closes no square it could read there.
// It tests the footprint at the place and at its width beside it. In the serial loop only: it fills the tiles
bool CSupComGroundMoveType::NoWallNear(const float3& p, float within) const
{
	static std::array<KT1::Core::Move::OpenGround, ThreadPool::MAX_THREADS> opens;   // each thread reads the ground for itself
	KT1::Core::Move::OpenGround& open = opens[ThreadPool::GetThreadNum()];
	const MoveDef* md = owner->moveDef;
	const float span = std::max(md->xsize, md->zsize) * SQUARE_SIZE;
	const auto [stepX, stepZ] = TerrainBox(md, footprintX, footprintZ);
	const float wide = within + HalfSize() * 2.0f;
	const float r = wide + std::max(stepX, stepZ) * 0.5f + SQUARE_SIZE;   // a square more, for the rounding

	const auto& bounds = KT1::Core::TerrainTypes::PathBounds();
	if (bounds.Applies(owner->pos.x, owner->pos.z, span) && !bounds.Fits(p.x, p.z, span + wide + SQUARE_SIZE))
		return false;
	if (p.x < r || p.z < r)
		return false;
	return open.Open(md->pathType, int((p.x - r) / SQUARE_SIZE), int((p.z - r) / SQUARE_SIZE), int((p.x + r) / SQUARE_SIZE), int((p.z + r) / SQUARE_SIZE),
		mapDims.mapx, mapDims.mapy, KT1::Core::Move::terrainVersion, [md](int x, int z) { return CMoveMath::GetPosSpeedMod(*md, x, z) <= 0.0f; });
}

// passing: a place on the way, another one at each look. Remembering it would only push out the waypoints' gaps
bool CSupComGroundMoveType::GapAt(const float3& wp, float3& at, float3& dir, bool passing) const
{
	const int axis = GapAxisAt(wp, at, passing);
	if (axis < 0)
		return false;

	const float3 ax = ((axis & 1) == 0)? float3(1.0f, 0.0f, 0.0f): float3(0.0f, 0.0f, 1.0f);
	dir = ax * (((at - owner->pos).dot(ax) >= 0.0f)? 1.0f: -1.0f);
	return (axis & TWO_WIDE) == 0 || GroupComesThrough(at, dir);
}

int CSupComGroundMoveType::StructGapOpen() const
{
	return int((StructGapWidth(owner) * 2.0f - 1.0f) / SQUARE_SIZE);
}

// KT1 march cost (kt1crowdfast 256): StructureGapAt finds nothing at any place as near to p as this. A gap has a structure at one side, at
// most StructGapOpen squares and one from the place asked about
bool CSupComGroundMoveType::NoStructureNear(const float3& p, float within) const
{
	if ((CrowdFast() & 256) == 0 || !KT1::field.Active())
		return false;
	const int x = int(p.x / SQUARE_SIZE), z = int(p.z / SQUARE_SIZE);
	const int r = int(within / SQUARE_SIZE) + StructGapOpen() + 3;   // two squares more, for the rounding
	return KT1::field.NoWallIn(x - r, z - r, x + r, z + r);
}

bool CSupComGroundMoveType::StructureGapAt(const float3& p, float3& at, float3& dir, float& depth) const
{
	const MoveDef* md = owner->moveDef;

	if (md == nullptr)
		return false;

	const int maxOpen = StructGapOpen();
	const int px = int(p.x / SQUARE_SIZE);
	const int pz = int(p.z / SQUARE_SIZE);

	// KT1 hook: a structure gap must have at least one immobile wall.
	// Keep the full scan for every possible match, including ignored objects.
	const bool filter = (KT1::Core::Move::matchSpeed.pathProbe & 2) != 0;
	const auto possibleWall = [&](int start, int stride, int centre, int extent) {
		return KT1::Core::Move::PossibleStructureWall(centre, extent, maxOpen, [&](int i) {
			const auto cell = groundBlockingObjectMap.GetCellUnsafeConst(start + i * stride);
			for (size_t j = 0, n = cell.size(); j < n; ++j) {
				if (cell[j]->immobile)
					return true;
			}
			return false;
		});
	};

	// 0 open, 1 terrain, 2 structure
	const auto wall = [&](int axis, int along, int across) {
		const int sx = (axis == 0)? along: across;
		const int sz = (axis == 0)? across: along;

		if (sx < 0 || sz < 0 || sx >= mapDims.mapx || sz >= mapDims.mapy)
			return 1;
		// the square itself (CMoveMath's structure test covers this move type's whole footprint round it, which closes the
		// gap it is asked about: eb8d5a27be saw no gap at all)
		const auto& cell = groundBlockingObjectMap.GetCellUnsafeConst(sz * mapDims.mapx + sx);

		for (size_t i = 0, n = cell.size(); i < n; i++) {
			if (cell[i] != owner && cell[i]->immobile && !CMoveMath::IgnoresStructure(*md, cell[i]))
				return 2;
		}
		return (CMoveMath::GetPosSpeedMod(*md, sx, sz) <= 0.0f)? 1: 0;
	};

	for (int axis = 0; axis < 2; axis++) {
		const int along = (axis == 0)? px: pz;
		const int across = (axis == 0)? pz: px;

		if (filter) {
			if (px < 0 || pz < 0 || px >= mapDims.mapx || pz >= mapDims.mapy)
				return false;
			const auto standing = [&] {
				if (KT1::field.Active() && !KT1::field.PossibleWall(px, pz, maxOpen, axis == 0)) return false; // KT1 hook: movement field
				return axis == 0 ? possibleWall(px, mapDims.mapx, pz, mapDims.mapy) : possibleWall(pz * mapDims.mapx, 1, px, mapDims.mapx);
			};
			// KT1 march cost: the cells lie far apart in memory and hold a structure on few squares; the field says on which one may stand
			const auto standingFast = [&] {
				const int ex = (axis == 0)? 0: maxOpen, ez = (axis == 0)? maxOpen: 0;
				if (KT1::field.NoWallIn(px - ex, pz - ez, px + ex, pz + ez))
					return false;
				return KT1::Core::Move::PossibleStructureWall(across, (axis == 0)? mapDims.mapy: mapDims.mapx, maxOpen, [&](int i) {
					const int x = (axis == 0)? px: i, z = (axis == 0)? i: pz;
					if (!KT1::field.MayBeWall(x, z))
						return false;
					const auto cell = groundBlockingObjectMap.GetCellUnsafeConst(z * mapDims.mapx + x);
					for (size_t j = 0, n = cell.size(); j < n; ++j) {
						if (cell[j]->immobile)
							return true;
					}
					return false;
				});
			};
			const bool fast = (CrowdFast() & 256) != 0 && KT1::field.Active();
			const bool stands = fast? standingFast(): standing();
			if (fast && (CrowdFast() & 4) != 0 && stands != standing())
				LOG_L(L_ERROR, "[KT1Crowd] MISMATCH structure f=%d unit=%d axis=%d stands=%d", gs->frameNum, owner->id, axis, int(stands));
			if (!stands)
				continue;
		}
		if (wall(axis, along, across) != 0)
			continue;

		int lo = across;
		int hi = across;

		while ((across - lo) < maxOpen && wall(axis, along, lo - 1) == 0) lo--;
		while ((hi - across) < maxOpen && wall(axis, along, hi + 1) == 0) hi++;

		const int required = (axis == 0) ? md->zsize : md->xsize;
		if (!KT1::Core::Move::SingleFileGap(hi - lo + 1, required, maxOpen))
			continue;

		const int wlo = wall(axis, along, lo - 1);
		const int whi = wall(axis, along, hi + 1);

		// walls on both sides, one at least a structure (terrain gaps are GapAt's)
		if (wlo == 0 || whi == 0 || (wlo != 2 && whi != 2))
			continue;

		// how far the passage keeps that shape, both ways
		const auto same = [&](int a) {
			if (wall(axis, a, lo - 1) == 0 || wall(axis, a, hi + 1) == 0)
				return false;
			for (int c = lo; c <= hi; c++) {
				if (wall(axis, a, c) != 0)
					return false;
			}
			return true;
		};
		int a0 = along;
		int a1 = along;

		while ((a1 - a0) < SGAP_MAX_LENGTH && same(a0 - 1)) a0--;
		while ((a1 - a0) < SGAP_MAX_LENGTH && same(a1 + 1)) a1++;

		if ((a1 - a0) >= SGAP_MAX_LENGTH)
			continue;

		const float mid = (a0 + a1 + 1) * 0.5f * SQUARE_SIZE;
		const float centre = (lo + hi + 1) * 0.5f * SQUARE_SIZE;

		at = (axis == 0)? float3(mid, p.y, centre): float3(centre, p.y, mid);
		const float3 ax = (axis == 0)? float3(1.0f, 0.0f, 0.0f): float3(0.0f, 0.0f, 1.0f);
		dir = ax * (((at - owner->pos).dot(ax) >= 0.0f)? 1.0f: -1.0f);
		depth = (a1 - a0 + 1) * 0.5f * SQUARE_SIZE;
		return true;
	}

	return false;
}

bool CSupComGroundMoveType::TakeGap(const float3& at, const float3& dir)
{
	const int key = int(at.z / SQUARE_SIZE) * mapDims.mapx + int(at.x / SQUARE_SIZE);

	if (key == gqDoneKey || (at - owner->pos).dot(dir) < HalfSize() || (goalPos - at).dot(dir) <= 0.0f)
		return false;

	gqKey = key;
	gqPos = at;
	gqDir = dir;
	gqFrame = -1;
	return true;
}

bool CSupComGroundMoveType::GapHasStander(const float3& at, const float3& dir, float depth) const
{
	// PTH-008 v5 R5: a mover does not wait at a gap between structures that an idle unit of its own side stands in: it goes
	// beside that unit where there is room, else round the row as if the gap were closed. In the queue it steered at the
	// gap's centre, pressed on the unit and stopped there (E3, since L17891), or came through late (E2, since L18623); left out of
	// the queue it steers and repaths as before the queue took structure gaps (L17535: both passed)
	if (!GapPluggedOn())
		return false;

	QuadFieldQuery q;
	q.threadOwner = ThreadPool::GetThreadNum(); // supcom: own per-thread query slot (desync 11460)
	quadField.GetUnitsExact(q, at, depth + HalfSize() * 2.0f + SQUARE_SIZE * 2.0f, false);

	for (const CUnit* u: *q.units) {
		if (u == owner || u->allyteam != owner->allyteam)
			continue;

		const CSupComGroundMoveType* mt = TrafficMover(u->moveType);

		if (mt == nullptr || mt->progressState == Active || mt->scYielding || u->GetTransporter() != nullptr || DivedPast(u, owner))
			continue;

		const float3 to = (u->pos - at) * XZVector;

		if (KT1::Core::Move::StandsInGap(to.dot(dir), to.dot(float3(dir.z, 0.0f, -dir.x)), depth, HalfSize(), mt->HalfSize()))
			return true;
	}
	return false;
}

bool CSupComGroundMoveType::WaitsAtGap() const
{
	// held behind a queue that moves, or queued between structures, where the traffic the other way also holds it up
	// without holding it in the queue (PTH-009-D)
	return (gqHeld && gqAhead) || WaitsForOpposed() || (gqKey >= 0 && gqWidth > 0.0f && gqFrame >= 0 && (gs->frameNum - gqBestFrame) < SGAP_WAIT_MAX);
}

bool CSupComGroundMoveType::WaitsForOpposed() const
{
	// no longer than at a gap between structures
	return gqOpposed && gqKey >= 0 && gqFrame >= 0 && (gs->frameNum - gqBestFrame) < SGAP_WAIT_MAX;
}

// the axis of a gap in the terrain at the waypoint, else -1; reads no unit
int CSupComGroundMoveType::GapAxisAt(const float3& wp, float3& at, bool passing) const
{
	const int fast = CrowdFast();
	const bool open = passing && (fast & 64) != 0;
	const int axis = open? (NoWallNear(wp, 0.0f)? -1: FindGap(wp, at)): (fast & 2)? RememberedGap(wp, at): FindGap(wp, at);

	if ((fast & 4) != 0 && (open || (fast & 2) != 0)) {
		float3 freshAt;
		const int fresh = FindGap(wp, freshAt);
		if (fresh != axis || (fresh >= 0 && (freshAt.x != at.x || freshAt.z != at.z)))
			LOG_L(L_ERROR, "[KT1Crowd] MISMATCH gap f=%d unit=%d axis=%d fresh=%d", gs->frameNum, owner->id, axis, fresh);
	}
	return axis;
}

// true: UpdateGapQueue would look for a new gap and find none, whoever stands about: there is none in the terrain and none between structures
// at any place it looks. Reads this unit, its path, the ground and the structures; the places are UpdateGapQueue's own, in its order
bool CSupComGroundMoveType::NoGapOnWay() const
{
	if (gqKey >= 0 || !GapQueueOn() || progressState != Active || scYielding)
		return false;
	const float3& pos = owner->pos;
	const float queueReach = GapRouteOn()? KT1::Core::Move::GapQueueReach(HalfSize() * 2.0f, SQUARE_SIZE): GAPQ_REACH;
	const float queueLook = std::max(GAPQ_REACH * 3.0f, queueReach * 1.4f);
	float3 at, dir;
	float depth = 0.0f;
	bool found = false;

	for (const float3& wp: {static_cast<float3>(currWayPoint), static_cast<float3>(nextWayPoint)}) {
		if (wp.SqDistance2D(pos) <= Square(queueLook) && GapAxisAt(wp, at, false) >= 0)
			return false;
	}
	if (GapRouteOn() && ((gs->frameNum + owner->id) % GAPQ_SCAN_EVERY) == 0 && !((CrowdFast() & 64) != 0 && NoWallNear(pos, queueLook))) {
		std::vector<float3> route;
		RouteAhead(route);
		if (SteersAhead())
			KT1::Core::Move::DrivenRoute(route, smoothTarget, [](const float3& a, const float3& b) { return a.SqDistance2D(b); });
		KT1::Core::Move::AlongRoute(int(route.size()), KT1::Core::Move::AimPoint{pos.x, pos.z},
			[&](int i) { return KT1::Core::Move::AimPoint{route[i].x, route[i].z}; }, SQUARE_SIZE, queueLook, [&](KT1::Core::Move::AimPoint p) {
				return found = GapAxisAt(float3(p.x, pos.y, p.z), at, true) >= 0;
			});
		if (found)
			return false;
	}
	if (StructGapOn() && ((gs->frameNum + owner->id) % SGAP_SCAN_EVERY) == 0 && !NoStructureNear(pos, SGAP_LOOK)) {
		for (const float3& to: {static_cast<float3>(currWayPoint), static_cast<float3>(goalPos)}) {
			float3 way = (to - pos) * XZVector;
			const float len = std::min(way.Length2D(), SGAP_LOOK);
			const float3 step = way.SafeNormalize2D();
			for (float d = SQUARE_SIZE; d <= len; d += SQUARE_SIZE) {
				if (StructureGapAt(pos + step * d, at, dir, depth))
					return false;
			}
		}
		if (pathID != 0 && !useRawMovement) {   // SupComGapPathPoints or not: a gap found here only leaves the look to the turn
			std::vector<float3> route;
			RouteAhead(route);
			KT1::Core::Move::AlongRoute(int(route.size()), KT1::Core::Move::AimPoint{pos.x, pos.z},
				[&](int i) { return KT1::Core::Move::AimPoint{route[i].x, route[i].z}; }, SQUARE_SIZE, SGAP_LOOK, [&](KT1::Core::Move::AimPoint p) {
					return found = StructureGapAt(float3(p.x, pos.y, p.z), at, dir, depth);
				});
			if (found)
				return false;
		}
	}
	return true;
}

void CSupComGroundMoveType::UpdateGapQueue(bool noGap)
{
	// runs in the serial move type update: it reads other units' queue state, written here or in the parallel phase
	// 03-023: the held queue wait (gqHeld from the speed step, gqAhead from this call's last run) snapshotted
	// before gqAhead is reset below; it beats a positive priority at the predecessor test further down
	const bool gapHeld = gqHeld || gqAhead;
	const bool wasAside = gqAside;
	const bool wasOpposed = gqOpposed;

	gqAside = false;

	gqAhead = false;
	gqPlugged = false;
	gqOpposed = false;

	if (!GapQueueOn() || progressState != Active || scYielding || owner->GetTransporter() != nullptr) {
		gqKey = -1;
		gqFrame = -1;
		gqHeld = false;
		return;
	}

	const float3& pos = owner->pos;
	const float queueReach = GapRouteOn()? KT1::Core::Move::GapQueueReach(HalfSize() * 2.0f, SQUARE_SIZE): GAPQ_REACH;
	const float queueLook = std::max(GAPQ_REACH * 3.0f, queueReach * 1.4f);

	// a new gap: the current or the next waypoint, at least half a footprint ahead with the goal beyond it, not the one
	// passed on this order
	const bool check = noGap && (KT1::Core::Move::matchSpeed.hashOnce & KT1::Core::Move::HASH_CHECK) != 0;
	if (gqKey < 0 && noGap && !check)
		return;
	if (gqKey < 0) {
		{
			KT1::StepCosts::Slice timer(KT1::StepCosts::Waypoints,KT1::StepCosts::Sample(gs->frameNum,owner->id));
			for (const float3& wp: {currWayPoint, nextWayPoint}) {
				float3 at;
				float3 dir;

				if (wp.SqDistance2D(pos) > Square(queueLook) || !GapAt(wp, at, dir))
					continue;

				if (!TakeGap(at, dir))
					continue;

				gqWidth = 0.0f;
				gqDepth = 0.0f;
				break;
			}
		}
		// steered straight at a far point the unit's waypoints lag beside it, and neither is the gap's: nobody queued and all pressed into its
		// mouth at once (PTH-002-A, L22214). Along the way it drives, once it is as near as its queue reaches
		if (gqKey < 0 && GapRouteOn() && ((gs->frameNum + owner->id) % GAPQ_SCAN_EVERY) == 0) {
			KT1::StepCosts::Slice timer(KT1::StepCosts::Waypoints,KT1::StepCosts::Sample(gs->frameNum,owner->id));
			// no gap anywhere the look reaches: the way itself need not be read
			const bool open = (CrowdFast() & 64) != 0 && NoWallNear(pos, queueLook);
			if (!open || (CrowdFast() & 4) != 0) {
			std::vector<float3> route;
			RouteAhead(route);
			if (SteersAhead())
				KT1::Core::Move::DrivenRoute(route, smoothTarget, [](const float3& a, const float3& b) { return a.SqDistance2D(b); });
			KT1::Core::Move::AlongRoute(int(route.size()), KT1::Core::Move::AimPoint{pos.x, pos.z},
				[&](int i) { return KT1::Core::Move::AimPoint{route[i].x, route[i].z}; }, SQUARE_SIZE, queueLook, [&](KT1::Core::Move::AimPoint p) {
					float3 at;
					float3 dir;

					if (!GapAt(float3(p.x, pos.y, p.z), at, dir, true))
						return false;
					if (open)
						LOG_L(L_ERROR, "[KT1Crowd] MISMATCH open ground f=%d unit=%d", gs->frameNum, owner->id);
					if ((at - pos).dot(dir) > queueReach || !TakeGap(at, dir))
						return false;
					gqWidth = 0.0f;
					gqDepth = 0.0f;
					return true;
				});
			}
		}
		// between structures: along the straight way to the next waypoint and to the goal, which may skip the gap's own
		if (gqKey < 0 && StructGapOn() && ((gs->frameNum + owner->id) % SGAP_SCAN_EVERY) == 0) {
			KT1::StepCosts::Slice timer(KT1::StepCosts::Structures,KT1::StepCosts::Sample(gs->frameNum,owner->id));
			// no structure as far as the looks reach: neither the ways nor the path need be read
			const bool none = NoStructureNear(pos, SGAP_LOOK);
			if (!none || (CrowdFast() & 4) != 0) {
			const auto structureGapAt = [&](const float3& p, float3& at, float3& dir, float& depth) {
				if (!StructureGapAt(p, at, dir, depth))
					return false;
				if (none)
					LOG_L(L_ERROR, "[KT1Crowd] MISMATCH no structure f=%d unit=%d", gs->frameNum, owner->id);
				return true;
			};
			for (const float3& to: {static_cast<float3>(currWayPoint), static_cast<float3>(goalPos)}) {
				float3 way = (to - pos) * XZVector;
				const float len = std::min(way.Length2D(), SGAP_LOOK);
				const float3 step = way.SafeNormalize2D();

				for (float d = SQUARE_SIZE; d <= len && gqKey < 0; d += SQUARE_SIZE) {
					float3 at;
					float3 dir;
					float depth = 0.0f;

					if (structureGapAt(pos + step * d, at, dir, depth) && !GapHasStander(at, dir, depth) && TakeGap(at, dir)) {
						gqWidth = StructGapWidth(owner);
						gqDepth = depth;
					}
				}
				if (gqKey >= 0)
					break;
			}
			// one that comes from beside the gap: both ways above lead into the wall next to it, so it never lined up, caught the corner and
			// was driven past in the gap (PTH-009-B and C, L22034). The path itself goes through: along it, as far as the look ahead. Its next
			// two points alone came too late: the gap was the fourth, and the tank braked only in its mouth, beside the one it let by (L22135)
			static const SupComSimSwitch::Switch pathPoints{"SupComGapPathPoints", true};
			if (gqKey < 0 && pathPoints && pathID != 0 && !useRawMovement) {
				std::vector<float3> route;
				RouteAhead(route);
				KT1::Core::Move::AlongRoute(int(route.size()), KT1::Core::Move::AimPoint{pos.x, pos.z},
					[&](int i) { return KT1::Core::Move::AimPoint{route[i].x, route[i].z}; }, SQUARE_SIZE, SGAP_LOOK, [&](KT1::Core::Move::AimPoint p) {
						float3 at;
						float3 dir;
						float depth = 0.0f;

						if (!structureGapAt(float3(p.x, pos.y, p.z), at, dir, depth) || GapHasStander(at, dir, depth) || !TakeGap(at, dir))
							return false;
						gqWidth = StructGapWidth(owner);
						gqDepth = depth;
						return true;
					});
			}
			}
		}
		if (gqKey < 0)
			return;
		if (check)
			LOG_L(L_WARNING, "[KT1HashOnce] MISMATCH gap f=%d unit=%d key=%d", gs->frameNum, owner->id, gqKey);
	}

	// one that came to stand in it since: out of the queue as well (GapHasStander)
	if (gqWidth > 0.0f && GapHasStander(gqPos, gqDir, gqDepth)) {
		gqKey = -1;
		gqFrame = -1;
		gqHeld = false;
		return;
	}

	const float s = (gqPos - pos).dot(gqDir);
	const float d = pos.distance2D(gqPos);

	// through the gap: out of its queue
	// (between structures: past its far mouth by a unit's width, so that the follower keeps its room to the end)
	if (s < -((gqWidth > 0.0f)? (gqDepth + gqWidth): (HalfSize() + SQUARE_SIZE))) {
		gqDoneKey = gqKey;
		gqKey = -1;
		gqFrame = -1;
		gqHeld = false;
		return;
	}

	// arrived at the gap: in its queue from this frame (ties by unit id)
	if (gqFrame < 0) {
		const float reach = (gqWidth > 0.0f)? (gqDepth + gqWidth * SGAP_JOIN): queueReach;

		if (s > reach || d > ((gqWidth > 0.0f)? reach * 3.0f: queueLook))
			return;

		gqFrame = gs->frameNum;
		gqBest = GapWayLeft(s);
		gqBestFrame = gs->frameNum;
	}
	// progress: along the gap's axis, before and after it; at a gap in terrain the whole way left, or one that drives along the wall
	// to the gap counts as stuck and is passed over
	if (GapWayLeft(s) < gqBest - 0.5f) {
		gqBest = GapWayLeft(s);
		gqBestFrame = gs->frameNum;
	}

	// the unit ahead: the last one queued before this one at the same gap in the same direction; one stuck (neither
	// held by the queue nor any further along the gap's axis for GAPQ_STALL_FRAMES) is passed over
	QuadFieldQuery q;
	q.threadOwner = ThreadPool::GetThreadNum(); // supcom: own per-thread query slot (desync 11460)
	quadField.GetUnitsExact(q, gqPos, ((gqWidth > 0.0f)? (gqDepth + gqWidth * SGAP_JOIN) * 3.0f: queueLook) + SQUARE_SIZE * 2.0f, false);

	// 03-023: the queue predecessor is chosen separately for the units this one outranks nobody (equal pair: the
	// original keys) and for the higher-priority ones (the same keys, the arrival/position filter waived), then
	// between the two by the GapDist ahead of this unit; one variable with two keys would depend on iteration order
	const CSupComGroundMoveType* aheadEqual = nullptr;
	const CSupComGroundMoveType* aheadHigher = nullptr;
	// Both priority reads are pure. No command, position or priority
	// field of the owner changes in this serial candidate loop.
	std::optional<KT1::Core::Move::PriorityFacts> ownFacts;
	// built at the first candidate that needs it (below): the same value, the owner is not changed before it

	// the two sides at a gap in terrain (KT1::Core::Move::WaitsItsTurn), each by its unit nearest the gap
	const bool turns = GapTurnsOn() && gqWidth <= 0.0f;
	const float turnW = HalfSize() * 2.0f;
	const bool aside = GapAsideOn();
	const float3 gapRight = float3(gqDir.z, 0.0f, -gqDir.x);
	const auto countsInside = [&](const float3& p, float before, bool wasBeside) {
		return aside? KT1::Core::Move::CountsInside(before, (p - gqPos).dot(gapRight), turnW, GAPT_INSIDE, wasBeside): (before <= turnW * GAPT_INSIDE);
	};
	const bool committed = aside && KT1::Core::Move::Committed(s, (pos - gqPos).dot(gapRight), turnW);
	// the order within the mouth while others come the other way: one flush with the wall lets those on the lane go first
	const bool byLane = aside && turns && wasOpposed;
	const auto wayLeft = [&](const float3& p) {
		const float before = (gqPos - p).dot(gqDir);
		if (!byLane || before <= 0.0f || before > turnW * GAPQ_MOUTH)
			return GapDist(p);
		return KT1::Core::Move::MouthWay(before, (p - gqPos).dot(gapRight));
	};
	const bool mineInside = countsInside(pos, s, wasAside || gqHeld);
	// one given up as lost (below) does not speak for its side, for either side alike
	const auto lost = [&](const CSupComGroundMoveType* mt) { return !mt->gqHeld && (gs->frameNum - mt->gqBestFrame) > GAPT_LOST; };
	KT1::Core::Move::GapSide mineSide = {mineInside, true, gqFrame, owner->id};
	KT1::Core::Move::GapSide otherSide;
	float mineLeft = (aside && lost(this))? std::numeric_limits<float>::max(): GapDist(pos);
	float otherLeft = 0.0f;

	for (const CUnit* u: *q.units) {
		if (u == owner)
			continue;

		const CSupComGroundMoveType* mt = TrafficMover(u->moveType);

		if (GapPluggedOn() && mt != nullptr && u->allyteam == owner->allyteam && mt->progressState != Active && !mt->scYielding &&
			u->pos.SqDistance2D(gqPos) < Square(HalfSize() + mt->HalfSize()))
			gqPlugged = true;

		if (GapOpposedOn() && gqWidth <= 0.0f && mt != nullptr && mt->gqKey >= 0 && mt->gqFrame >= 0 && KT1::Core::Move::GapOpposed(mt->progressState == Active,
			mt->gqDir.dot(gqDir), mt->gqPos.SqDistance2D(gqPos), HalfSize() * 2.0f, mt->gqHeld, gs->frameNum - mt->gqBestFrame, GAPQ_STALL_FRAMES))
			gqOpposed = true;

		if (turns && mt != nullptr && u->allyteam == owner->allyteam && mt->progressState == Active && !mt->scYielding) {
			const bool queued = (mt->gqKey == gqKey && mt->gqFrame >= 0);
			const float before = (gqPos - u->pos).dot(gqDir);
			if (queued && mt->gqDir.dot(gqDir) > 0.0f) {
				const float left = GapDist(u->pos);
				mineSide.inside |= countsInside(u->pos, before, mt->gqAside || mt->gqHeld);
				if (!(aside && lost(mt)) && KT1::Core::Move::NearerInQueue(left, u->id, mineLeft, mineSide.id)) {
					mineLeft = left;
					mineSide.since = mt->gqFrame;
					mineSide.id = u->id;
				}
			} else if (queued) {
				const float left = mt->GapDist(u->pos);
				otherSide.inside |= countsInside(u->pos, -before, mt->gqAside || mt->gqHeld);
				if (left <= turnW * (GAPT_HOLD + (GapAsideOn()? 2.0f: 1.0f)) && !lost(mt) &&
					(!otherSide.waits || KT1::Core::Move::NearerInQueue(left, u->id, otherLeft, otherSide.id))) {
					otherLeft = left;
					otherSide.waits = true;
					otherSide.since = mt->gqFrame;
					otherSide.id = u->id;
				}
			} else if (mt->gqDoneKey == gqKey && before > 0.0f && u->pos.SqDistance2D(gqPos) <= Square(turnW * GAPT_INSIDE)) {
				otherSide.inside = true;   // just out, on this side
			}
		}

		if (mt == nullptr || mt->gqKey != gqKey || mt->gqFrame < 0 || mt->gqDir.dot(gqDir) <= 0.0f)
			continue;
		if (committed && mt->gqAside)   // it waits beside the lane: not ahead of one that is on its way in
			continue;

		// 03-023: a unit this one outranks is not ahead of it; only an equal pair keeps the current arrangement.
		// The held queue wait beats a positive priority (as the held give-way in UpdateCrossing): held at rest
		// behind a moving predecessor, rule 9 would otherwise hand this unit the priority, release gqAhead and
		// let it accelerate unchecked until the Moving threshold flips it back; a held positive counts as equal
		// here, so the predecessor is still chosen by the arrival/position test below
		if (!ownFacts) ownFacts.emplace(PriorityFactsOf(owner, this));
		int priority = KT1::Core::Move::ComparePriority(*ownFacts, PriorityFactsOf(u, mt));

		if (priority > 0 && gapHeld)
			priority = 0;
		if (priority > 0)
			continue;

		// between structures the order is by the way left, not by arrival: one that came level or slipped past an earlier
		// one would otherwise go through beside it
		if (gqWidth > 0.0f) {
			const float theirs = GapDist(u->pos);
			const float mine = GapDist(pos);

			if (priority == 0 && (theirs > mine || (theirs == mine && u->id > owner->id)))
				continue;
			if (!mt->gqHeld && (gs->frameNum - mt->gqBestFrame) > GAPQ_STALL_FRAMES)
				continue;
			if (priority < 0) {
				// the original key (the largest GapDist, the immediate predecessor), a unit ahead of this one
				// before one still behind it
				if (aheadHigher == nullptr || KT1::Core::Move::NearerPredecessor(mine, theirs, u->id,
						GapDist(aheadHigher->owner->pos), aheadHigher->owner->id))
					aheadHigher = mt;
				continue;
			}
			if (aheadEqual == nullptr || theirs > GapDist(aheadEqual->owner->pos) ||
				(theirs == GapDist(aheadEqual->owner->pos) && u->id < aheadEqual->owner->id))
				aheadEqual = mt;
			continue;
		}
		// by the way left here too (KT1::Core::Move::NearerInQueue): two that drove straight at the gap along either wall each went on, the one
		// queued first and the one nearer, and wedged each other in its mouth (PTH-002-A, B, PTH-004-A, B; L22137, L22140)
		if (priority == 0 && GapNearestOn()) {
			const float theirs = wayLeft(u->pos);

			if (!KT1::Core::Move::NearerInQueue(theirs, u->id, wayLeft(pos), owner->id) || (!mt->gqHeld && (gs->frameNum - mt->gqBestFrame) > GAPQ_STALL_FRAMES))
				continue;
			// the last of those ahead
			if (aheadEqual == nullptr || KT1::Core::Move::NearerInQueue(wayLeft(aheadEqual->owner->pos), aheadEqual->owner->id, theirs, u->id))
				aheadEqual = mt;
			continue;
		}
		if (priority == 0 && (mt->gqFrame > gqFrame || (mt->gqFrame == gqFrame && u->id > owner->id)))
			continue;
		if (!mt->gqHeld && (gs->frameNum - mt->gqBestFrame) > GAPQ_STALL_FRAMES)
			continue;
		if (priority < 0) {
			// the original key (the latest queue frame), a unit ahead of this one before one still behind it
			bool take = (aheadHigher == nullptr);

			if (!take) {
				const float mine = GapDist(pos);
				const bool aheadOfMe = (GapDist(u->pos) < mine);
				const bool heldAhead = (GapDist(aheadHigher->owner->pos) < mine);

				if (aheadOfMe != heldAhead)
					take = aheadOfMe;
				else
					take = (mt->gqFrame > aheadHigher->gqFrame || (mt->gqFrame == aheadHigher->gqFrame && u->id > aheadHigher->owner->id));
			}
			if (take)
				aheadHigher = mt;
			continue;
		}
		if (aheadEqual == nullptr || mt->gqFrame > aheadEqual->gqFrame || (mt->gqFrame == aheadEqual->gqFrame && u->id > aheadEqual->owner->id))
			aheadEqual = mt;
	}

	// out of the queue: it drives on by its path, and plans again once it sees who stands there (ReplanRoundStander)
	if (gqWidth <= 0.0f && KT1::Core::Move::TooFarForShutGap(gqPlugged, s, GAPQ_REACH)) {
		gqKey = -1;
		gqFrame = -1;
		gqHeld = false;
		gqPlugged = false;
		gqOpposed = false;
		return;
	}

	// between the two predecessors: the nearer the GapDist ahead of this unit (a unit ahead of it before one
	// behind it; among those ahead, the nearest is the largest GapDist), ties by the lower id: no iteration order
	const CSupComGroundMoveType* ahead = aheadEqual;

	if (aheadHigher != nullptr) {
		if (ahead == nullptr) {
			ahead = aheadHigher;
		} else {
			const float ownDist = GapDist(pos);
			const float equalDist = GapDist(ahead->owner->pos);
			const float higherDist = GapDist(aheadHigher->owner->pos);
			if (KT1::Core::Move::NearerPredecessor(ownDist, higherDist, aheadHigher->owner->id, equalDist, ahead->owner->id))
				ahead = aheadHigher;
		}
	}

	const float own = wayLeft(pos);

	// the other side's turn: no nearer than GAPT_HOLD widths. One already in the mouth goes on
	const bool waits = turns && (aside?
		KT1::Core::Move::WaitsBeside(mineSide, otherSide, committed, mineInside && !wasAside && !gqHeld, gs->frameNum, GAPT_TURN):
		(s > turnW * GAPT_INSIDE && KT1::Core::Move::WaitsItsTurn(mineSide, otherSide, gs->frameNum, GAPT_TURN)));
	if (waits) {
		gqRoom = own - turnW * GAPT_HOLD;
		gqAhead = true;
	}

	if (ahead == nullptr) {
		if (waits)
			StandAside(s, std::numeric_limits<float>::max());
		return;
	}

	const float aheadDist = wayLeft(ahead->owner->pos);

	// already nearer the gap than the unit queued before it (it got ahead of it): waiting cannot let that unit by in a
	// gap one unit wide (units held inside the gap for seconds, PTH-002-A); it goes on
	if (aheadDist > own) {
		if (waits)
			StandAside(s, std::numeric_limits<float>::max());
		return;
	}

	// the room left: this unit's way to the gap less the unit ahead's and a footprint, plus the distance the unit ahead
	// needs to come to rest (it cannot stop sooner: a follower keeps moving while it does, instead of stopping a footprint
	// behind it and starting again, PTH-002-A throughput)
	// (between structures without the leader's stopping distance: the room is kept while both drive, not only at rest)
	const float turnRoom = gqRoom;
	gqRoom = (gqWidth > 0.0f)?
		(own - aheadDist - (KT1::Core::Move::QueueSpacing(gqWidth, ahead->gqWidth) + SGAP_MARGIN)):
		(own - aheadDist - (HalfSize() + ahead->HalfSize() + GAPQ_MARGIN) + ahead->StoppingDistance(ahead->scSpeed));
	const float queueRoom = gqRoom;
	if (gqAhead)   // its turn's room as well
		gqRoom = std::min(gqRoom, turnRoom);
	gqAhead = true;
	if (waits)
		StandAside(s, queueRoom);
}

// PTH-002-B: the place beside the lane, on the side the unit is on, or on the other when it stands on the lane and has no room there. None: it
// waits where it is, as before. Serial, as UpdateGapQueue
void CSupComGroundMoveType::StandAside(float s, float queueRoom)
{
	if (!GapAsideOn())
		return;

	const float width = HalfSize() * 2.0f;
	const float3 opos = owner->pos * XZVector;
	const float3 right = float3(gqDir.z, 0.0f, -gqDir.x);
	const float across = (opos - gqPos).dot(right);
	if (StandFreeOn()) {
		const KT1::Core::Move::GapStand first = KT1::Core::Move::StandBeside(s, across, width, width * GAPT_HOLD, queueRoom);
		const auto place = [&](float along, float c) {
			float3 p = gqPos - gqDir * along + right * c;
			p.y = owner->pos.y;
			return p;
		};
		QuadFieldQuery q;
		q.threadOwner = ThreadPool::GetThreadNum();
		quadField.GetUnitsExact(q, place(first.along, first.across), width * KT1::Core::Move::STAND_APART * (KT1::Core::Move::STAND_ROWS + 1) + SQUARE_SIZE * 4.0f, false);
		// another one's place, or one that stands there
		const auto taken = [&](float along, float c) {
			for (const CUnit* u: *q.units) {
				if (u == owner || u->IsFlying() || u->GetTransporter() != nullptr)
					continue;
				const CSupComGroundMoveType* mt = TrafficMover(u->moveType);
				if (mt == nullptr || (!mt->gqAside && u->speed.SqLength2D() >= Square(mt->maxSpeed * CROSS_CREEP)))
					continue;
				const float3 at = ((mt->gqAside? mt->gqStand: static_cast<float3>(u->pos)) - gqPos) * XZVector;
				const float apart = HalfSize() + mt->HalfSize();
				if (math::fabs(-at.dot(gqDir) - along) < apart && math::fabs(at.dot(right) - c) < apart)
					return true;
			}
			return false;
		};
		const auto fits = [&](float along, float c) {
			const float3 p = place(along, c);
			return !FootprintBlocked(p) && LineFits(owner->pos, p, false);
		};
		KT1::Core::Move::GapStand at;
		if (!KT1::Core::Move::FreeStand(first, s, across, width, taken, fits, at))
			return;
		gqStand = place(at.along, at.across);
		gqAside = true;
		const float dist = gqStand.distance2D(owner->pos);
		gqRoom = (dist > SQUARE_SIZE * 0.5f)? dist: 0.0f;
		return;
	}
	for (const float side: {1.0f, -1.0f}) {
		if (side < 0.0f && math::fabs(across) >= width * KT1::Core::Move::GAPT_LANE * 0.5f)
			break;
		const KT1::Core::Move::GapStand at = KT1::Core::Move::StandBeside(s, across, width, width * GAPT_HOLD, queueRoom);
		float3 p = gqPos - gqDir * at.along + right * (at.across * side);
		p.y = owner->pos.y;
		if (FootprintBlocked(p) || !LineFits(owner->pos, p, false))
			continue;
		const float dist = p.distance2D(owner->pos);
		gqStand = p;
		gqAside = true;
		gqRoom = (dist > SQUARE_SIZE * 0.5f)? dist: 0.0f;
		return;
	}
}

// PTH-002-E: which wall this unit keeps to while another group comes the other way. Serial, as UpdateCrossing
void CSupComGroundMoveType::UpdateLane()
{
	static constexpr int EVERY = KT1::Core::Rate::Of30(8, GAME_SPEED);   // DESIGN: frames between looks, spread over the units (cost)

	if (!CorridorLanesOn() || progressState != Active || scYielding || gqKey >= 0 || owner->GetTransporter() != nullptr || Arriving()) {
		laneOn = false;
		return;
	}
	if (((gs->frameNum + owner->id) % EVERY) != 0)
		return;
	laneOn = false;

	const float width = HalfSize() * 2.0f;
	if (NoWallNear(owner->pos, width * 2.5f))
		return;

	const float3 dir = TravelDirOf(owner);
	const float3 pos = owner->pos * XZVector;
	const float3 side = float3(-dir.z, 0.0f, dir.x);
	float3 ownWay = dir, ownAt = pos, otherWay = ZeroVector, otherAt = ZeroVector;
	int own = 1, others = 0;

	QuadFieldQuery q;
	q.threadOwner = ThreadPool::GetThreadNum();
	quadField.GetUnitsExact(q, owner->pos, width * KT1::Core::Move::LANE_LOOK, false);
	for (const CUnit* u: *q.units) {
		if (u == owner || u->allyteam != owner->allyteam || !SupComMover(u, owner))
			continue;
		const CSupComGroundMoveType* mt = TrafficMover(u->moveType);
		if (mt == nullptr || mt->progressState != Active)
			continue;
		const float3 to = u->pos * XZVector - pos;
		if (math::fabs(to.dot(side)) > width * 3.0f)
			continue;
		const float3 way = TravelDirOf(u);
		const float facing = way.dot(dir);
		if (facing > 0.7f) {
			ownWay += way;
			ownAt += u->pos * XZVector;
			own++;
		} else if (facing < -0.7f && to.dot(dir) > 0.0f) {
			otherWay += way;
			otherAt += u->pos * XZVector;
			others++;
		}
	}
	// one against one: the step aside of TrafficAim
	if (others == 0 || own + others < 3)
		return;

	const float3 axis = (ownWay - otherWay).SafeNormalize2D();
	const float3 right = float3(-axis.z, 0.0f, axis.x);
	if (FootprintBlocked(owner->pos))
		return;
	const KT1::Core::Move::GapPlay play = KT1::Core::Move::PlayInGap(width * 2.25f + 1.0f, [&](float d) { return !FootprintBlocked(owner->pos + right * d); });
	if (!KT1::Core::Move::LanesFit(play.hi - play.lo, width))
		return;

	const float diff = (otherAt * (1.0f / others) - ownAt * (1.0f / own)).dot(right);
	lanePt = owner->pos + right * ((KT1::Core::Move::LaneSide(diff) > 0)? play.hi: play.lo);
	laneDir = axis;
	laneOn = true;
}

// The ground step's copy of the quad lists for UpdateCrossing. Built at the first looks of a step that has many, kept while only the
// units' own updates change anything, so nothing of it is saved
static KT1::Core::Move::CrossField<CUnit> crossField;
static std::vector<CUnit*> crossUnits;   // of one look
static bool crossStep = false;    // inside the serial ground loop
static bool crossBuilt = false;
static int crossLooks = 0;
static int crossBuilds = 0;
constexpr int CROSS_FEW_LOOKS = 32;   // fewer cost less than a copy
constexpr int CROSS_MAX_BUILDS = 4;

// kt1crowdfast 512: what each look will have to test, worked out on all threads before the serial ground loop, from the units as they
// stood then. The loop tests a list's entries again as they are by its turn, so the lists save time and decide nothing. By unit id; not saved
struct CrossAhead {
	static constexpr int MOST = 23;   // DESIGN: the struct takes two cache lines; a look with more on its list reads the copies as before
	float x, z, dirX, dirZ, reach, behindLook;   // the look as it was
	int step = -1, count = 0;
	int entries[MOST + 1];
};
static std::vector<CrossAhead> crossAhead;
static int crossAheadStep = 0;     // which step the lists are of
static int crossLooksBefore = 0;   // of the step before: only whether the lists are worth it
constexpr int CROSS_AHEAD_LOOKS = 256;

KT1::Core::Move::CrossMover CSupComGroundMoveType::CrossMoverOf(const CUnit* u)
{
	bool line = true;
	const KT1::Core::Move::CrossMover m = CrossMoverBy(u, line);
	// no line to test with: no copy this step
	if (!line)
		KT1::Core::Move::crowdOutside++;
	return m;
}

// line: whether it has one to test with
KT1::Core::Move::CrossMover CSupComGroundMoveType::CrossMoverBy(const CUnit* u, bool& line)
{
	KT1::Core::Move::CrossMover m;
	m.x = u->pos.x;
	m.z = u->pos.z;
	m.r = u->radius;
	// as GiveWayAmong leaves them out
	if (!KT1::Core::Move::GroundTraffic(u->isDead, u->GetTransporter() != nullptr, u->IsFlying(), u->IsBlocking()))
		return m;
	const CSupComGroundMoveType* mt = TrafficMover(u->moveType);
	if (mt == nullptr || mt->progressState != AMoveType::Active || mt->GetMaxSpeed() <= 0.0f)
		return m;
	const float3 dir = TravelDirOf(u);
	m.dirX = dir.x;
	m.dirZ = dir.z;
	m.half = mt->HalfSize();
	line = KT1::Core::Move::CrossLine(m.dirX, m.dirZ);
	return m;
}

// a match or a loaded game begins: what this program played before picks no route
void CSupComGroundMoveType::BeginCrossMatch()
{
	crossLooks = crossLooksBefore = 0;
}

void CSupComGroundMoveType::BeginCrossStep(bool on)
{
	if (on && stepsMade && standsFast)
		KT1::Core::Move::stepAhead.Stale();
	if (!on) {
		crossLooksBefore = crossLooks;
		facesWanted = looksHold = stepsMade = false;
		constexpr int TELL_EVERY = 300;   // DESIGN: frames
		if ((KT1::Core::Move::matchSpeed.hashOnce & KT1::Core::Move::HASH_CHECK) != 0 && gs->frameNum % TELL_EVERY == 0) {
			const std::array<int, 8>& t = aheadTold;
			LOG("[KT1HashOnce] ahead f=%d steps=%d of %d looks=%d not: nonote=%d over=%d near=%d itself=%d guess=%d", gs->frameNum, t[0], t[1], t[2], t[3], t[4], t[5], t[6], t[7]);
			aheadTold = {};
		}
	}
	stepLoop = on;
	stepOutside = KT1::Core::Move::crowdOutside;
	crossStep = on && (CrowdFast() & 8) != 0;
	KT1::Core::Move::crowdUnit = crossStep ? KT1::Core::Move::BETWEEN_UNITS : KT1::Core::Move::NO_GROUND_STEP;
	crossBuilt = false;
	crossLooks = 0;
	crossBuilds = 0;
}

void CSupComGroundMoveType::BeginCrossUnit(const CUnit* u)
{
	if (crossStep)
		KT1::Core::Move::crowdUnit = u->id;
}

void CSupComGroundMoveType::CrossUnitDone(const CUnit* u)
{
	LookTurnOver(u);
	if (crossBuilt && crossField.Fresh() && crossField.Has(u->id))
		crossField.Set(u->id, CrossMoverOf(u));
}

bool CSupComGroundMoveType::CrossFieldReady()
{
	if (!crossStep || (++crossLooks <= CROSS_FEW_LOOKS && !crossBuilt))
		return false;
	if (crossBuilt && crossField.Fresh())
		return true;
	if (crossBuilds >= CROSS_MAX_BUILDS)
		return false;
	return BuildCrossField();
}

bool CSupComGroundMoveType::BuildCrossField()
{
	const int quads = quadField.GetNumQuadsX() * quadField.GetNumQuadsZ();
	crossBuilds++;
	crossBuilt = true;
	crossField.Begin(unitHandler.MaxUnits(), quads);
	for (int i = 0; i < quads; ++i) {
		for (CUnit* u: quadField.GetQuad(i).units) {
			if (crossField.Has(u->id))
				crossField.AddAgain(u->id, u);
			else
				crossField.Add(u->id, u, CrossMoverOf(u));
		}
		crossField.EndQuad();
	}
	return crossField.Fresh();
}

// after BeginCrossStep: whether LookAhead is to run for each unit, on any thread, before the first unit's own update
bool CSupComGroundMoveType::BeginLooksAhead()
{
	constexpr int NEEDS = 8 | 128 | 512;
	if (!crossStep || (CrowdFast() & NEEDS) != NEEDS || crossLooksBefore < CROSS_AHEAD_LOOKS || !BuildCrossField())
		return false;
	BrakeBehindOn();   // their first question reads the match option: not on several threads
	HeadOnLookOn();
	crossAheadStep++;
	if (int(crossAhead.size()) < int(unitHandler.MaxUnits()))
		crossAhead.resize(unitHandler.MaxUnits());
	crossField.Freeze();
	return true;
}

// what UpdateCrossing is going to look at, or a little more. Writes this unit's own list and nothing else
void CSupComGroundMoveType::LookAhead() const
{
	if (progressState != Active || scYielding || maxSpeed <= 0.0f || owner->GetTransporter() != nullptr)
		return;
	const float3 dir = TravelDirOf(owner);
	if (!KT1::Core::Move::CrossLine(dir.x, dir.z))
		return;

	const KT1::Core::Move::CrossLook look = CrossLookOf(dir, CrossReach());
	CrossAhead& list = crossAhead[owner->id];
	QuadFieldQuery in;
	in.threadOwner = ThreadPool::GetThreadNum();
	quadField.GetQuads(in, owner->pos, look.reach);

	int count = 0;
	for (const int i: *in.quads) {
		crossField.Wide(i, look, [&](int entry) {
			list.entries[std::min(count, CrossAhead::MOST)] = entry;
			count++;
		});
	}
	if (count > CrossAhead::MOST)
		return;
	list.x = look.x;
	list.z = look.z;
	list.dirX = look.dirX;
	list.dirZ = look.dirZ;
	list.reach = look.reach;
	list.behindLook = look.behindLook;
	list.count = count;
	list.step = crossAheadStep;
}

// into crossUnits, from this unit's list; false: it has none that holds
bool CSupComGroundMoveType::CrossingAhead(const KT1::Core::Move::CrossLook& look, int thread) const
{
	using namespace KT1::Core::Move;
	if ((CrowdFast() & 512) == 0 || !crossField.Holds() || owner->id >= int(crossAhead.size()))
		return false;
	const CrossAhead& list = crossAhead[owner->id];
	if (list.step != crossAheadStep || list.reach != look.reach || look.behindLook > list.behindLook)
		return false;
	if (math::fabs(look.x - list.x) > CROSS_SHIFT || math::fabs(look.z - list.z) > CROSS_SHIFT ||
		math::fabs(look.dirX - list.dirX) > CROSS_TURN || math::fabs(look.dirZ - list.dirZ) > CROSS_TURN)
		return false;

	QuadFieldQuery now;
	now.threadOwner = thread;
	bool asked = false;
	const auto readQuads = [&] {
		if (!asked)
			quadField.GetQuads(now, owner->pos, look.reach);
		asked = true;
	};
	if (look.x != list.x || look.z != list.z) {
		// pushed since: the list is of the quads it saw then
		QuadFieldQuery then;
		then.threadOwner = thread;
		quadField.GetQuads(then, float3(list.x, owner->pos.y, list.z), look.reach);
		readQuads();
		if (*then.quads != *now.quads)
			return false;
	}

	const int seen = gs->GetMtTempNum(thread);
	crossField.Again(list.entries, list.count, look, [&](int quad) {
		readQuads();
		return std::find(now.quads->begin(), now.quads->end(), quad) != now.quads->end();
	}, [&](CUnit* u) {
		if (u->mtTempNum[thread] == seen)
			return;
		u->mtTempNum[thread] = seen;
		crossUnits.push_back(u);
	});
	return true;
}

float CSupComGroundMoveType::CrossReach() const
{
	return CROSS_LOOK + HalfSize() * 4.0f + SQUARE_SIZE * 8.0f;
}

KT1::Core::Move::CrossLook CSupComGroundMoveType::CrossLookOf(const float3& dir, float reach) const
{
	return {owner->pos.x, owner->pos.z, reach, dir.x, dir.z, HalfSize(), CROSS_MAX_COS, CROSS_MARGIN, CROSS_LOOK, (CrowdFast() & 128) != 0,
		BehindLook(), HeadOnLookOn()? reach * 2.0f: 0.0f, KT1::Core::Move::MEET_BESIDE};
}

void CSupComGroundMoveType::UpdateCrossing()
{
	// serial (as the gap queue): reads the other movers' headings and whom they give way to
	const int held = crossYieldTo;
	crossYieldTo = -1;
	crossCap = -1.0f;
	headOnTo = -1;
	RestAimOn();   // their first question reads the match option: not on several threads
	LaneAimOn();
	BrakeBehindOn();
	ShovedDrivesOn();

	if (!CrossYieldOn() || progressState != Active || scYielding || maxSpeed <= 0.0f || owner->GetTransporter() != nullptr)
		return;
	// a guard does not give way at crossings: PTH-002 v8 R9 was measured for move orders only, and ORD-005 v5 R8 keeps each
	// guard in its slot while the guarded unit walks (DESIGN, parity call 2026-12-10: guards slowing for one another trailed
	// their slots by 9.6 MU in ORD-005-H against 7.3 without the yield)
	if (owner->commandAI != nullptr && !owner->commandAI->commandQue.empty() && owner->commandAI->commandQue.front().GetID() == CMD_GUARD)
		return;

	KT1::Core::Move::CrossChoice ahead;
	const bool looked = LookedAhead(ahead);
	if (looked) {
		crossLooks++;   // BeginLooksAhead counts them
		if ((KT1::Core::Move::matchSpeed.hashOnce & KT1::Core::Move::HASH_CHECK) == 0) {
			crossCap = ahead.cap;
			crossYieldTo = ahead.yieldTo;
			headOnTo = ahead.headOnTo;
			return;
		}
	}

	const float3 dir = TravelDirOf(owner);   // recheck 03-019: along the velocity
	const float reach = CrossReach();

	QuadFieldQuery q;
	q.threadOwner = ThreadPool::GetThreadNum(); // supcom: own per-thread query slot (desync 11460)
	bool few = false;
	{
		KT1::StepCosts::Slice timer(KT1::StepCosts::CrossQuery,KT1::StepCosts::Sample(gs->frameNum,owner->id));
		few = KT1::Core::Move::CrossLine(dir.x, dir.z) && CrossFieldReady();
		if (few)
			CrossingUnits(dir, reach);
		else if (CrowdFast() & 1)
			quadField.GetUnitsExactMirrored(q, owner->pos, reach);
		else
			quadField.GetUnitsExact(q, owner->pos, reach, false);
	}

	if (few && (CrowdFast() & 4)) {
		QuadFieldQuery plain;
		plain.threadOwner = q.threadOwner;
		quadField.GetUnitsExact(plain, owner->pos, reach, false);
		GiveWayAmong(*plain.units, dir, held);
		const int plainTo = std::exchange(crossYieldTo, -1);
		const float plainCap = std::exchange(crossCap, -1.0f);
		const int plainHeadOn = std::exchange(headOnTo, -1);
		GiveWayAmong(crossUnits, dir, held);
		if (plainTo != crossYieldTo || plainCap != crossCap || plainHeadOn != headOnTo)
			LOG_L(L_ERROR, "[KT1Crowd] MISMATCH crossing f=%d unit=%d to=%d plain=%d cap=%f plain=%f", gs->frameNum, owner->id, crossYieldTo, plainTo, crossCap, plainCap);
		return;
	}
	if (!few && (CrowdFast() & 5) == 5) {
		QuadFieldQuery plain;
		plain.threadOwner = q.threadOwner;
		quadField.GetUnitsExact(plain, owner->pos, reach, false);
		if (*plain.units != *q.units)
			LOG_L(L_ERROR, "[KT1Crowd] MISMATCH give-way f=%d unit=%d found=%d plain=%d", gs->frameNum, owner->id, int(q.units->size()), int(plain.units->size()));
	}

	GiveWayAmong(few? crossUnits: *q.units, dir, held);
	if (looked && (ahead.cap != crossCap || ahead.yieldTo != crossYieldTo || ahead.headOnTo != headOnTo))
		LOG_L(L_WARNING, "[KT1HashOnce] MISMATCH look f=%d unit=%d to=%d ahead=%d cap=%f ahead=%f", gs->frameNum, owner->id, crossYieldTo, ahead.yieldTo, crossCap, ahead.cap);
}

// into crossUnits: of the units GetUnitsExact(reach) finds, in its order, those that GiveWayAmong may not leave out at once
void CSupComGroundMoveType::CrossingUnits(const float3& dir, float reach) const
{
	const int thread = ThreadPool::GetThreadNum();
	const KT1::Core::Move::CrossLook look = CrossLookOf(dir, reach);

	crossUnits.clear();
	if (CrossingAhead(look, thread))
		return;
	QuadFieldQuery in;
	in.threadOwner = thread;
	quadField.GetQuads(in, owner->pos, reach);
	const int seen = gs->GetMtTempNum(thread);
	for (const int i: *in.quads) {
		crossField.Near(i, look, [&](CUnit* u) {
			if (u->mtTempNum[thread] == seen)
				return;
			u->mtTempNum[thread] = seen;
			crossUnits.push_back(u);
		});
	}
}

// how far ahead one driving the same way can matter: from there it stops with room to spare. Negative: switched off
float CSupComGroundMoveType::BehindLook() const
{
	return BrakeBehindOn()? (maxSpeed * maxSpeed / (2.0f * std::max(decRate, 0.001f)) + HalfSize() + CROSS_MARGIN + 0.1f): -1.0f;
}

template<class Faces> KT1::Core::Move::CrossChoice CSupComGroundMoveType::GiveWay(const std::vector<CUnit*>& units, const float3& dir, int held, const Faces& faces) const
{
	KT1::Core::Move::CrossChoice choice;
	const float3 ownPos = faces.Pos(owner);
	const float ownSpeed = faces.Drive(this);
	const float3 pos = ownPos * XZVector;
	float headOnAlong = 0.0f;   // the way to choice.headOnTo

	// Both priority reads are pure. No command, position or priority
	// field of the owner changes in this serial candidate loop.
	const bool lazy = (KT1::Core::Move::matchSpeed.pathProbe & 128) != 0;
	std::optional<KT1::Core::Move::PriorityFacts> ownFacts;
	// built at the first candidate that needs it (below): the same value, the owner is not changed before it

	for (const CUnit* u: units) {
		if (u == owner || OtherPart(*u, *owner))
			continue;
		if (!KT1::Core::Move::GroundTraffic(u->isDead, u->GetTransporter() != nullptr, u->IsFlying(), u->IsBlocking()))
			continue;

		const CSupComGroundMoveType* mt = TrafficMover(u->moveType);

		if (mt == nullptr || mt->progressState != Active || mt->maxSpeed <= 0.0f || faces.YieldsTo(mt) == owner->id)
			continue;
		// one standing for any other reason is an obstacle, not a crossing mover. Not one that is pushed aside: its speed is zero while the push
		// lasts, but it is on its way. Left out, its follower and the crossing column drove into it and pushed it again (PROBE-MOVE2-COLUMNS-CROSSING
		// seed 8, L23385). PARITY: faf-re CAiSteeringImpl.cpp:545-582, whoever has a path is a unit to yield to, whatever its speed
		if (faces.Speed(u).SqLength2D() < Square(mt->maxSpeed * CROSS_CREEP * 0.5f) && faces.YieldsTo(mt) < 0
			&& !(faces.Push(mt).SqLength2D() > 0.0f && ShovedDrivesOn()))
			continue;

		const float3 odir = TravelDirBy(faces.Front(u), faces.Speed(u));

		// MO3, head-on: the one that keeps its line brakes until the lower one has swung out of it
		// (PARITY: faf-re CAiSteeringImpl.cpp:376-398; ours to a quarter of its speed, so that two that find no room do not stand for ever)
		if (dir.dot(odir) < -0.7f) {
			const float3 to = (faces.Pos(u) - ownPos) * XZVector;
			const float along = to.dot(dir);
			const float lat = to.dot(float3(-dir.z, 0.0f, dir.x));
			if (along > 0.0f && along < HalfSize() * 10.0f && math::fabs(lat) < HalfSize() + mt->HalfSize()) {
				if (!ownFacts) ownFacts.emplace(faces.Facts(*this, owner, this));
				const float slow = maxSpeed * HEAD_ON_KEEP;
				if ((choice.cap < 0.0f || slow < choice.cap) && HeadOnPartBy(*ownFacts, faces.Facts(*this, u, mt), u->team == owner->team, ArrivingFrom(ownPos) || mt->ArrivingFrom(faces.Pos(u))) == KT1::Core::Move::HeadOn::Brake
					&& HeadOnRoom(mt, odir, ownPos, faces.Pos(u)))   // no room for its wide step: both take the short one (PTH-002-E)
					choice.cap = slow;
			}
			// the same from further off, by the other's line: this one's own turns while it steps aside
			const float way = -to.dot(odir);
			if (HeadOnLookOn() && (choice.headOnTo < 0 || way < headOnAlong)
				&& math::fabs(to.dot(float3(-odir.z, 0.0f, odir.x))) < HalfSize() + mt->HalfSize() + KT1::Core::Move::MEET_BESIDE
				&& KT1::Core::Move::MeetsAhead(way, maxSpeed * GAME_SPEED, mt->maxSpeed * GAME_SPEED,
					((goalPos - ownPos) * XZVector).Length2D(), ((mt->goalPos - faces.Pos(u)) * XZVector).Length2D())) {
				if (!ownFacts) ownFacts.emplace(faces.Facts(*this, owner, this));
				if (HeadOnPartBy(*ownFacts, faces.Facts(*this, u, mt), u->team == owner->team, ArrivingFrom(ownPos) || mt->ArrivingFrom(faces.Pos(u))) == KT1::Core::Move::HeadOn::Aside) {
					choice.headOnTo = u->id;
					headOnAlong = way;
				}
			}
			continue;
		}

		// MO3: it drives this one's way: not into its back. Without this one that braked for a crossing column was shoved into it by its own
		// (PROBE-MOVE2-COLUMNS-CROSSING, L23360). Not for a mate of its formation, nor for one it outranks, as in the original
		if (dir.dot(odir) > CROSS_MAX_COS) {
			if (BrakeBehindOn() && (priorityGroup == 0 || priorityGroup != mt->priorityGroup)) {
				const float3 to = (faces.Pos(u) - ownPos) * XZVector;
				const float cap = KT1::Core::Move::BehindCap(to.dot(dir), to.dot(float3(-dir.z, 0.0f, dir.x)), HalfSize() + mt->HalfSize(), CROSS_MARGIN, faces.Drive(mt), maxSpeed, decRate);
				if (cap >= 0.0f && (choice.cap < 0.0f || cap < choice.cap)) {
					if (!ownFacts) ownFacts.emplace(faces.Facts(*this, owner, this));
					if (u->team != owner->team || !KT1::Core::Move::HigherPriority(*ownFacts, faces.Facts(*this, u, mt)))
						choice.cap = cap;
				}
			}
			continue;
		}
		if (math::fabs(dir.dot(odir)) > CROSS_MAX_COS)
			continue;

		// distances along each heading to where the two lines meet
		const float3 rel = (faces.Pos(u) * XZVector) - pos;
		const float det = dir.x * odir.z - dir.z * odir.x;
		const float a = (rel.x * odir.z - rel.z * odir.x) / det;
		const float b = (rel.x * dir.z - rel.z * dir.x) / det;
		const float need = HalfSize() + mt->HalfSize() + CROSS_MARGIN;
		const float room = a - need;  // this unit's way to the conflict

		// recheck 03-019: a path ending before the crossing never reaches it.
		const auto ownDistance = [&]{ return ((goalPos - ownPos) * XZVector).Length2D(); };
		const auto otherDistance = [&]{ return ((mt->goalPos - faces.Pos(u)) * XZVector).Length2D(); };
		if (lazy) {
			if (!KT1::Core::Move::ReachableCrossing(room, CROSS_LOOK, need, a, b, ownDistance, otherDistance))
				continue;
		} else {
			if (ownDistance() < a || otherDistance() < b)
				continue;
			if (room <= 0.0f || room > CROSS_LOOK || b <= -need)
				continue;
		}

		// the second to arrive gives way (ties by unit id); once giving way it stays so. 03-023: a higher-priority
		// unit keeps its line and a lower one gives way; only an equal pair keeps the arrival/id test. The held
		// give-way beats a positive priority: yielding slows this unit under the Moving test's speed threshold, so
		// rule 9 would otherwise hand it the priority mid-crossing and release the yield it is held by
		const float mine = room / maxSpeed;
		const float theirs = (b - need) / mt->maxSpeed;
		if (CrossFirstOn() && KT1::Core::Move::CrossesFirst(room, need, b, ownSpeed, maxSpeed, accRate, mt->maxSpeed))
			continue;

		if (!ownFacts) ownFacts.emplace(faces.Facts(*this, owner, this));
		const int priority = (u->team != owner->team)? -1: KT1::Core::Move::ComparePriority(*ownFacts, faces.Facts(*this, u, mt));   // MO3

		if (priority > 0 && held != u->id)
			continue;
		if (priority == 0 && held != u->id && (mine < theirs - 0.5f || (math::fabs(mine - theirs) <= 0.5f && owner->id < u->id)))
			continue;

		// frames until the other is out of the conflict, and until this one would be in it, speeding up from now
		const float clear = (b + need) / mt->maxSpeed;
		if (KT1::Core::Move::DriveFrames(room, ownSpeed, maxSpeed, accRate) >= clear)
			continue;

		const float cap = std::max(room / clear, maxSpeed * CROSS_CREEP);

		if (choice.cap < 0.0f || cap < choice.cap) {
			choice.cap = cap;
			choice.yieldTo = u->id;
		}
	}
	return choice;
}

// the units as they stand: the plain look, in this unit's turn
struct CSupComGroundMoveType::LiveFaces {
	static float3 Pos(const CUnit* u) { return u->pos; }
	static float3 Speed(const CUnit* u) { return u->speed; }
	static float3 Front(const CUnit* u) { return u->frontdir; }
	static float3 Push(const CSupComGroundMoveType* mt) { return mt->scPushBack; }
	static float Drive(const CSupComGroundMoveType* mt) { return mt->scSpeed; }
	static int YieldsTo(const CSupComGroundMoveType* mt) { return mt->crossYieldTo; }
	static KT1::Core::Move::PriorityFacts Facts(const CSupComGroundMoveType& own, const CUnit* u, const CSupComGroundMoveType* mt) { return own.PriorityFactsOf(u, mt); }
};

void CSupComGroundMoveType::GiveWayAmong(const std::vector<CUnit*>& units, const float3& dir, int held)
{
	const KT1::Core::Move::CrossChoice choice = GiveWay(units, dir, held, LiveFaces{});
	crossCap = choice.cap;
	crossYieldTo = choice.yieldTo;
	headOnTo = choice.headOnTo;
}

// kt1hashonce 16: that look on all threads before the serial loop. In its turn a unit sees those before it in the loop's order as their own steps
// left them (StepAhead noted that) and those after it as they are now, so both are known beforehand, but for one thing: whom one before it
// chooses to give way to in this very loop. The look guesses last step's choice and notes each guess that it asked about; in the turn it holds
// only if every guess came true. Nor does it hold once a unit has ended its turn otherwise than noted, or anything from outside has happened.
namespace {
	// all of a unit that others look at and its own turn may change
	struct Face {
		float3 pos, speed, front, push, goal;
		float drive = 0.0f, maxSpeed = 0.0f, radius = 0.0f, half = 0.0f;
		float flatX = 0.0f, flatZ = 0.0f;   // its footprint's way (FootprintBox)
		int state = 0;
		bool operator==(const Face& o) const { return std::memcmp(this, &o, sizeof(Face)) == 0; }
	};
	static_assert(sizeof(Face) == 22 * 4); // no holes
	struct LookNote {
		static constexpr int MOST = 24;   // DESIGN: guesses; a look with more is taken in the turn
		uint32_t step = 0;
		KT1::Core::Move::CrossChoice choice;
		int guesses = 0;
		int of[MOST] = {};
		bool me[MOST] = {}, none[MOST] = {};   // gives way to this unit; to nobody
	};
	enum StepKnown : uint8_t { STEP_IN_TURN, STEP_NOTED };
	std::vector<Face> facesAfter;                             // by unit id, as the others below: after its own step
	std::vector<KT1::Core::Move::CrossMover> moversBefore, moversAfter;
	std::vector<uint8_t> stepKnown;
	std::vector<int> loopTurn;                                // its place in the loop's order; -1: not in it
	std::vector<int> yieldNow;                                // whom it gives way to, once its turn is over
	std::vector<LookNote> lookNotes;
	struct OddTurn { float x, z, r; };
	std::vector<OddTurn> oddTurns;                            // where units stood that ended their turn otherwise than noted
	constexpr size_t ODD_MOST = 128;   // DESIGN: with more the looks are taken in the turn
	std::vector<int> looseEntries;                            // of the units Wide's lists may miss
	uint32_t looksStep = 0;
	// DESIGN: further than any step takes a unit that is left to its turn; one that goes further ends the notes of this loop
	constexpr float IN_TURN_SHIFT = 16.0f;
	constexpr int LOOSE_MOST = 512;   // DESIGN: entries; with more the looks are taken in the turn
}

struct CSupComGroundMoveType::FaceReader {
	static Face Of(const CSupComGroundMoveType& m)
	{
		Face f;
		std::memset(static_cast<void*>(&f), 0, sizeof(f));
		const CUnit* u = m.owner;
		f.pos = u->pos;
		f.speed = u->speed;
		f.front = u->frontdir;
		f.push = m.scPushBack;
		f.goal = m.goalPos;
		f.drive = m.scSpeed;
		f.maxSpeed = m.maxSpeed;
		f.radius = u->radius;
		f.half = m.HalfSize();
		f.flatX = m.flatFrontDir.x;
		f.flatZ = m.flatFrontDir.z;
		f.state = int(m.progressState) * 2 + int(m.scYielding);
		return f;
	}
	// what the looks read of the unit as it stands, whichever side of its step they want: a step that changes it is not noted
	static bool SameRest(const Face& a, const Face& b)
	{
		return std::memcmp(&a.goal, &b.goal, sizeof(a.goal)) == 0 && a.maxSpeed == b.maxSpeed && a.radius == b.radius && a.half == b.half
			&& a.flatX == b.flatX && a.flatZ == b.flatZ && a.state == b.state;
	}
};

// the units before the unit that looks as their steps left them, the others as they are
struct CSupComGroundMoveType::FacesAhead {
	LookNote& note;
	int me = 0, turn = 0;
	bool Before(const CUnit* u) const { return u->id == me || (loopTurn[u->id] >= 0 && loopTurn[u->id] < turn && stepKnown[u->id] == STEP_NOTED); }
	float3 Pos(const CUnit* u) const { return Before(u)? facesAfter[u->id].pos: float3(u->pos); }
	float3 Speed(const CUnit* u) const { return Before(u)? facesAfter[u->id].speed: float3(u->speed); }
	float3 Front(const CUnit* u) const { return Before(u)? facesAfter[u->id].front: float3(u->frontdir); }
	float3 Push(const CSupComGroundMoveType* mt) const { return Before(mt->owner)? facesAfter[mt->owner->id].push: float3(mt->scPushBack); }
	float Drive(const CSupComGroundMoveType* mt) const { return Before(mt->owner)? facesAfter[mt->owner->id].drive: mt->scSpeed; }
	int YieldsTo(const CSupComGroundMoveType* mt) const
	{
		const int id = mt->owner->id, to = mt->crossYieldTo;
		if (loopTurn[id] < 0 || loopTurn[id] > turn)
			return to;
		if (note.guesses > 0 && note.of[std::min(note.guesses, LookNote::MOST) - 1] == id)
			return to;   // asked twice in a row
		if (note.guesses < LookNote::MOST) {
			note.of[note.guesses] = id;
			note.me[note.guesses] = to == me;
			note.none[note.guesses] = to < 0;
		}
		note.guesses++;
		return to;
	}
	KT1::Core::Move::PriorityFacts Facts(const CSupComGroundMoveType& own, const CUnit* u, const CSupComGroundMoveType* mt) const
	{
		KT1::Core::Move::PriorityFacts f = own.PriorityFactsOf(u, mt);
		const float3 pos = Pos(u), front = Front(u);
		f.moving = mt->progressState == Active && KT1::Core::Move::Moves(Speed(u).SqLength2D(), GAME_SPEED);
		f.x = pos.x;
		f.z = pos.z;
		f.dirX = front.x;
		f.dirZ = front.z;
		return f;
	}
};

// before WorkOutStep: whether it is to note what a look asks. turns: the units' ids in the loop's order
bool CSupComGroundMoveType::BeginFacesAhead(const std::vector<int>& turns)
{
	using namespace KT1::Core::Move;
	looksHold = false;
	// where a boundary holds the units in, a footprint's test reads where its unit stands (HeadOnRoom)
	constexpr int NEEDS = 8 | 128;
	facesWanted = (matchSpeed.hashOnce & HASH_LOOKS) != 0 && (CrowdFast() & NEEDS) == NEEDS
		&& (crossLooksBefore >= CROSS_AHEAD_LOOKS || (matchSpeed.hashOnce & HASH_CHECK) != 0) && !PathBounded();
	if (!facesWanted)
		return false;
	const size_t ids = unitHandler.MaxUnits();
	facesAfter.resize(ids);
	moversAfter.resize(ids);
	moversBefore.resize(ids);
	yieldNow.resize(ids);
	lookNotes.resize(ids);
	stepKnown.assign(ids, STEP_IN_TURN);
	loopTurn.assign(ids, -1);
	for (size_t i = 0; i < turns.size(); ++i)
		loopTurn[turns[i]] = int(i);
	looksStep++;
	return true;
}

// within WorkOutStep: this unit is as its step leaves it
void CSupComGroundMoveType::NoteStepped() const
{
	if (!facesWanted)
		return;
	const int id = owner->id;
	bool line = true;
	moversAfter[id] = CrossMoverBy(owner, line);
	const Face before = facesAfter[id];
	facesAfter[id] = FaceReader::Of(*this);
	if (line && FaceReader::SameRest(before, facesAfter[id]))
		stepKnown[id] = STEP_NOTED;
}
void CSupComGroundMoveType::NoteStanding() const
{
	if (facesWanted)
		facesAfter[owner->id] = FaceReader::Of(*this);
}

// after BeginCrossStep and every WorkOutStep: true: LookRoundAhead for every unit, on any thread
bool CSupComGroundMoveType::BeginLooksRoundAhead()
{
	if (!facesWanted || !crossStep || !BuildCrossField())
		return false;
	BrakeBehindOn();
	HeadOnLookOn();
	ShovedDrivesOn();
	looseEntries.clear();
	oddTurns.clear();
	for (size_t id = 0; id < loopTurn.size(); ++id) {
		if (!crossField.Has(id))
			continue;
		moversBefore[id] = crossField.MoverOf(id);
		if (loopTurn[id] >= 0 && (stepKnown[id] != STEP_NOTED || !KT1::Core::Move::CrossField<CUnit>::Within(moversBefore[id], moversAfter[id])))
			crossField.EntriesOf(id, [&](int entry) { looseEntries.push_back(entry); });
	}
	std::sort(looseEntries.begin(), looseEntries.end());
	looksHold = looseEntries.size() <= LOOSE_MOST;
	return looksHold;
}

// writes this unit's own note and nothing else
void CSupComGroundMoveType::LookRoundAhead() const
{
	using namespace KT1::Core::Move;
	const int id = owner->id;
	if (id >= int(stepKnown.size()) || stepKnown[id] != STEP_NOTED || progressState != Active || scYielding || maxSpeed <= 0.0f || owner->GetTransporter() != nullptr)
		return;
	const Face& own = facesAfter[id];
	const float3 dir = TravelDirBy(own.front, own.speed);
	if (!CrossLine(dir.x, dir.z))
		return;

	CrossLook look = CrossLookOf(dir, CrossReach());
	look.x = own.pos.x;
	look.z = own.pos.z;
	LookNote& note = lookNotes[id];
	note.step = 0;
	note.guesses = 0;
	const FacesAhead faces{note, id, loopTurn[id]};

	QuadFieldQuery in;
	in.threadOwner = ThreadPool::GetThreadNum();
	quadField.GetQuads(in, own.pos, look.reach);
	std::vector<int> entries;
	std::vector<CUnit*> units;
	CrossField<CUnit>::One one;
	const int seen = gs->GetMtTempNum(in.threadOwner);
	for (const int quad: *in.quads) {
		entries.clear();
		crossField.Wide(quad, look, [&](int entry) { entries.push_back(entry); });
		const auto [from, to] = crossField.EntriesIn(quad);
		const auto loose = std::lower_bound(looseEntries.begin(), looseEntries.end(), from);
		if (loose != looseEntries.end() && *loose < to) {
			for (auto it = loose; it != looseEntries.end() && *it < to; ++it)
				entries.push_back(*it);
			std::sort(entries.begin(), entries.end());
			entries.erase(std::unique(entries.begin(), entries.end()), entries.end());
		}
		for (const int entry: entries) {
			CUnit* u = crossField.UnitAt(entry);
			const bool before = loopTurn[u->id] >= 0 && loopTurn[u->id] < loopTurn[id];
			const CrossMover& was = moversBefore[u->id];
			if (before && stepKnown[u->id] != STEP_NOTED) {
				// it takes its step in its turn, before this one's: where that leads is not known
				if (was.half >= 0.0f && Square(was.x - look.x) + Square(was.z - look.z) < Square(look.reach + was.r + IN_TURN_SHIFT * 1.5f))
					return;
				continue;
			}
			if (u->mtTempNum[in.threadOwner] == seen || !one.Keeps((before || u == owner)? moversAfter[u->id]: was, look))
				continue;
			u->mtTempNum[in.threadOwner] = seen;
			units.push_back(u);
		}
	}
	note.choice = GiveWay(units, dir, crossYieldTo, faces);
	if (note.guesses <= LookNote::MOST)
		note.step = looksStep;
}

// in this unit's turn, after its step: whom it gives way to, if that was worked out and still holds
bool CSupComGroundMoveType::LookedAhead(KT1::Core::Move::CrossChoice& choice) const
{
	using namespace KT1::Core::Move;
	const int id = owner->id;
	if ((matchSpeed.hashOnce & HASH_LOOKS) == 0)
		return false;
	const auto no = [](int why) {
		aheadTold[why]++;
		return false;
	};
	if (!looksHold || stepAhead.IsStale() || stepOutside != crowdOutside)
		return no(4);
	if (id >= int(lookNotes.size()) || lookNotes[id].step != looksStep)
		return no(3);
	if (!FaceHolds())
		return no(6);
	const float reach = CrossReach();
	for (const OddTurn& odd: oddTurns) {
		if (Square(odd.x - owner->pos.x) + Square(odd.z - owner->pos.z) < Square(reach + odd.r + 1.0f))
			return no(5);
	}
	const LookNote& note = lookNotes[id];
	for (int i = 0; i < note.guesses; ++i) {
		const int to = yieldNow[note.of[i]];
		if ((to == id) != note.me[i] || (to < 0) != note.none[i])
			return no(7);
	}
	choice = note.choice;
	aheadTold[2]++;
	return true;
}

bool CSupComGroundMoveType::FaceHolds() const
{
	return facesAfter[owner->id] == FaceReader::Of(*this);
}

// a unit's turn is over: what the later ones' notes took for granted of it. One that ended otherwise is kept: no look near it holds
void CSupComGroundMoveType::LookTurnOver(const CUnit* u)
{
	if (!looksHold)
		return;
	const int id = u->id;
	const CSupComGroundMoveType* mt = TrafficMover(u->moveType);
	yieldNow[id] = (mt != nullptr)? mt->crossYieldTo: -1;
	bool line = true;
	const KT1::Core::Move::CrossMover is = CrossMoverBy(u, line);
	const bool noted = stepKnown[id] == STEP_NOTED, listed = crossField.Has(id);
	bool holds = line;
	if (noted)
		holds = holds && mt != nullptr && mt->FaceHolds();
	else if (!listed)
		holds = holds && is.half < 0.0f;
	else
		holds = holds && moversBefore[id].half == is.half && moversBefore[id].r == is.r
			&& math::fabs(moversBefore[id].x - is.x) <= IN_TURN_SHIFT && math::fabs(moversBefore[id].z - is.z) <= IN_TURN_SHIFT;
	if (holds)
		return;
	if (!line || !listed || oddTurns.size() >= ODD_MOST) {
		looksHold = false;
		return;
	}
	const KT1::Core::Move::CrossMover& was = noted? moversAfter[id]: moversBefore[id];
	const float r = std::max(was.r, is.r);
	oddTurns.push_back({was.x, was.z, r});
	oddTurns.push_back({is.x, is.z, r});
}

bool CSupComGroundMoveType::FetchesAhead() { return (CrowdFast() & 4096) != 0; }

// Asks the memory for what a unit's turn in a serial pass reads first. A stage only follows pointers that the one before it asked for.
// Reads the unit, changes nothing; what it asks for too much or too little costs time, never a result
void CSupComGroundMoveType::FetchUnit(int stage, int id, bool ground)
{
	using namespace KT1::Core::Move;
	const CUnit* u = unitHandler.GetUnit(id);
	if (u == nullptr)
		return;
	const auto lines = [](const auto&... field) { (Fetch(&field), ...); };
	switch (stage) {
		case 0:
			Fetch(u);
			lines(u->moveType, u->supcomState, u->commandAI, u->pos, u->speed, u->frontdir, u->midPos, u->radius, u->heading);
			if (ground && stepsMade)
				stepAhead.FetchNote(id);
			if (ground && looksHold && size_t(id) < lookNotes.size()) {
				FetchAll(&lookNotes[id], sizeof(LookNote));
				FetchAll(&facesAfter[id], sizeof(Face));
			}
			break;
		case 1:
			Fetch(u->moveType);
			Fetch(u->supcomState.get());
			if (ground && u->commandAI != nullptr)
				Fetch(&u->commandAI->commandQue);
			if (ground && stepsMade)
				stepAhead.FetchWords(id);
			break;
		case 2:
			if (typeid(*u->moveType) == typeid(CSupComGroundMoveType)) {
				const auto& m = *static_cast<const CSupComGroundMoveType*>(u->moveType);
				lines(m.goalPos, m.progressState, m.maxSpeed, m.flatFrontDir, m.scPushBack, m.scSpeed, m.scYielding, m.crossYieldTo, m.gqHeld, m.yieldMover, m.wpDip);
			}
			if (ground && stepsMade)
				stepAhead.FetchPlaces(id);
			if (ground && u->commandAI != nullptr && !u->commandAI->commandQue.empty())
				Fetch(&u->commandAI->commandQue.front());
			break;
	}
}

// A path planned over a factory's open yard kept leading there after the yard had closed: the unit drove against the factory, and its order
// ended after 3 s (FAC-002-T, L22259). Switch SupComReplanShutWay, default 1
void CSupComGroundMoveType::ReplanShutWay()
{
	static const SupComSimSwitch::Switch on{"SupComReplanShutWay", true};
	if (!on || (gs->frameNum + owner->id) % KT1::Core::Move::StanderRelookSteps(GAME_SPEED) != 0)
		return;
	if (progressState != Active || pathID == 0 || scYielding || owner->moveDef == nullptr || owner->GetTransporter() != nullptr)
		return;
	// driving straight at its goal it looks at that line itself (DirectLineClear)
	if (FollowingLeader() || useRawMovement || GetDirectSteer() || !KT1::Core::Move::PlansAgainAt(gs->frameNum, LastPlanFrame(), GAME_SPEED))
		return;

	const float fp = std::max(owner->moveDef->xsize, owner->moveDef->zsize) * SQUARE_SIZE;
	const float look = 4.0f * std::max(fp, GetMaxSpeedDef() * GAME_SPEED);
	const int thread = ThreadPool::GetThreadNum();
	std::vector<float3> route;
	RouteAhead(route);
	const int shut = KT1::Core::Move::ShutAhead(int(route.size()), look,
		[&](int i) { return route[i].distance2D((i == 0)? static_cast<float3>(owner->pos): route[i - 1]); },
		[&](int i) {
			// a goal at a structure is the order's own; the squares as the planner asks them
			return route[i].SqDistance2D(goalPos) > Square(fp * 4.0f)
				&& CMoveMath::IsBlockedStructure(*owner->moveDef, int(route[i].x / SQUARE_SIZE), int(route[i].z / SQUARE_SIZE), owner, thread) != 0;
		});
	if (shut < 0)
		return;

	if (YieldLog())
		LOG("[SupComSteer] f=%d unit %d plans again: a structure on its path at (%.0f, %.0f)", gs->frameNum, owner->id, route[shut].x, route[shut].z);
	// the point steered at is chosen again: the line to it was open before
	smoothFrame = -1;
	smoothPathID = 0;
	directCheckFrame = -1;
	ReRequestPath(true);
}

void CSupComGroundMoveType::ReplanRoundStander()
{
	// The first plan leaves out who stands far off (PathFinder StanderCounts). PARITY: faf-re CAiPathNavigator.cpp:1684-1718: on the way the
	// unit looks ahead 4 x the larger of its footprint and top speed and plans again round what stands there. A single unit in the open is
	// gone round by CrowdDetour; this is for a held gap or lane with another way elsewhere (PTH-002-G).
	static const SupComSimSwitch::Switch through{"SupComPlanThroughStanders", true};
	if (!through || (gs->frameNum + owner->id) % KT1::Core::Move::StanderRelookSteps(GAME_SPEED) != 0)
		return;
	if (progressState != Active || pathID == 0 || scYielding || owner->moveDef == nullptr || owner->GetTransporter() != nullptr)
		return;
	// driving straight at its goal too: it drove up to who stood there and pushed them before it planned again (MO3a, L21941)
	if (FollowingLeader() || useRawMovement || scDetourSide != 0 || AtCoveredGoal())
		return;

	const float fp = std::max(owner->moveDef->xsize, owner->moveDef->zsize) * SQUARE_SIZE;
	// a square short of the planner's own range, so that the plan does count the unit found here
	const float look = 4.0f * std::max(fp, GetMaxSpeedDef() * GAME_SPEED) - SQUARE_SIZE;

	std::vector<const CUnit*> standers;
	{
		QuadFieldQuery q;
		q.threadOwner = ThreadPool::GetThreadNum();
		quadField.GetUnitsExact(q, owner->pos, look, false);
		for (const CUnit* u: *q.units) {
			// those at the goal are the arrival's (PTH-006 rows, PTH-008 R4)
			if (!u->IsFlying() && CMoveMath::SupComStandingUnit(u, owner) && u->pos.SqDistance2D(goalPos) > Square(StandersAtGoal(fp)) && u->pos.SqDistance2D(owner->pos) < Square(look))
				standers.push_back(u);
		}
	}
	if (standers.empty())
		return;

	// the way as it is driven: the straight line steered along, then the path from its end on
	std::vector<float3> route;
	RouteAhead(route);
	if (!(RouteFollowOn() && rfActive && rfAimIdx >= 0)) {
		if (StraightAtGoal(owner->pos))
			route.assign(1, goalPos);
		else if (SteersAhead())
			KT1::Core::Move::DrivenRoute(route, smoothTarget, [](const float3& a, const float3& b) { return a.SqDistance2D(b); });
	}

	int found = -1;
	float3 from = owner->pos;
	float gone = 0.0f;
	for (const float3& to: route) {
		for (const CUnit* u: standers) {
			float hx = 0.0f, hz = 0.0f;
			FootHalf(u, hx, hz);
			// DESIGN: three quarters of the half footprint: a unit that is only brushed is slid past
			if (CMoveMath::SupComSegRectDistSq(from, to, u->pos.x, u->pos.z, hx, hz) >= Square(HalfSize() * 0.75f))
				continue;
			if (found < 0 || u->id < found)
				found = u->id;
		}
		gone += from.distance2D(to);
		from = to;
		if (found >= 0 || gone > look)
			break;
	}

	if (!KT1::Core::Move::PlansAgain(found, standerPlanned, gs->frameNum, standerPlannedFrame, GAME_SPEED * 3))
		return;
	standerPlanned = found;
	standerPlannedFrame = gs->frameNum;
	if (YieldLog())
		LOG("[SupComSteer] f=%d unit %d plans again round unit %d on its way", gs->frameNum, owner->id, found);
	// the point steered at is chosen again: the line to it leads through them
	smoothFrame = -1;
	smoothPathID = 0;
	directCheckFrame = -1;
	ReRequestPath(true);
}

float CSupComGroundMoveType::GapDist(const float3& p) const
{
	// the way from p to the gap's centre: straight on its line, by its mouth from off it (GapQueueTarget), so that units
	// waiting off the line keep their room round the mouth rather than closing in on the wall face; negative beyond it
	const float s = (gqPos - p).dot(gqDir);
	const float d = p.distance2D(gqPos);

	if (s <= 0.0f)
		return -d;

	const float across = math::fabs((p - gqPos).dot(float3(gqDir.z, 0.0f, -gqDir.x)));
	const float mouth = (gqWidth > 0.0f)? (gqDepth + gqWidth): (HalfSize() * 2.0f * GAPQ_MOUTH);

	if (across <= 1.0f || s <= mouth)
		return d;

	return (p.distance2D(gqPos - gqDir * mouth) + mouth);
}

float CSupComGroundMoveType::GapWayLeft(float along) const
{
	return (gqWidth > 0.0f || !GapNearestOn())? along: GapDist(owner->pos);
}

float3 CSupComGroundMoveType::GapQueueTarget(const float3& cwp, const float3& opos, const float3& target) const
{
	// the engine moves on from the gap's waypoint when the unit ahead touches it: a unit still off the gap's line then
	// steered at a waypoint behind the wall and ground along it (PTH-002-A); one heading at the gap's own waypoint from
	// off its line caught the wall's corner. To the gap's mouth on its line first, GAPQ_MOUTH footprints before it, so
	// that a unit is on the line before the wall and drives through at its full speed.
	const float w = (gqWidth > 0.0f)? gqWidth: (HalfSize() * 2.0f);
	const float mouth = (gqWidth > 0.0f)? (gqDepth + gqWidth): (w * GAPQ_MOUTH);

	if (!GapQueueOn() || gqKey < 0 || gqFrame < 0 || (gqPos - cwp).dot(gqDir) > mouth)
		return target;
	// an idle own unit stands in the gap and this one has waited at it: while the path still leads there it keeps pressing
	// straight at the gap, where it comes to rest. A new path's corner waypoints beside the gap, fitted to the footprint,
	// sent it sliding to and fro along the wall (PTH-006-E seed 2, L17463)
	if (gqPlugged && !gqHeld && (gs->frameNum - gqBestFrame) > GAPQ_STALL_FRAMES * 2 && cwp.SqDistance2D(gqPos) <= Square(GAPQ_PLUG_WAYPOINT) && LineFits(opos, gqPos, false))
		return gqPos;
	// not held by the queue and no nearer the gap for GAPQ_STALL_FRAMES twice over (something stands in it): the path's
	// own waypoints, as without the queue, so that the engine sees a blocked unit at rest and ends its order (aimed at the
	// gap, a unit blocked by an enemy standing in it was knocked about and its order never ended, PTH-002-D). Only where the
	// straight line to that waypoint is open: one that waited off the gap's line for the other direction's units aimed through
	// the wall beside the gap and slid along it to a stop, seconds long (PTH-002-B seed 3, L17446)
	if (!gqHeld && (gs->frameNum - gqBestFrame) > GAPQ_STALL_FRAMES * 2 && LineFits(opos, target, false))
		return target;

	const float s = (gqPos - opos).dot(gqDir);
	const float across = math::fabs((opos - gqPos).dot(float3(gqDir.z, 0.0f, -gqDir.x)));

	if (s <= 0.0f || across <= 1.0f)
		return target;
	if (s > mouth + 1.0f)
		return (gqPos - gqDir * mouth);
	// past the mouth within the line-up's reach of the line: through the gap's centre
	if (across <= LINEUP_MAX)
		return gqPos;

	// past the mouth further off: onto the line half a footprint on (beside the wall face: straight across to it)
	return (gqPos - gqDir * ((s > w)? std::max(s - w * 0.5f, w): s));
}

bool CSupComGroundMoveType::YieldSpotFree(const float3& p) const
{
	if (FootprintBlocked(p))
		return false;

	QuadFieldQuery qfQuery;
	quadField.GetUnitsExact(qfQuery, p, HalfSize() + SQUARE_SIZE * 0.5f, false);

	for (const CUnit* u: *qfQuery.units) {
		if (u != owner && !DivedPast(u, owner))
			return false;
	}
	return true;
}

// SupComYieldReturn (PTH-002 R3a, pending the reference capture): once the unit it made way for has settled (is no longer moving, or is gone)
// for the return delay, an idle unit goes back to where it stood before it first made way: to that spot when it is free, else the nearest free
// spot to it (in half-footprint steps, three rings out) that is nearer to it than the unit is now. No spot nearer: it stays. A new order of its own
// ends the memory (StartMoving). Deterministic: only positions, ids and frames.
void CSupComGroundMoveType::UpdateYieldReturn()
{
	if (!YieldReturnOn() || scYielding || progressState == Active || owner->beingBuilt || owner->GetTransporter() != nullptr || !owner->commandAI->commandQue.empty()) {
		if (progressState == Active && !scYielding && !yieldInternal)
			yieldMover = -1;
		return;
	}

	const CUnit* m = unitHandler.GetUnit(yieldMover);
	const CSupComGroundMoveType* mt = (m != nullptr)? dynamic_cast<const CSupComGroundMoveType*>(m->moveType): nullptr;
	const bool settled = (m == nullptr || mt == nullptr || (mt->progressState != Active && mt->scSpeed <= 0.0f));

	if (!settled) {
		yieldSettleFrames = 0;
		return;
	}
	if (++yieldSettleFrames < YIELD_RETURN_DELAY_FRAMES)
		return;

	const float here = owner->pos.distance2D(yieldHome);
	const float step = std::max(HalfSize(), float(SQUARE_SIZE));
	float3 best = yieldHome;
	bool found = (here <= SQUARE_SIZE * 0.5f)? false: YieldSpotFree(yieldHome);
	float bestDist = found? 0.0f: here - step * 0.5f;

	for (int ring = 1; ring <= 3 && !found; ring++) {
		for (int k = 0; k < 8; k++) {
			const float a = k * (6.2831853f / 8.0f);
			const float3 p = yieldHome + float3(math::cos(a), 0.0f, math::sin(a)) * (ring * step);
			const float d = p.distance2D(yieldHome);

			if (d < bestDist && YieldSpotFree(p) && LineFits(owner->pos, p)) {
				best = p;
				bestDist = d;
			}
		}
		if (bestDist < here - step * 0.5f)
			found = true;
	}

	if (!found || (best.distance2D(owner->pos) < SQUARE_SIZE * 0.5f)) {
		yieldMover = -1;
		return;
	}

	if (YieldLog())
		LOG("[SupComYield] f=%d unit %d returns towards its place (%.0f, %.0f) via (%.0f, %.0f), from (%.0f, %.0f)", gs->frameNum, owner->id, yieldHome.x, yieldHome.z, best.x, best.z, owner->pos.x, owner->pos.z);

	yieldInternal = true;
	KT1::Core::Move::stepAhead.Stale(); // KT1 hook: march cost
	StartMoving(best, SQUARE_SIZE * 0.5f);
	yieldInternal = false;
	scYielding = true;
	yieldReturning = true;
}

bool CSupComGroundMoveType::CanYield() const
{
	if (progressState == Active || scYielding)
		return false;
	if (owner->beingBuilt || owner->GetTransporter() != nullptr || owner->IsStunned())
		return false;
	// a unit holding position is moved only by an explicit swap (PTH-002 R3, case G)
	if (owner->moveState == MOVESTATE_HOLDPOS)
		return false;

	return owner->commandAI->commandQue.empty();
}

// distance from p to the segment a-b, in the horizontal plane
static float SegmentDist2D(const float3& p, const float3& a, const float3& b)
{
	const float3 ab = (b - a) * XZVector;
	const float len2 = ab.SqLength2D();
	const float t = (len2 > 0.0f)? std::clamp(((p - a) * XZVector).dot(ab) / len2, 0.0f, 1.0f): 0.0f;

	return (a + ab * t).distance2D(p);
}

bool CSupComGroundMoveType::HoldsAgainstPush() const
{
	// SupComGoRound: an idle unit (no order, not driving, not carried or being built) is a fixed obstacle to colliding units,
	// so a mover slides round it or stops against it; its own blocking state is unchanged (unlike push resistance)
	if (!GoRoundOn() || progressState == Active || owner->beingBuilt || owner->GetTransporter() != nullptr)
		return false;
	return owner->commandAI == nullptr || owner->commandAI->commandQue.empty();
}

void CSupComGroundMoveType::CheckYield()
{
	// SupComGoRound: no idle unit is asked to make way
	if (GoRoundOn()) {
		scYieldFrames = 0;
		scYieldUnit = -1;
		return;
	}
	// runs in the serial move type update, so it may start another unit moving
	KT1::Core::Move::crowdOutside++;
	if (progressState != Active || scYielding || owner->beingBuilt || owner->GetTransporter() != nullptr) {
		scYieldFrames = 0;
		scYieldUnit = -1;
		return;
	}

	const float3& pos = owner->pos;
	const float3 front = (scDir < 0)? -flatFrontDir: flatFrontDir;
	const float searchRadius = HalfSize() * 2.0f + SQUARE_SIZE * 4.0f;

	QuadFieldQuery qfQuery;
	qfQuery.threadOwner = ThreadPool::GetThreadNum(); // supcom: own per-thread query slot (desync 11460)
	quadField.GetUnitsExact(qfQuery, pos, searchRadius, false);

	// the lowest id among the idle allied units in contact in front (deterministic)
	CSupComGroundMoveType* blocker = nullptr;

	// PTH-004 F (Reference recheck 2026-11-15: 0 of 16 engineers moved when a tank left a factory): no make-way on a factory exit
	if (MakeWayOn()) {
		for (const CUnit* u: *qfQuery.units) {
			if (u->unitDef == nullptr || !u->unitDef->IsFactoryUnit())
				continue;
			if (math::fabs(pos.x - u->pos.x) <= u->xsize * SQUARE_SIZE * 0.5f && math::fabs(pos.z - u->pos.z) <= u->zsize * SQUARE_SIZE * 0.5f) {
				scYieldFrames = 0;
				scYieldUnit = -1;
				return;
			}
		}
	}

	for (CUnit* u: *qfQuery.units) {
		if (u == owner || !teamHandler.AlliedTeams(owner->team, u->team))
			continue;

		CSupComGroundMoveType* mt = dynamic_cast<CSupComGroundMoveType*>(u->moveType);

		if (mt == nullptr || !mt->CanYield() || DivedPast(u, owner))
			continue;

		const float3 d = (u->pos - pos) * XZVector;
		const float dist = d.Length2D();
		// in contact: footprints or collision spheres within a square and a half (a blocked mover stops a few elmos short)
		const float contact = std::max(HalfSize() + mt->HalfSize(), owner->radius + u->radius) + SQUARE_SIZE * 1.5f;
		// in front: within 60 degrees of the heading or of the way to the current waypoint
		const float3 toWp = (currWayPoint - pos) * XZVector;
		const bool inFront = (dist <= 0.01f) || (d.dot(front) >= 0.5f * dist) ||
			(toWp.SqLength2D() > 1.0f && d.dot(toWp) >= 0.5f * dist * toWp.Length2D());

		// ahead on the mover's line (within the two footprints sideways) up to YIELD_LOOKAHEAD_FRAMES of travel further
		bool onLineAhead = false;
		if (MakeWayOn() && dist > contact && scSpeed > 0.0f) {
			const float along = d.dot(front);
			const float across = math::fabs(d.dot(float3(-front.z, 0.0f, front.x)));
			onLineAhead = (along > 0.0f && along <= contact + scSpeed * YIELD_LOOKAHEAD_FRAMES && across <= HalfSize() + mt->HalfSize() + SQUARE_SIZE * 0.5f);
		}

		if ((dist > contact && !onLineAhead) || !inFront)
			continue;
		// PTH-004 F (Reference recheck 2026-11-15: an idle unit yields only when it is actually in the path): the idle
		// unit's footprint must overlap the mover's swept footprint along its way to the next two waypoints
		if (MakeWayOn()) {
			const float overlap = HalfSize() + mt->HalfSize();
			const float pathDist = std::min(SegmentDist2D(u->pos, pos, currWayPoint), SegmentDist2D(u->pos, currWayPoint, nextWayPoint));
			if (pathDist >= overlap)
				continue;
		}
		if (blocker == nullptr || u->id < blocker->owner->id)
			blocker = mt;
	}

	if (blocker == nullptr) {
		scYieldFrames = 0;
		scYieldUnit = -1;
		return;
	}

	if (blocker->owner->id != scYieldUnit) {
		scYieldUnit = blocker->owner->id;
		scYieldFrames = 0;
		if (YieldLog())
			LOG("[SupComYield] f=%d mover %d in contact with idle %d (%.1f elmos)", gs->frameNum, owner->id, blocker->owner->id, owner->pos.distance2D(blocker->owner->pos));
	}

	if (++scYieldFrames < YIELD_DELAY_FRAMES)
		return;

	scYieldFrames = 0;
	const bool made = blocker->MakeWay(this);
	if (YieldLog())
		LOG("[SupComYield] f=%d mover %d asks %d to make way: %s", gs->frameNum, owner->id, blocker->owner->id, made? "moving": "no spot");
}

bool CSupComGroundMoveType::MakeWay(const CSupComGroundMoveType* mover)
{
	const float3& pos = owner->pos;
	const float3& mpos = mover->owner->pos;

	// along the mover's way: from the mover to this unit, else the mover's heading
	float3 ahead = (pos - mpos) * XZVector;
	ahead = (ahead.SqLength2D() > 0.01f)? ahead.SafeNormalize2D(): (mover->flatFrontDir * XZVector).SafeNormalize2D();
	const float3 side = float3(-ahead.z, 0.0f, ahead.x);

	// the mover's route near here: to its current and next waypoints, then its goal
	const float3 route[4] = {mpos, mover->currWayPoint, mover->nextWayPoint, mover->goalPos};
	const float clearance = HalfSize() + mover->HalfSize() + SQUARE_SIZE * 0.5f;
	const int fine = YieldFineOn()? 2: 1;
	const float step = std::max(HalfSize() * 2.0f / float(fine), float(SQUARE_SIZE));

	const auto OffRoute = [&](const float3& p) {
		for (int i = 0; i < 3; i++) {
			if (SegmentDist2D(p, route[i], route[i + 1]) < clearance)
				return false;
		}
		return true;
	};
	const auto Free = [&](const float3& p) {
		if (FootprintBlocked(p))
			return false;

		QuadFieldQuery qfQuery;
		qfQuery.threadOwner = ThreadPool::GetThreadNum(); // supcom: own per-thread query slot (desync 11460)
		quadField.GetUnitsExact(qfQuery, p, HalfSize() + SQUARE_SIZE * 0.5f, false);

		for (const CUnit* u: *qfQuery.units) {
			if (u != owner && !DivedPast(u, owner))
				return false;
		}
		return true;
	};

	// nearest first: a footprints ahead (through a gap), then b to the side; reached in two straight legs
	for (int n = 1; n <= (YIELD_STEPS_AHEAD + YIELD_STEPS_SIDE) * fine; n++) {
		for (int a = 0; a <= std::min(n, YIELD_STEPS_AHEAD * fine); a++) {
			const int b = n - a;

			if (b > YIELD_STEPS_SIDE * fine)
				continue;

			const float3 mid = pos + ahead * (a * step);

			for (int k = 0; k < ((b == 0)? 1: 2); k++) {
				const float3 spot = mid + side * (((k == 0)? 1: -1) * b * step);

				if (!OffRoute(spot) || !Free(spot))
					continue;
				if (!LineFits(pos, mid) || !LineFits(mid, spot))
					continue;

				if (YieldLog())
					LOG("[SupComYield] f=%d unit %d makes way to (%.0f, %.0f): %d ahead, %d side, heading dot %.2f", gs->frameNum, owner->id, spot.x, spot.z, a, b, ((spot - pos) * XZVector).SafeNormalize2D().dot(flatFrontDir));
				if (YieldReturnOn() && yieldMover < 0)
					yieldHome = pos;
				yieldInternal = true;
				StartMoving(spot, SQUARE_SIZE * 0.5f);
				yieldInternal = false;
				if (YieldReturnOn()) {
					yieldMover = mover->owner->id;
					yieldSettleFrames = 0;
					yieldReturning = false;
				}
				scYielding = true;
				return true;
			}
		}
	}

	return false;
}
