/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: plants that fall, sink and break up (map_plants.lua, REQ MAP-002): what the rule keeps, and its draws. No engine include.

#ifndef KT1_CORE_PLANTFALL_STATE_H
#define KT1_CORE_PLANTFALL_STATE_H

#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/Common/Rate.h"

namespace KT1::Core::PlantFall {

constexpr uint32_t SAVE_VERSION = 7;   // 2: fire (MAP-002 v7 R5a/R5b); 3: felling (R3b); 4: motor fall swing (16-053); 5: sway (20-002); 6: blockShots; 7: no depth in a def   // DESIGN: the save's format

enum KindCode : int32_t { SINGLE = 1, CLUSTER = 2 };   // DESIGN: codes
enum DamageKind : int32_t { OTHER = 0, FORCE = 1, FIRE = 2, NUKE = 3 };   // R5a: by the weapon's damage_type

// MAP-002 R4, port 02-053: a split keeps the cluster's natural reclaim multiplier, damage and work already taken.
struct ClusterYield {
	float scale;
	float left;
	void Apply(float& maximum, float& remaining) const {
		maximum *= scale;
		remaining = maximum * left;
	}
};
ClusterYield InheritYield(float mass, float energy, float maximumMass, float maximumEnergy, float reclaimLeft);

struct Def {
	int32_t kind = 0;
	std::string biome;
	template<class A> void Walk(A& a) { a(kind, biome); }
};
constexpr float FALL_STEP_S = 0.1f;   // PARITY: the original fall motor steps once per 10 Hz tick
struct Values {                        // steps and elmos; the ranges in seconds
	float sinkLow = 0, sinkHigh = 0, fireLow = 0, fireHigh = 0, remove = 0;   // remove: steps
	float spread = 0, depth = 0, tip = 0, stepsPerSecond = 1;
	int32_t singles = 0, sinkEvery = 1;
	float damageIgnite = 0, fireIgnite = 0, nukeIgnite = 0, burningCap = 0, burnLow = 0, burnHigh = 0;   // R5a; burn time in seconds (OPEN-M7)
	float fellFraction = 0, fellChance = 0, fellFarSq = 0, deathFellRadius = 0;   // R3b: prop.splash_fell_*, prop.death_fell_radius_default
	float accel = 0.1f, spring = 0.5f, damp = 0.5f, uproot = 0.1f;   // PARITY: the original fall motor (accel, spring, damp, uproot), per FALL_STEP_S
	int32_t blockShots = 0;            // R7's one setting (config standing_block_shots): 0 shots pass standing plants, as in the original; 1 they stop there
	template<class A> void Walk(A& a) { a(sinkLow, sinkHigh, fireLow, fireHigh, remove, spread, depth, tip, stepsPerSecond, singles, sinkEvery,
		damageIgnite, fireIgnite, nukeIgnite, burningCap, burnLow, burnHigh, fellFraction, fellChance, fellFarSq, deathFellRadius, accel, spring, damp, uproot, blockShots); }
};
struct Fall {                          // 16-053: a plant's swing about its base
	float fallAngle = 0;               // radians from upright
	float angVel = 0;
	float fallDir = 0;                 // yaw of the fall in the XZ plane
	bool broken = false;
	bool hit = false;                  // a whack has chosen the direction
	template<class A> void Walk(A& a) { a(fallAngle, angVel, fallDir, broken, hit); }
};
struct Fallen {
	int32_t at = 0, sinkAt = 0, noFireAt = 0, goneAt = 0;
	float y0 = 0, dy = 0, ux = 0, uz = 0;
	bool noFire = false;
	Fall fall;
	bool flat = false;                 // 16-053: lying at HALFPI, the sink may start
	float sinkY0 = 0;                  // 16-053: the lifted base the sink counts down from
	template<class A> void Walk(A& a) { a(at, sinkAt, noFireAt, goneAt, y0, dy, ux, uz, noFire, fall, flat, sinkY0); }
};
struct Biome {
	std::string name;
	std::vector<int32_t> defs;
	template<class A> void Walk(A& a) { a(name, defs); }
};
struct State {
	Values values;
	std::map<int32_t, Def> defs;
	std::vector<Biome> singlesOf;      // the single plants of each, in their list's order
	std::vector<int32_t> anySingles;
	std::map<int32_t, Fallen> fallen;
	std::map<int32_t, Fall> swaying;     // 20-002: standing plants swinging back upright, not broken
	std::vector<int32_t> sinking;      // in the order of falling
	std::vector<int32_t> toBreak;      // clusters that took damage (R3)
	int32_t fell = 0, broken = 0;
	std::map<int32_t, int32_t> burning;   // R5a: from ignition until removed; the step its fire ends, 0 once ended
	float lastFellX = 0, lastFellZ = 0;   // R3b: the last impact that felled, map-wide; the map origin before any
	uint32_t fellDraws = 0;               // R3b: felling-chance draws so far (their own stream: FellDraw)
	template<class A> void Walk(A& a) { a(values, defs, singlesOf, anySingles, fallen, swaying, sinking, toBreak, fell, broken, burning, lastFellX, lastFellZ, fellDraws); }
	void Forget(int32_t feature);
	Fall TakeSway(int32_t feature);
	const Def* DefOf(int32_t def) const;
	void SetSingles(const std::string& biome, std::vector<int32_t> list);   // handed again, it takes the old one's place
	const std::vector<int32_t>& Singles(const std::string& biome) const;   // a cluster's
};

// MAP-002 v8 R7: which sweeps meet a plant. PARITY: the original's shot and beam sweeps gather units and entities only, never a prop
// (Projectile::CheckCollision and the beam's sweep, through COGrid's line query), so neither a standing single plant nor a cluster
// stops one, and proptree's OnCollisionCheck is never asked. A blast finds plants by its area, not by these.
// blockShots (LATER.md trees-block-shots, owner 2026-12-22; off for now): a standing plant or cluster stops shots and rays; a fallen one never does.
struct Meets {
	bool movers = false, shots = false, rays = false;
};
constexpr Meets MeetsOf(bool fallen, bool blockShots) {
	const bool stops = blockShots && !fallen;
	return {false, stops, stops};
}

// A probe also finds features whose model radius intersects its circle.
// Only a stem inside the mover's footprint is a direct contact.
inline bool StemWithin(float dx, float dz, float reach) {
	return dx * dx + dz * dz <= reach * reach;
}

// A cluster is touched where one of its trees stands, however far that is from its middle.
struct Stem { float x = 0, z = 0; };
inline bool AnyStemWithin(const std::vector<Stem>& stems, float x, float z, float reach) {
	for (const Stem& s : stems)
		if (StemWithin(s.x - x, s.z - z, reach)) return true;
	return false;
}

// PARITY:Sim.cpp:26720-26728, CUnitMotion.cpp:2377-2383 how deep a mover's own box, facing (fx, fz), reaches over a single tree at
// (dx, dz) from its centre, elmos; 0 or less: it does not touch it (parity row MO13a)
inline constexpr float TREE_HALF = 0.4f;   // PARITY:env.nx2 104 of 109 single trees: SizeX and SizeZ 0.1 map units
inline float BodyOverTree(float dx, float dz, float fx, float fz, float halfWide, float halfLong) {
	const float across = std::fabs(dx * fz - dz * fx), along = std::fabs(dx * fx + dz * fz);
	return std::fmin(halfWide + TREE_HALF - across, halfLong + TREE_HALF - along);
}

// 02-049/055: numbered copies of a named piece share a child prop definition.
std::string UnnumberedPiece(const std::string& name);

float Draw(int32_t feature, float salt, float low, float high);   // from the feature id: no random generator
// How high the base of a sinking plant stands at step f: from top down by depth at an even rate, whatever the plant's size. PARITY:
// lua/proptree.lua:165, 168 SinkAway(-0.1), removed 100 ticks later; faf-re moho/entity/MotorSinkAway.cpp:284-289 moves it by the
// number x 0.1 map units a tick: 8 elmos in 10 s
inline float SinkY(float top, float depth, int32_t f, int32_t sinkAt, int32_t goneAt) {
	return top - depth * static_cast<float>(f - sinkAt) / static_cast<float>(goneAt - sinkAt);
}
float FellDraw(uint32_t n);   // R3b: the n-th felling draw in [0, 1): an integer hash, so the game's random generator is not drawn
void Direction(float fx, float fz, float x, float z, int32_t feature, float& ux, float& uz);   // away from (x, z)
void Whack(Fall& f, float nx, float nz, float force, bool breakFlag, float dir);   // dir = the caller's atan2(nx, nz)   // 16-053: a hit sets the way and kicks the swing
void StepFall(Fall& f, const Values& v);                                // 16-053: one sim tick of the swing
bool Settled(const Fall& f);
// 20-002: a push on a standing plant: below uprootAt (the swing speed after the kick, radians a tick) it bends and the spring
// brings it back (true: still standing); at or above, it is uprooted (false: the caller fells it) and f is left unchanged.
bool Push(Fall& f, float nx, float nz, float force, float dir, float uprootAt);                                            // 20-002: upright and still, close enough to stop swaying
// recheck 02-043: the plant's up vector at swing angle a toward heading d, from the caller's engine trig (sin/cos of a and d)
void TiltUp(float sinA, float cosA, float sinD, float cosD, float& x, float& y, float& z);

} // namespace KT1::Core::PlantFall

#endif
