/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitFx: the effect logic as gfx_unit_fx.lua has it (LUA-FREE D03). UnitFxState.h's functions cannot say which
// switches are closed, ask the budget, count, find a unit again or ask what the viewer sees, so each has an overload here
// that takes an Env; the ones of UnitFxState.h call it with every switch open and nothing to ask. Engine-free.
// "step" below is the sim step of Frame::time (the Lua's game frame); `time.now` is the birth time of what is emitted.

#ifndef KT1_UNIT_FX_LOGIC_H
#define KT1_UNIT_FX_LOGIC_H

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "Game/KT1/Core/Commander/Carrier.h"
#include "Game/KT1/Core/MeshDissolve/MeshDissolve.h"
#include "Game/KT1/Draw/Decals/DecalRequest.h"
#include "Game/KT1/Draw/FxCommon/FxView.h"
#include "Game/KT1/Draw/UnitFx/UnitFxBook.h"

namespace KT1::UnitFx {

// ---------------------------------------------------------------- the switches

enum class Why : uint8_t { Open, EffectsOff, Switch, Guard };             // why an optional effect does not start (U.Gate)
enum class Gate : uint8_t { Damage, Foot, Abilities, Ambient, Decals, Trees, Count };
struct Gates {
	std::array<Why, static_cast<size_t>(Gate::Count)> why{};              // default: all open
	Why Of(Gate g) const { return why[static_cast<size_t>(g)]; }
	bool Open(Gate g) const { return Of(g) == Why::Open; }
	// Only damage and economy indicators on models have a reduced mode under the frame guard.
	bool Indicators(Gate g) const { return Open(g) || (Of(g) == Why::Guard && (g == Gate::Damage || g == Gate::Ambient)); }
};
Why WhyNot(const KT1::FxDraw::SwitchState& state);

// ---------------------------------------------------------------- counters (the Lua's stats)

enum class Skip : uint8_t { Guard, Switch, EffectsOff, Cap, Budget, Far, Los, Cloak, Count };
// Opt-in dev scenes only. Count pulses around admission and particle births around the whole recipe.
struct AmbientLane {
	int32_t unit = -1;
	uint32_t serial = 0, eligible = 0, admitted = 0, actual = 0;
	int32_t first = -1, last = -1;
};
struct AmbientTrace {
	std::vector<AmbientLane> lanes;
	const uint32_t* (*identity)(int32_t unit) = nullptr;   // nullptr result: no longer readable
	AmbientLane* Get(int32_t unit, bool reset = false);
};
struct Counters {
	uint32_t units = 0, smoke = 0, fire = 0, sparks = 0, glows = 0, bursts = 0, wreck = 0, foot = 0, footUnits = 0,
		charges = 0, chargeMotes = 0, departs = 0, arrivals = 0, lines = 0, sacrifices = 0, remnants = 0, ambUnits = 0,
		ambient = 0, craters = 0, craterWater = 0, craterAir = 0, crashes = 0, trail = 0, unitWrecks = 0, chargeGlows = 0,
		chargeFires = 0, dotTicks = 0, chargedHits = 0, xlBeamHits = 0, pieceTrail = 0, wreckTrail = 0, contrail = 0, exhaust = 0,
		treesLit = 0, treeFire = 0, charred = 0;
	std::array<uint32_t, static_cast<size_t>(Skip::Count)> skipped{};
	uint32_t moveDust = 0, moveSpray = 0, moveFoam = 0, moveBow = 0, moveRipple = 0, moveBubble = 0, moveCatchup = 0;
	AmbientTrace trace;
};

// ---------------------------------------------------------------- what is asked of the caller

struct UnitNow {                          // a unit as it is now (Spring.GetUnitPosition and its def)
	Vec3 pos;
	Core::Fx::Faction faction = Core::Fx::Faction::Human;
	float size = 1.0f;                    // the recipe size factor (UnitSize)
	float radius = 0.0f, height = 0.0f;   // of its def
	float dist = 0.0f;                    // camera distance
	bool icon = false;
	bool visible = false;                 // in the local ally team's sight, or a full view
	Core::Fx::Faction commander = Core::Fx::Faction::Human;   // only for TELE, never replaces the sampled faction
	Core::Fx::Faction TeleportFaction() const {
		return visible && faction == Core::Fx::Faction::Human ? commander : faction;
	}
};
struct ChargeLook { float size = 0.0f; KT1::FxDraw::Rgb colour; };   // a weapon's own charge glow: at full charge, elmos
struct PlantNow { Vec3 pos; float rotX = 0.0f, rotZ = 0.0f, radius = 0.0f, dist = 0.0f; };

constexpr int32_t EXHAUST_IDLE = 1, EXHAUST_CRUISE = 2, FLIGHT_BANK = 4;

struct World {                            // every pointer may be null: the default of each is beside it
	void* ctx = nullptr;
	bool (*admit)(void* ctx, Core::Fx::Priority priority) = nullptr;                     // every request admitted
	bool (*unit)(void* ctx, int32_t unit, UnitNow& out) = nullptr;                       // unknown: the stored place
	bool (*muzzle)(void* ctx, int32_t unit, int32_t weapon, Vec3& out) = nullptr;        // the stored muzzle
	bool (*bone)(void* ctx, int32_t unit, int32_t pick, Vec3& out) = nullptr;            // a spot about the body
	// the exhaust bones the def lists (customParams fx_exhaust_bones): returns how many; with 0 <= index < count fills `out` and
	// `flags` (EXHAUST_IDLE, EXHAUST_CRUISE: when the original beams from that bone); null or 0: none listed
	int32_t (*exhaust)(void* ctx, int32_t unit, int32_t index, Vec3& out, int32_t& flags) = nullptr;
	Core::Fx::Tier (*weaponTier)(void* ctx, int32_t unit, int32_t weapon) = nullptr;     // S
	int32_t (*nozzles)(void* ctx, int32_t unit, Vec3 (&out)[2]) = nullptr;               // the model's main engine outlets now: 0 to 2
	// the weapon's own glow while it charges; false: this weapon shows none; null: every charge glows by config and faction
	bool (*charge)(void* ctx, int32_t unit, int32_t weapon, ChargeLook& out) = nullptr;
	bool (*seen)(void* ctx, const Vec3& at) = nullptr;                                   // only with a full view
	float (*ground)(void* ctx, float x, float z) = nullptr;                              // 0
	bool (*plant)(void* ctx, int32_t feature, PlantNow& out) = nullptr;                  // the stored place
	std::string_view (*biomeAt)(void* ctx, const Vec3& at) = nullptr;                    // the map's biome
};

struct Env {
	const Book* book = nullptr;           // required
	World world;
	Gates gates;
	Counters* counters = nullptr;
	Vec3 camera;
	Core::MeshDissolve::WidthRow viewWidth;   // width of the view at a point's depth, map units
	bool viewWidthKnown = false;          // no: LOD cutoffs go by camera distance
	int32_t allyTeam = -1;                // the local one; -1: only a full view sees by a seen mask
	std::string_view biome = "meadow";
	std::span<const std::string> scars;   // the biome's scorch textures; empty: no burn or char marks
	bool criteriaDeaths = false;          // the criteria effects mark deaths (no crater of a death, no char under a wreck)
	bool fullOpen = true, anyOpen = true; // the zoom gates
};

struct MarkWant { int32_t ring = -1; KT1::FxDecals::DecalRequest request; };   // ring: its entry in UnitFxState::craters
struct DecalOut { std::vector<MarkWant> wanted; std::vector<int32_t> removed; };  // removed: engine handles to remove

struct Walker { int32_t unit = -1, step = 0; };
struct Walkers { std::vector<Walker> list; int32_t counted = 0; };           // units that raised dust, and the last count

// ---------------------------------------------------------------- damage, lingering smoke, ambience

float UnitSize(const UnitFxConfig& c, const Core::Fx::UnitDefFx& def);       // SizeFactor, larger for structures
// the damage effect's plays and size by footprint volume, as the original: over 10 U^3 two at 1.5, over 20 three at 2.0;
// a def with no footprint keeps one play at UnitSize
struct DamageLook { int32_t plays = 1; float size = 1.0f; };
DamageLook DamageLookOf(const UnitFxConfig& c, const Core::Fx::UnitDefFx& def);
void ClearDamaged(UnitFxState& s);
void PollDamage(UnitFxState& s, const Frame& f, const Env& e, std::span<const SeenUnit> units);
void EmitDamage(UnitFxState& s, const Frame& f, const Env& e);
// wakes, ripples, bubbles, spray and dust of the seen units that move on or under water or over land (UnitFxMove.cpp)
void EmitMovement(UnitFxState& s, const Frame& f, const Env& e, std::span<const SeenUnit> seen, int32_t drawnStep,
	float drawFraction = 0.0f);
// the glow some Grey and Hadean hover units keep on the ground or water under them, at rest and moving (M014)
void EmitHoverGlow(UnitFxState& s, const Frame& f, const Env& e, std::span<const SeenUnit> seen, float drawAge = 0.0f);
// a unit died
void UnitGone(UnitFxState& s, int32_t unit);     // its smoke ends; the wreck has its own (SmokeWreck)
void EmitLingering(UnitFxState& s, const Frame& f, const Env& e);
void PollAmbient(UnitFxState& s, const Frame& f, const Env& e, std::span<const SeenUnit> structures);
// `structures`: ascending unit id, as the last PollAmbient saw them
void EmitAmbient(UnitFxState& s, const Frame& f, const Env& e, std::span<const SeenUnit> structures);

// ---------------------------------------------------------------- abilities, charges, ticks

void OnTeleport(UnitFxState& s, const Frame& f, const Env& e, const Core::Fx::Teleport& m, Core::Fx::Faction faction,
	bool allied);
void EmitTeleports(UnitFxState& s, const Frame& f, const Env& e);
void OnSacrifice(UnitFxState& s, const Frame& f, const Env& e, const Core::Fx::Sacrifice& m, bool seen);
void OnRemnant(UnitFxState& s, const Frame& f, const Env& e, const Core::Fx::Remnant& m);
void OnCrash(UnitFxState& s, const Frame& f, const Env& e, const Core::Fx::Crash& m);
void EmitFalling(UnitFxState& s, const Frame& f, const Env& e);
void OnCharge(UnitFxState& s, const Frame& f, const Core::TimedRules::ChargeProgress& m, const Vec3& muzzle);
void OnChargeFired(UnitFxState& s, const Frame& f, const Env& e, const Core::TimedRules::ChargeFired& m);
void EmitCharges(UnitFxState& s, const Frame& f, const Env& e);
void OnDotTick(UnitFxState& s, const Frame& f, const Env& e, const Core::Damage::DotTick& m, const Vec3& at);
float ChargeSize(const ChargeGlowLook& c, float progress, Core::Fx::Tier tier);
float ChargeFade(const ChargeGlowLook& c, float stoppedFor);                  // seconds without a new progress

// ---------------------------------------------------------------- footfalls, trails, blasts, plants, wrecks

void Footfall(UnitFxState& s, const Frame& f, const Env& e, Walkers& walkers, int32_t unit, const Vec3& foot, float groundY,
	Core::Fx::SizeBucket size, int32_t legs, int32_t step);
// the same without a unit: no walker cap, the dust colour given
void Footfall(UnitFxState& s, const Frame& f, const Env& e, const Vec3& foot, float groundY, Core::Fx::SizeBucket size,
	int32_t legs, int32_t step, const float biomeRgb[3]);
void CountWalkers(Walkers& walkers, const Frame& f, Counters* counters);
// ids: the projectile ids of `pieces`, same order
void EmitPieceTrails(UnitFxState& s, const Frame& f, const Env& e, std::span<const Core::Fx::ShotSample> pieces,
	std::span<const int32_t> ids);
void EmitWreckTrails(UnitFxState& s, const Frame& f, const Env& e, std::span<const Core::Fx::FeatureFxSample> wrecks);
void EmitContrails(UnitFxState& s, const Frame& f, const Env& e, std::span<const SeenUnit> aircraft);
void EmitExhaust(UnitFxState& s, const Frame& f, const Env& e, std::span<const SeenUnit> aircraft, float socketAge = 0.0f);     // 03-006
void OnPlantFire(UnitFxState& s, const Frame& f, const Env& e, const BurnCandidate& p);
void OnBlast(UnitFxState& s, const Frame& f, const Env& e, const BlastIn& in, std::span<const BurnCandidate> plants,
	DecalOut& out);
void ExpireCraters(UnitFxState& s, const Frame& f, DecalOut& out);
void EmitTrees(UnitFxState& s, const Frame& f, const Env& e, DecalOut& out);
// No fresh puffs after the source disappears or leaves sight. Already emitted particles finish normally.
enum class WreckSight : uint8_t { Lost, Hidden, Shown };
template<class Sight>
void RetireWreckSmoke(UnitFxState& s, const Sight& sight) {
	std::erase_if(s.lingering, [&](const Lingering& spot) {
		return spot.feature >= 0 && sight(spot.feature, spot.serial) != WreckSight::Shown;
	});
}
void SmokeWreck(UnitFxState& s, const Frame& f, const Env& e, int32_t feature, const Vec3& pos, float radius, float height,
	Core::Fx::Faction faction, uint32_t serial = 0);     // a new unit wreck starts to smoke
void OnUnitWreck(UnitFxState& s, const Frame& f, const Env& e, const Vec3& pos, float radius, DecalOut& out);
void FeatureGone(UnitFxState& s, int32_t feature);
// a burnt patch of the biome: size as a decal's, elmos; life in seconds
void ScorchGround(UnitFxState& s, const Frame& f, const Env& e, const Vec3& at, float size, float alpha, float life, DecalOut& out);
// the dust, spray and scorch under a carrier ship's engines (UnitFxCarrier.cpp), once a step
struct CarrierSeen { int32_t unit = -1; float height = 0.0f; bool marked = false; };
void EmitCarrier(UnitFxState& s, const Frame& f, const Env& e, const Core::Commander::Carrier& c, CarrierSeen& seen, DecalOut& out);
float IgniteReach(const UnitFxConfig& c, Core::Fx::BlastClass cls);   // plants this near a blast catch fire; 0: none
Core::Fx::BlastClass BlastClassOf(std::string_view name);             // a class's Lua name; None: unknown

} // namespace KT1::UnitFx

#endif
