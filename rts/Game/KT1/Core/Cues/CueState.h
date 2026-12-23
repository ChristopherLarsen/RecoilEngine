/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the sound cues' state and rules (LUA-FREE H01, FRAME §3-5; replaces the synced half of snd_events and its
// shield and zoom-gate rules). No engine include. Cues are outputs only: nothing here is read back by the simulation and
// nothing is in the sync checksum, so the synced half is compute-only in check mode.
// Facts come in, cues come out: the adapter (or the system that owns a fact) calls the rule for it, then admits and sends
// what it returns. Lua's order of one step: the ability and fuel checks, the movement share, then the build loops.
//
// Check column "cue_log": (step, unit, cue id, position), in order (CueState::log).

#ifndef KT1_CORE_CUE_STATE_H
#define KT1_CORE_CUE_STATE_H

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Common/Column.h"
#include "Game/KT1/Core/Common/DenseIndex.h"
#include "CueRow.h"

namespace KT1::Core::Cues {

// the config in sim units, made once at game setup (Core::Rate)
struct CueParams {
	int32_t cuesPerStep = 0;
	float movingSpeed = 0.0f;        // elmos per step
	int32_t moveCheckSteps = 1;
	int32_t beamGapSteps = 0;
	int32_t beamLoopStopSteps = 12;  // DESIGN (port 23-001): steps after the last admitted beam impact until its loop stops
	int32_t captureStallSteps = 1;
	int32_t buildCheckSteps = 1;
	int32_t shieldHitGapSteps = 0;
	float fuelLowFraction = 0.0f;
	float fuelFallEpsilon = 0.0f;
	float fuelMoveEpsilon = 0.0f;
	float healthEpsilon = 0.0f;
	float captureEpsilon = 0.0f;
};

CueParams MakeParams(const CueConfig& config);

struct CueLogEntry {
	int32_t step = 0;
	int32_t unit = 0;
	int32_t cue = -1;                // CueState::CueId
	float pos[3] = {0.0f, 0.0f, 0.0f};
};

struct CueUnitKind {
	bool mobile = false;             // speed over 0 and not a building
	bool fuelled = false;            // it has a fuel capacity
	bool builder = false;            // a builder with a build speed
	bool active = false;             // DESIGN (port 23-001): the def gives it an entity (ActiveLoop) loop
	bool air = false;                // it flies: take-off, landing and landed cues
	bool opens = false;              // its def opts in (customParams snd_open): open and close with its weapons
	float stride = 0.0f;             // elmos between footfalls (customParams snd_stride); 0: no footfalls
};

struct FuelFacts {
	float fuel = 0.0f;               // seconds of flight left
	float capacity = 0.0f;
	float lowFraction = -1.0f;       // below 0: the config's
	bool onPad = false;
	float health = 0.0f, maxHealth = 0.0f;
};

constexpr uint8_t FUEL_LOW = 1, FUEL_EMPTY = 2, FUEL_REFUEL = 4, FUEL_REPAIR = 8;   // DESIGN: bits FuelStep returns

enum class CaptureCue : uint8_t { None, Start, Stall };
enum class LayerCue : uint8_t { None, Dive, Surface };
enum class ShieldCue : uint8_t { None, Up, Break, Fall };
enum class BeamCue : uint8_t { None, Start, Stop };

// DESIGN (port 23-001): the entity's one ambient lane, as bits in CueState::lane; a lane event's kind is Lane's number
// (the beam rides a separate lane, kind 7, and never suppresses the entity's lane)
constexpr uint8_t LANE_ACTIVE = 1u << 0;
constexpr uint8_t LANE_BUILD = 1u << 1;
constexpr uint8_t LANE_CAPTURE = 1u << 2;
constexpr uint8_t LANE_RECLAIM = 1u << 3;
constexpr uint8_t LANE_ENHANCE = 1u << 4;
constexpr uint8_t LANE_TELEPORT = 1u << 5;
constexpr uint8_t LANE_BEAM = 1u << 6;
constexpr uint8_t LANE_ALL = LANE_ACTIVE | LANE_BUILD | LANE_CAPTURE | LANE_RECLAIM | LANE_ENHANCE | LANE_TELEPORT | LANE_BEAM;

// PARITY: a finished unit whose def has an active loop sounds it until one of its switches is off, as the original's
// OnScriptBitSet and OnProductionPaused stop ActiveLoop and their opposites restart it
constexpr bool ActiveLoopOn(bool hasLoop, bool finished, bool switchedOff) { return hasLoop && finished && !switchedOff; }

// DS-000017: a unit paused (CMD_WAIT at its queue front) keeps its build but sounds no build loop, as the original's
// OnPaused stops ConstructLoop and OnUnpaused restarts it; it also stops ReclaimLoop (and plays StopReclaim), so a paused
// reclaim is off the reclaim lane too; capture keeps its own rule
constexpr uint8_t PausedWork(uint8_t work, bool paused) {
	return paused && (work == LANE_BUILD || work == LANE_RECLAIM) ? uint8_t(0) : work;
}

// PARITY: lua/sim/Unit.lua:592-596 (OnUnpaused) restarts ConstructLoop only: the site a builder held before its pause is
// no new start when it goes on. seen: the site last worked on (-2 never looked at, -1 none).
constexpr bool BuildStarts(int32_t& seen, int32_t target, bool paused) {
	if (paused) return false;
	const int32_t was = seen;
	seen = target;
	return was != target && was != -2 && target != -1;
}

// DS-000106: a capture order ends when its target is dead before the capture has started (the original's capture task
// gives up before it starts its effects and loop); a capture under way keeps its own rule
constexpr bool CaptureEnds(bool targetDead, bool capturingIt) { return targetDead && !capturingIt; }

enum class Lane : uint8_t { None = 0, Active = 1, Build = 2, Capture = 3, Reclaim = 4, Enhance = 5, Teleport = 6, Beam = 7 };
enum class BarrelCue : uint8_t { None, Start, Stop };
enum class ChargeCue : uint8_t { None, Start };
// the air unit's vertical motion, as the original's motion events (Bottom on the ground, Up climbing, Top flying, Down landing)
enum class AirMotion : int8_t { Bottom = 0, Up = 1, Top = 2, Down = 3 };
enum class AirCue : uint8_t { None, TakeOff, Landing, Landed };
enum class OpenCue : uint8_t { None, Open, Close };
enum class FootCue : uint8_t { None, Left, Right };
enum class WaterCross : uint8_t { None, Enter, Exit };

// what a unit's death sounds over beside its own death cue
struct DeathFacts {
	bool air = false;                // a flying unit
	bool overWater = false;          // the sea floor is below the water line where it died
	bool captured = false;           // destroyed by a capture: no death sound
};

constexpr int8_t SHIELD_UNSEEN = -2;   // DESIGN: no state seen of this shield yet

struct CueState {
	DenseIndex units;
	Column<uint8_t> mobile, fuelled, builder, active;
	Column<uint8_t> moving, loopOn;
	Column<uint8_t> lane;            // LANE_ bits on (the single ambient lane's claimants)
	Column<uint8_t> fuelSeen, fuelLow, fuelEmpty, refuel, repair, healthSeen;
	Column<float> fuelValue, healthValue;
	Column<int8_t> layer;            // -1 not seen, 0 surface or other, 1 submerged
	Column<int8_t> shieldUp;         // SHIELD_UNSEEN, 0 down, 1 up
	Column<int32_t> shieldHitStep;
	Column<int32_t> captor;          // by target: the capturing unit; -1: none
	Column<float> captureProgress;
	Column<int32_t> captureGrew;     // step of the last growth
	Column<uint8_t> captureState;    // 0 none, 1 growing, 2 stalled
	Column<uint8_t> barrelOn;        // the aim controller is tracking a target
	Column<uint8_t> chargeOn;        // this charge episode has raised its cue
	Column<float> chargeProgress;    // the last charge progress seen
	// DESIGN: the unit-sound episodes below are not saved: after a load the first look is silent, as at a unit's birth
	Column<uint8_t> air, opens;      // kind flags
	Column<float> stride;
	Column<int8_t> airMotion;        // -1 not seen, else AirMotion
	Column<uint8_t> opened;          // open with its weapons
	Column<float> footDistance;      // elmos walked since the last footfall
	Column<uint8_t> footRight;       // the next footfall is the right foot

