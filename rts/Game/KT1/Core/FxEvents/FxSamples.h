/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS family: what the family's synced system publishes for its draw systems (Host/Snapshot<T>, one per type),
// so no draw file includes a Sim/ header. Publisher: Rules/FxEvents; readers: Draw/Fx*, through DrawView::Snapshots<T>().
// Plain values only. No engine include.
//
// Def tables (WeaponFx, UnitDefFx, FeatureDefFx) are keyed by def id, filled and committed once at Start. Per-step samples
// are committed at each step's end. A draw system of the family therefore needs the fxevents system on.

#ifndef KT1_FX_SAMPLES_H
#define KT1_FX_SAMPLES_H

#include <cstdint>

#include "Game/KT1/Core/FxEvents/FxTypes.h"

namespace KT1::Core::Fx {

constexpr int32_t NAME_LEN = 24;     // DESIGN: longer class and variant names are cut
constexpr int32_t NANO_SOURCES = 6;  // PARITY: build-effect bones a builder's beams start from; the original's builders have at most six
constexpr int32_t BUILD_POINTS = 8;  // DESIGN: target piece points a weld zap picks from (gfx_build_fx.lua NewZap)
constexpr int32_t TRACK_FEET = 8;    // DESIGN: legs whose foot position is published
constexpr int32_t CONTRAIL_POINTS = 4;  // DESIGN: contrail pieces of one unit whose position is published
constexpr int32_t CHARGE_WEAPONS = 4;   // DESIGN: charged weapons of one unit whose barrel tip is published

// ---------------------------------------------------------------- def tables

// engine weapon types the effects tell apart (LuaUI/fx/muzzle.lua M.TYPES and M.NONE)
enum class WeaponType : uint8_t {
	Other, Cannon, EmgCannon, LaserCannon, BeamLaser, LightningCannon, MissileLauncher, StarburstLauncher, Flame, DGun,
	AircraftBomb, TorpedoLauncher, Shield, Melee
};

namespace WeaponFlag {
constexpr uint32_t Pooled = 1u << 0;          // customParams fx_pooled
constexpr uint32_t Charged = 1u << 1;         // shot_cost_energy > 0
constexpr uint32_t XlBeam = 1u << 2;          // beam of tier xl, or variant orbital
constexpr uint32_t Depth = 1u << 3;           // fx_class depth
constexpr uint32_t DeathWeapon = 1u << 4;     // fx_blast.lua DEATH_OF_WEAPON
constexpr uint32_t OwnedElsewhere = 1u << 5;  // fx_hit_owner strategic
constexpr uint32_t Gauss = 1u << 6;           // a naval rail gun of tier l or xl (gfx_criteria_fx.lua)
constexpr uint32_t MuzzleOff = 1u << 7;       // fx_muzzle 0
constexpr uint32_t MuzzleColour = 1u << 8;    // muzzleRgb is fx_muzzle_color
constexpr uint32_t BeamColour = 1u << 9;      // beamRgb is the weapon's visual colour
constexpr uint32_t Bomb = 1u << 10;           // fx_class bomb
constexpr uint32_t BallOff = 1u << 11;        // fx_hit_ball 0: no criteria flash and fire puffs at its hits
}

struct WeaponFx {
	char fxClass[NAME_LEN] = {0};
	char fxVariant[NAME_LEN] = {0};
	RosterKey look = NO_KEY;                  // the shot recipe's key (class, faction, tier, variant)
	WeaponType type = WeaponType::Other;
	Faction faction = Faction::Human;
	Tier tier = Tier::S;
	BlastClass blastClass = BlastClass::None;
	BlastFamily blastFamily = BlastFamily::None;
	uint32_t flags = 0;
	float damage = 0.0f;                      // default damage
	float damageAreaOfEffect = 0.0f, areaOfEffect = 0.0f;
	float muzzleRgb[3] = {0.0f, 0.0f, 0.0f};
	float beamRgb[3] = {0.0f, 0.0f, 0.0f};
	// camera shakes (kt1_hit_shake_*, kt1_fire_shake_*: reach in map units, max and min at the radius in strength units;
	// reach 0: none). They stack, as the original's weapon shakes do.
	float hitShakeReachMu = 0.0f, hitShakeMax = 0.0f, hitShakeMin = 0.0f, hitShakeTimeS = 0.0f;
	float fireShakeReachMu = 0.0f, fireShakeMax = 0.0f, fireShakeMin = 0.0f, fireShakeTimeS = 0.0f;
	float width = 0.0f;                       // fx_width: the shot ribbon's own start width, elmos (the original's
	                                          // per-weapon Thickness); 0: the recipe's class and tier width
};

namespace UnitDefFlag {
constexpr uint32_t Building = 1u << 0;
constexpr uint32_t Immobile = 1u << 1;
constexpr uint32_t CanFly = 1u << 2;
constexpr uint32_t CanMove = 1u << 3;
constexpr uint32_t Command = 1u << 4;
constexpr uint32_t Builder = 1u << 5;          // isBuilder or buildSpeed > 0
constexpr uint32_t CanCloak = 1u << 6;         // canCloak, int_cloak or int_cloak_param
constexpr uint32_t CloakByDef = 1u << 7;       // int_cloak 1
constexpr uint32_t Giant = 1u << 8;            // eco_tier 4
constexpr uint32_t TreadMarks = 1u << 9;       // pm_desc a_trail has tread_marks
constexpr uint32_t AnimatedDeath = 1u << 10;   // fx_criteria.lua ANIMATED
constexpr uint32_t Submarine = 1u << 11;       // supcom_submarine 1
constexpr uint32_t Contrail = 1u << 12;        // pm_desc a_trail lists contrail (the original: only units with contrail bones)
constexpr uint32_t FrigateCrest = 1u << 13;   // original KT1 tier-one frigate hulls, moving bow arc
constexpr uint32_t SurfaceHull = 1u << 14;    // a_loco=wake, including shallow-draft ships
constexpr uint32_t DestroyerCrest = 1u << 15; // Human T2 destroyer, moving bow arc
constexpr uint32_t SiteGrows = 1u << 16;      // SynUnitDef::SiteGrows
}

enum class Locomotion : uint8_t { Fixed, Treads, Wheels, Legs, Hover, Rotor };
enum class AmbientKind : uint8_t { None, Power, Extract, Jammer, Stealth, MusterGate, Radar };   // MusterGate and Radar are drawn by code, not by a recipe

struct UnitDefFx {
	char name[NAME_LEN] = {0};
	uint32_t flags = 0;
	float radius = 0.0f, height = 0.0f, speed = 0.0f;
	float buildDistance = 0.0f;
	int16_t xsize = 0, zsize = 0;              // engine squares
	Faction race = Faction::Human;       // the unit's own race; `faction` is the one whose effects it has
	Faction faction = Faction::Human;
	DeathKind deathKind = DeathKind::Mobile;
	AmbientKind ambient = AmbientKind::None;
	uint8_t ambientTier = 0;                   // of a generator or extractor: 1 to 3, 4 a hydrocarbon plant; 0: none
	uint8_t buildSlot = 0;                     // WVFX-BLD slot of the faction letter; 0: none
	// the movement descriptor (customParams pm_desc), for tracks
	Locomotion loco = Locomotion::Fixed;
	uint8_t legs = 0;
	uint8_t parts = 0;                         // nparts; 0: not given
	float descW = 0.0f, descL = 0.0f, descVmax = 0.0f, descGait = 1.0f, descStride = 0.0f;
	// the footfall camera shake (kt1_footfall_shake_*; reach 0: none)
	float footShakeReachMu = 0.0f, footShakeMax = 0.0f, footShakeTimeS = 0.0f, footShakeMin = 0.0f;
	// scripted death shakes (kt1_death_shake_<1|2>_reach/max/min/time; reach 0: none), stacked from the start of the death
	struct DeathShake { float reachMu = 0.0f, max = 0.0f, min = 0.0f, timeS = 0.0f, delayS = 0.0f; };     // delayS: after the death
	DeathShake deathShake[3];
};

namespace FeatureDefFlag {
constexpr uint32_t UnitWreck = 1u << 0;        // pm_unit_wreck 1
}

struct FeatureDefFx {
	uint32_t flags = 0;
	float radius = 0.0f, height = 0.0f;
	uint8_t treePoints = 0;                    // knockable_single 1, knockable_cluster 3, else 0
	uint8_t wreckLook = 0;                     // FactionTeamColor::Faction of a unit wreck's name; 0: none
};

// ---------------------------------------------------------------- per step

struct ShotSample {                            // keyed by projectile id: every weapon and piece projectile
	Vec3 pos, vel;                             // vel: elmos per step
	Vec3 launchPos;                          // exact creation point in world space, before projectile motion
	Vec3 preFramePos;                          // start of this draw interval, before movement
	Vec3 preFrameVelocity;                     // velocity at preFramePos, for the first prim sample
	int32_t weaponDef = -1;                    // -1: none (a piece)
	int32_t owner = -1, ownerAllyTeam = -1;
	SeenMask seen = 0;
	uint8_t piece = 0;
	bool operator==(const ShotSample&) const = default;
};

namespace UnitFlag {
constexpr uint16_t Active = 1u << 0;
constexpr uint16_t Cloaked = 1u << 1;          // the engine's cloak or rules param int_cloak
constexpr uint16_t BeingBuilt = 1u << 2;
constexpr uint16_t Carried = 1u << 3;
constexpr uint16_t SonarWorks = 1u << 4;       // a sonar that is on, built and not carried (12-053): it pulses
constexpr uint16_t InCloakField = 1u << 5;     // inside a live cloak field of its own army (12-006)
constexpr uint16_t NoFuel = 1u << 6;           // uses fuel and the tank is empty: no contrail
constexpr uint16_t FieldOff = 1u << 7;         // private jammer or stealth state, only for allied and full-view ambience
constexpr uint16_t ExtractorOff = 1u << 8;     // private production switch, independent of activation
constexpr uint16_t SelfStealth = 1u << 10;     // an installed upgrade's own stealth works, and no cloak upgrade replaced it
constexpr uint16_t Surfacing = 1u << 9;        // a submarine on its ordered way up; false for a seabed-driven depth change
constexpr uint16_t Dead = 1u << 11;            // killed, its hull still there for the death animation or the sinking
}

struct UnitFxSample {                          // keyed by unit id: every unit
	Vec3 pos, vel, front;
	float health = 0.0f, maxHealth = 0.0f, build = 1.0f;
	float radius = 0.0f, height = 0.0f;
	uint16_t flags = 0;
	uint8_t facing = 0;
	bool operator==(const UnitFxSample&) const = default;
};

// One slot per external rider only while it is boarding. The snapshot serial identifies the rider.
struct BoardingSample {
	int32_t host = -1;
	uint32_t hostSerial = 0;
	Vec3 offset;   // from the transport origin to the assigned attachment in world axes
};

// Latest placed wreck for a source unit. Never use the recycled unit id alone.
struct PlacedWreckSample {
	int32_t deathStep = -1, feature = -1;
	uint32_t serial = 0;
};

struct FeatureFxSample {                       // keyed by feature id: plants and unit wrecks only
	Vec3 pos;
	float rotX = 0.0f, rotZ = 0.0f;            // radians
	int32_t defId = -1;
	uint8_t canIgnite = 1;                     // feature rules param plant_can_ignite (absent: yes)
	uint8_t burning = 0;                       // accepted plant fire, independent of any blast
};

enum class BuildWork : uint8_t { Build, Repair, Reclaim, Capture };

struct BuildSample {                           // keyed by builder unit id: builders at work
	BuildWork kind = BuildWork::Build;
	uint8_t targetIsFeature = 0;
	uint8_t builderMoving = 0;
	uint8_t points = 0;                        // entries used of targetPieces
	int32_t target = -1;
	uint8_t moreSources = 0;                   // entries used of more
	uint8_t targetHull = 0;                    // the target is a ship: narrow, a hit point strays towards its middle only
	Vec3 source;                               // the first nano piece, else near the builder's top
	Vec3 more[NANO_SOURCES - 1];               // the other nano pieces: a beam from each
	Vec3 targetMid;
	float targetBase = 0.0f, targetRadius = 0.0f, targetHeight = 0.0f, targetBuild = 1.0f;
	Vec3 targetPieces[BUILD_POINTS];           // a spread of the target's piece positions
};

struct TrackSample {                           // keyed by unit id: legged units
	uint8_t feet = 0;
	float footX[TRACK_FEET] = {}, footZ[TRACK_FEET] = {};
};

struct MuzzleSample {                          // keyed by unit id: units with a charged weapon (the charge glows)
	uint8_t count = 0;                         // entries used
	uint8_t weapon[CHARGE_WEAPONS] = {};       // the weapon number, from 1
	Vec3 muzzle[CHARGE_WEAPONS];               // its barrel tip
};

struct ContrailSample {                        // keyed by unit id: flying units with contrail pieces
	uint8_t count = 0;                         // entries used
	Vec3 point[CONTRAIL_POINTS];               // each contrail piece, in the world
};

} // namespace KT1::Core::Fx

#endif
