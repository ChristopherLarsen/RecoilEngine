/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks core: the plain records and the world the rule reads and writes (eco_wrecks.lua; REQ ECO-009, ORD-014).
// No engine include.
#ifndef KT1_CORE_WRECKS_TYPES_H
#define KT1_CORE_WRECKS_TYPES_H

#include "Game/KT1/Core/OffMap/OffMapCore.h"
#include "Game/KT1/Core/Wrecks/DeathTiming.h"
#include "Game/KT1/Core/Wrecks/DeathVariants.h"

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace KT1::Core::Wrecks {

constexpr int NONE = -1;                 // DESIGN: no feature, no def, no unit
constexpr float TICK_SECONDS = 0.1f;     // REQ CMB-008: a death-to-wreck tick (eco_wrecks.lua TICK_S)

// what a death comes to; the check column wreck_none holds the number
enum class Outcome : uint8_t {
	Pending,               // a wreck waits for its step
	Held,                  // REQ ORD-014 R2: placed at the transport's contact
	NoFeature,             // no values, or no wreck feature
	Removed,               // capture, upgrade or test
	LeavesFalse,
	Overkill,
	HalfBuilt,
	UnfinishedStructure,   // or in its factory
	UnfinishedGiant,
	Cargo,                 // REQ ORD-014 R3, R4: the cargo rule leaves none
};

// eco_wrecks.lua's words for an outcome with no wreck; nullptr: it has a wreck, or the words are the cargo rule's
const char* Reason(Outcome outcome);

// what a unit def says, read once as eco_wrecks.lua reads it at load
struct DefFacts {
	bool leaves = false;       // has an economy profile and eco_leaves_wreck is not "0"
	bool structure = false;    // cannot move
	bool blastsAfterAnim = false;   // Timing::BlastsAfterAnim: a building whose blast and wreck follow its death animation
	bool ship = false;         // REQ ECO-009 R6: surface ship or submarine
	bool naval = false;        // Timing::Naval: its death animation plays only over water
	bool ownModel = false;     // its wreck is drawn with its own model (it may lie as the death left it)
	float tier = 1;            // DESIGN: eco_tier, 1 when absent
	// PARITY: a death script of the unit's own hands the wreck a fixed overkill share, whatever the hit was (units.nx2:URL0402_script.lua:244,
	// XRL0403_script.lua:294); ashore: only where it does not die in water (URS0201_script.lua:129-160)
	std::optional<float> overkill, overkillAshore;
	std::optional<float> massFactor, energyFactor, healthFactor;   // the unit's own (REQ ECO-009 R2 to R4)
	std::optional<float> deathDelay;                               // customParams.death_delay, s
	float deathAnimS = 0;      // death-wreck-timing: customParams.death_anim_s, the death animation length in s (0: none)
	float deathLandS = 0;      // customParams.death_land_s: a naval unit killed ashore
	Timing::FloorTouch floorTouch;   // when that animation brings the hull to the sea floor
	DeathVariants::List deathVariants;   // customParams.death_variants: the animations it dies by, one drawn each time; empty: death_anim_s alone
	float sinkScale = 0;       // death-wreck-timing: its size for the sinking time (Timing::SinkScale; 0: unknown, the ship_s value is used)
	int wreck = NONE;          // the wreck's feature def
};

// a unit def's cost: not kept with the facts, since the engine rewrites it in a running game (the nocost cheat)
struct Cost {
	float metal = 0, energy = 0;
};

// the active values, handed in as the Lua reads them at each death (GG.Eco.values.eco, GG.Cmb.values.cmb)
struct Values {
	bool eco = false;                      // GG.Eco.values is there
	float massFactor = 0, energyFactor = 0, healthFactor = 0, overkillLimit = 0, minBuilt = 0, delay = 0;
	std::optional<float> waterFactor;      // absent: 1, as the Lua's `and or`
	std::vector<float> tierFactor;         // by tier from 1
	std::optional<float> landDeathDelay;   // GG.Cmb.values.cmb.death_delay alone
	std::optional<float> deathDelay;       // the combat values' death_delay (live, else cmb_values.lua)
	std::optional<float> deathTicks;       // land_death_to_wreck_ticks
	std::optional<float> shipDelay;        // ship_death_to_wreck_s
};

// fixed for a game (or a Lua reload)
struct Settings {
	int stepsPerSecond = 1;    // DESIGN: set by the adapter from the sim rate
	bool rateFix = true;       // DESIGN: mod option lua_rate_fix (an old wreck is looked at once a period)
	float damageScale = 1;     // DESIGN: share of an explosion's damage a wreck takes (wreck_values.lua)
	float poseHold = 0;        // s a posed wreck is turned back every step
	float posePeriod = 0;      // s between the looks after that
	int maxWrecks = 0;         // port 02-041: the most wrecks lying at once; 0: no cap
};

struct UnitFacts {
	bool exists = false;
	float health = 0, maxHealth = 0, progress = 1;
	float baseHealth = 0;      // the def's own maximum, without veterancy or enhancements; 0: maxHealth
	float x = 0, y = 0, z = 0;
	int heading = 0;
	bool airborne = false;
	bool crashing = false;     // it was shot down and has just reached the ground
	bool sinks = false;        // Timing::Sinks, as the unit script asks for its hull
	bool wet = false;          // Timing::Wet: its wreck keeps less
};

struct FeatureFacts {
	bool valid = false;
	float health = 0;
	float metal = 0, maxMetal = 0, energy = 0, maxEnergy = 0;
	float maxHealth = 0;
};

using Angles = std::array<float, 3>;   // pitch, yaw, roll

// one wreck decided at a death
struct Wreck {
	float dryMetal = 0, dryEnergy = 0, health = 0;
	float metal = 0, energy = 0;          // after the water factor of its place
	float x = 0, z = 0;
	float y = 0;                          // the unit's own height, used when keepY
	float overkill = 0;
	bool water = false;
	bool keepY = false;                   // a half-built unit, or a building in water: its wreck stays at the unit's height, as in the original
	int heading = 0, def = NONE, unit = NONE;
	int at = 0;                           // the step it appears
	int32_t fxDeathStep = -1;             // transient visual association only. No active plumes survive a restore.
};

// what ord_cargo_death.lua says of a dying unit (REQ ORD-014)
struct Cargo {
	enum class Kind : uint8_t { Absent, None, Hold, At, Plain };   // Plain: cargo with nothing said (its delay still)
	Kind kind = Kind::Absent;
	float x = 0, z = 0;    // At: REQ ORD-014 R7
};

struct Death {
	int unit = NONE, def = NONE, frame = 0;
	bool noWreck = false;      // GG.Eco.noWreck[unit]
	bool inFactory = false;    // GG.Eco.factoryOf[unit]
	bool noOverkill = false;   // GG.Wrecks.noOverkill[unit]: reclaimed to the end
	Cargo cargo;
};

struct Result {
	Outcome outcome = Outcome::NoFeature;
	bool airborne = false;         // killed in flight, or shot down
	bool sinks = false;
	bool usedNoOverkill = false;   // the mark was consumed: the caller clears its own
	Wreck wreck;                   // Pending and Held
};

struct Hit {
	bool set = false;
	float before = 0, damage = 0;
};

// the creation fed to the engine
struct Creation {
	int unit = NONE, def = NONE;
	float x = 0, y = 0, z = 0;
	int heading = 0;
	bool afloat = false;                  // over the ground, and to stay there
};

// what Lua says of one posed wreck (GG.WreckPose, GG.WreckPhysics.Moving)
struct PoseNow {
	bool has = false, moving = false;
	Angles angles{};
};

// the pose a death animation ended in (GG.DeathPose)
struct DeathPose {
	bool has = false;
	float rx = 0, rz = 0;
};

// the world: what the rule reads, and the writes it makes (in check mode the adapter's writes only report)
class World {
public:
	virtual ~World() = default;
	virtual UnitFacts Unit(int unit) = 0;
	virtual std::optional<OffMap::Rect> ReturnBounds(int /*unit*/) { return std::nullopt; }
	virtual Cost UnitCost(int def) = 0;                            // as the def has it now
	virtual Cost AddedCost(int /*unit*/) { return {}; }            // what upgrades added to this unit
	virtual float Ground(float x, float z) = 0;
	virtual float Random() { return 0.5f; }                        // a synchronised draw, 0 to 1; DESIGN: the middle where none may be made
	virtual DeathVariants::Draw DeathDraw(int /*unit*/) { return {}; }   // which death animation, how fast; the unit script asks for the same
	virtual FeatureFacts Feature(int feature) = 0;
	virtual int Make(const Creation& creation) = 0;                // NONE: not made
	virtual void Block(int feature, const Creation& creation) = 0; // movement as the def says; no projectiles, no rays
	virtual Angles Rotation(int feature) = 0;
	virtual void Lay(int feature, int unit, const Angles& angles) = 0;   // under move control, turned to the pose
	virtual void Keep(int feature, const Angles& angles) = 0;      // turned back to its pose
	virtual void Finish(int feature, const Wreck& wreck) = 0;      // health, then resources and their maxima
	virtual void Shrink(int feature, float metal, float energy, float maxMetal, float maxEnergy) = 0;
	virtual void Remove(int /*feature*/) {}                        // evicted by the cap
};

} // namespace KT1::Core::Wrecks

#endif
