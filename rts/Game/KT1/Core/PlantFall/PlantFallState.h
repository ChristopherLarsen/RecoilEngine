/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: plants that fall, sink and break up (map_plants.lua, REQ MAP-002): what the rule keeps, and its draws. No engine include.

#ifndef KT1_CORE_PLANTFALL_STATE_H
#define KT1_CORE_PLANTFALL_STATE_H

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace KT1::Core::PlantFall {

constexpr uint32_t SAVE_VERSION = 3;   // 2: fire (MAP-002 v7 R5a/R5b); 3: felling (R3b)   // DESIGN: the save's format

enum KindCode : int32_t { SINGLE = 1, CLUSTER = 2 };   // DESIGN: codes
enum DamageKind : int32_t { OTHER = 0, FORCE = 1, FIRE = 2, NUKE = 3 };   // R5a: by the weapon's damage_type

struct Def {
	int32_t kind = 0;
	float depth = 0;                   // elmos it sinks
	std::string biome;
	template<class A> void Walk(A& a) { a(kind, depth, biome); }
};
struct Values {                        // steps and elmos; the ranges in seconds
	float sinkLow = 0, sinkHigh = 0, fireLow = 0, fireHigh = 0, remove = 0;   // remove: steps
	float spread = 0, depth = 0, tip = 0, stepsPerSecond = 1;
	int32_t singles = 0, sinkEvery = 1;
	float damageIgnite = 0, fireIgnite = 0, nukeIgnite = 0, burningCap = 0, burnLow = 0, burnHigh = 0;   // R5a; burn time in seconds (OPEN-M7)
	float fellFraction = 0, fellChance = 0, fellFarSq = 0, deathFellRadius = 0;   // R3b: prop.splash_fell_*, prop.death_fell_radius_default
	template<class A> void Walk(A& a) { a(sinkLow, sinkHigh, fireLow, fireHigh, remove, spread, depth, tip, stepsPerSecond, singles, sinkEvery,
		damageIgnite, fireIgnite, nukeIgnite, burningCap, burnLow, burnHigh, fellFraction, fellChance, fellFarSq, deathFellRadius); }
};
struct Fallen {
	int32_t at = 0, sinkAt = 0, noFireAt = 0, goneAt = 0;
	float y0 = 0, dy = 0, ux = 0, uz = 0;
	bool noFire = false;
	template<class A> void Walk(A& a) { a(at, sinkAt, noFireAt, goneAt, y0, dy, ux, uz, noFire); }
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
	std::vector<int32_t> sinking;      // in the order of falling
	std::vector<int32_t> toBreak;      // clusters a shot met
	int32_t fell = 0, broken = 0;
	std::map<int32_t, int32_t> burning;   // R5a: from ignition until removed; the step its fire ends, 0 once ended
	float lastFellX = 0, lastFellZ = 0;   // R3b: the last impact that felled, map-wide; the map origin before any
	uint32_t fellDraws = 0;               // R3b: felling-chance draws so far (their own stream: FellDraw)
	template<class A> void Walk(A& a) { a(values, defs, singlesOf, anySingles, fallen, sinking, toBreak, fell, broken, burning, lastFellX, lastFellZ, fellDraws); }
	const Def* DefOf(int32_t def) const;
	void SetSingles(const std::string& biome, std::vector<int32_t> list);   // handed again, it takes the old one's place
	const std::vector<int32_t>& Singles(const std::string& biome) const;   // a cluster's
};

float Draw(int32_t feature, float salt, float low, float high);   // from the feature id: no random generator
float FellDraw(uint32_t n);   // R3b: the n-th felling draw in [0, 1): an integer hash, so the game's random generator is not drawn
void Direction(float fx, float fz, float x, float z, int32_t feature, float& ux, float& uz);   // away from (x, z)

} // namespace KT1::Core::PlantFall

#endif