	std::vector<int32_t> beamStep;           // by weapon def: step of its last admitted beam impact
	std::vector<uint8_t> beamOn;             // by weapon def: its beam loop is on
	std::vector<int32_t> beamUnit;           // by weapon def: the unit whose beam loop it is; -1: none
	std::vector<int32_t> rowStep;            // by row: step of its last raise
	std::vector<int32_t> rowCount;           // by row: raises in the current second
	std::vector<std::string> cueNames;       // cue id -> name, in the order first seen (config rows first)
	std::vector<CueLogEntry> log;

	int32_t step = 0;
	int32_t budget = 0;              // cues still admitted this step
	uint32_t sent = 0, cut = 0;      // totals (game rules params snd_sent, snd_cut)

	void Init(int32_t maxUnits, int32_t weaponDefs, const CueConfig& config);
	void AddUnit(int32_t id, const CueUnitKind& kind);
	bool RemoveUnit(int32_t id);     // true: a loop was on (build or any lane) and a stop is to be sent
};

int32_t CueId(CueState& state, std::string_view name);
void BeginStep(CueState& state, const CueParams& params, int32_t step);
void Refill(CueState& state, const CueParams& params);   // the next step's budget
bool Admit(CueState& state);                      // false: over the limit, counted as cut
void Log(CueState& state, int32_t unit, int32_t cue, const float (&pos)[3]);
bool RowFits(const CueRow& row, std::string_view on, std::string_view unitClass, std::string_view weapon);
bool RowMatches(const CueRow& row, std::string_view on, std::string_view unitClass, std::string_view weapon, TeamRelation relation);
bool RowAdmit(CueState& state, const CueConfig& config, int32_t row);
// DS-000097: the cue starts or stops a unit's movement loop. The sound side holds the loop until its stop arrives, so
// no limit may drop it: a dropped stop left the loop running on a standing unit.
constexpr bool LoopEdge(std::string_view on) { return on == "move_start" || on == "move_stop"; }
// a mapped cue's place under its row's limits and the step's; a loop edge always passes and takes no one's place
bool Admitted(CueState& state, const CueConfig& config, int32_t row, std::string_view on);
bool BeamAdmit(CueState& state, const CueParams& params, int32_t weaponDef);
// the beam loop of one weapon def, from its last admitted impact (BeamAdmit): Start on the first, Stop once the stop
// delay has run since the last; call it on an admitted hit and again while it is on to catch the expiry
BeamCue BeamLaneStep(CueState& state, const CueParams& params, int32_t weaponDef);
bool MoveDue(const CueParams& params, int32_t id, int32_t step);   // this step's share of the units
bool MoveChanged(CueState& state, int32_t id, bool moving);        // true: send move_start or move_stop
bool LoopChanged(CueState& state, int32_t id, bool on);            // true: send the loop event
// one lane bit on or off; true: the bit changed (an unknown unit is a no-op). The build bit also drives loopOn.
bool LaneStep(CueState& state, int32_t id, uint8_t lane, bool on);
// the lane a bitmask sounds: a work lane (capture, reclaim, enhance, teleport) over build over active; the beam
// bit never suppresses. Returns a Lane kind number (0: none, never the beam's 7).
uint8_t TopLane(uint8_t bits);
// DS-000184: the unit loops that are on. Their start edges are over, so a sound manager that comes later (after a load, or
// a reload of the interface) asks for them here. By unit id (move, lane, barrel), then the beams by weapon.
struct LoopOn {
	enum class Kind : uint8_t { Move, Lane, Barrel, Beam };
	int32_t unit = -1;
	Kind kind = Kind::Move;
	uint8_t lane = 0;                // Kind::Lane: the Lane that sounds
	int32_t weapon = 0;              // Kind::Beam: the weapon def
};
std::vector<LoopOn> LoopsOn(CueState& state);
BarrelCue BarrelStep(CueState& state, int32_t id, bool tracking);  // start and stop of the barrel tracking sound
ChargeCue ChargeStep(CueState& state, int32_t id, float progress); // once per charge episode: first progress over 0 after a reset
// the original's motion-event sounds: climbing from the ground takes off, starting down lands, reaching the ground has
// landed; the first motion seen is silent
AirCue AirStep(CueState& state, int32_t id, AirMotion motion);
// a unit that opts in opens when one of its weapons takes a target and closes when none has one
OpenCue OpenStep(CueState& state, int32_t id, bool open);
// walked elmos since the last look: one footfall per stride, left foot first, alternating; none when stopped
FootCue FootStep(CueState& state, int32_t id, float walked);
// a projectile's water line: under starts -1 (not seen); the first look is silent
WaterCross WaterStep(int8_t& under, bool nowUnder);
// the extra cue a death raises over water (air_water_impact), else empty
std::string_view DeathWaterCue(const DeathFacts& facts);
// the one-shot a work lane's change raises (reclaim_start/stop, capture_stop, build_stop), else empty
std::string_view LaneChangeCue(uint8_t laneBit, bool on);
// the capture target's own cue from the capture rule (being_captured_start, _stop, _fail), else empty
std::string_view TargetCaptureCue(CaptureCue cue, float progress);
// the variant of a shot fired underwater by a weapon that opts in: the base with the water suffix, else the base
// a shot sounds its water fire: only a shooter in the water layer whose weapon opts in (DS-000105)
constexpr bool FiresUnderwater(bool waterLayer, bool optIn) { return waterLayer && optIn; }
std::string WaterVariant(std::string_view base, bool underwater, bool optIn);
uint8_t FuelStep(CueState& state, const CueParams& params, int32_t id, const FuelFacts& facts);   // FUEL_ bits
void FuelForget(CueState& state, int32_t id);                      // the unit has no fuel entry any more
CaptureCue CaptureStep(CueState& state, const CueParams& params, int32_t target, int32_t captor, float progress);
void CaptureEnd(CueState& state, int32_t target);                  // captured: no stall cue
// DS-000015: the target is leaving; the captor whose capture lane ends with it, or -1 when none or when that captor
// now captures another unit (captorTarget: the captor's current capture target, -1: none)
int32_t CaptureLeaver(const CueState& state, int32_t target, int32_t captorTarget);
LayerCue LayerStep(CueState& state, int32_t id, bool submerged);
// up: 1 up, 0 down, -1 gone; collapsed: why a down shield is down. The first state seen plays nothing.
ShieldCue ShieldStateStep(CueState& state, int32_t id, int up, bool collapsed);
bool ShieldHitAdmit(CueState& state, const CueParams& params, int32_t id);
// the audio side: is this cue held back at this camera height above the ground (cut 0: never)
bool ZoomHeld(float height, float cut);

} // namespace KT1::Core::Cues

#endif
