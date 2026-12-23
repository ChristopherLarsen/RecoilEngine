/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild: the chunks a death throws. A dying unit throws loose wreckage, never pieces of its own model, as the
// original (lua/defaultexplosions.lua CreateScalableUnitExplosion, lines 328-381). A chunk is a model of the dying unit's
// faction (objects3d/debris/<a|x|y|z>_<1..6>.s3o) on a free flight: it tumbles, trails thin smoke and is gone where it
// lands, with a puff of dust or a splash. Drawn only, never simulated: its path is worked out from its launch, so it
// stands still with a paused game. ChunkDraw.cpp draws them. Engine-free.

#ifndef KT1_FX_BUILD_CHUNKS_H
#define KT1_FX_BUILD_CHUNKS_H

#include <cstdint>
#include <vector>

#include "Game/KT1/Core/FxEvents/FxTypes.h"
#include "Game/KT1/Draw/FxCommon/FxParticles.h"
#include "Game/KT1/Draw/FxCommon/FxRandom.h"

namespace KT1::FxBuild {

constexpr int32_t CHUNK_SHAPES = 6;   // DATA: models a faction
constexpr int32_t CHUNK_SIZES = 3;    // DATA: the original's three debris projectiles

struct ChunksConfig {                 // "criteria.chunks"; U = map units
	bool on = true;                   // DESIGN
	int live_max = 800;               // DESIGN: chunks in the air at once; more are not thrown
	float bound_factor = 0.166f;      // PARITY: the unit's size number is this x (width + height + length), U
	float count_lo = 6.0f;            // PARITY: 1 + this x size chunks at least ...
	float count_hi = 15.0f;           // PARITY: ... and this x size at most
	int count_cap = 100;              // PARITY
	float spread = 0.4f;              // PARITY: start within this share of the width and length, either way
	float height_lo = 0.08f;          // PARITY: and from this share of the height ...
	float height_span = 0.4f;         // PARITY: ... over this much more
	float speed = 5.5f;               // PARITY: U per second ...
	float speed_spread = 6.0f;        // PARITY: ... plus or minus
	float speed_min = 0.5f;           // DESIGN: the original's few negative speeds only drop
	float gravity = 4.9f;             // PARITY: U per second squared
	float spin = 360.0f;              // PARITY: degrees per second ...
	float spin_spread = 180.0f;       // PARITY: ... plus or minus
	float life_s = 20.0f;             // PARITY
	float picks[CHUNK_SIZES] = {4.0f, 3.0f, 3.0f};   // PARITY: places of each size in the original's list of ten
	float length[CHUNK_SIZES] = {1.38f, 0.6f, 2.4f}; // PARITY: longest side in elmos, the original's mesh times its scale
	float draw_reach = 1600.0f;       // DESIGN: elmos from the eye
	float trail_every_s = 0.125f;     // PARITY: 8 puffs a second
	float trail_life_s = 2.0f;        // PARITY
	float trail_size = 0.52f;         // PARITY: elmos
	float trail_alpha = 0.4f;         // DESIGN
	float trail_fire_s = 0.35f;       // DESIGN: the puff burns this long at first
	float trail_reach = 1200.0f;      // PARITY: elmos from the eye
	float trail_colour[3] = {0.16f, 0.15f, 0.14f};   // DESIGN
	float trail_fire[3] = {1.0f, 0.55f, 0.18f};      // DESIGN
	int land_puffs = 3;               // DESIGN
	float land_size = 1.6f;           // PARITY: elmos, times one draw between the two shares below
	float land_life_s = 2.2f;         // PARITY
	float land_alpha = 0.35f;         // DESIGN
	float land_colour[3] = {0.42f, 0.34f, 0.25f};    // DESIGN: earth
	int splash_puffs = 4;             // DESIGN
	float splash_size = 2.4f;         // DESIGN: elmos
	float splash_rise = 14.0f;        // DESIGN: elmos per second
	float splash_life_s = 0.7f;       // DESIGN
	float splash_alpha = 0.6f;        // DESIGN
	float splash_colour[3] = {0.86f, 0.90f, 0.90f};  // DESIGN
	template<class S> void Describe(S& s) {
		s.Field("on", on);
		s.Field("live_max", live_max);
		s.Field("bound_factor", bound_factor);
		s.Field("count_lo", count_lo);
		s.Field("count_hi", count_hi);
		s.Field("count_cap", count_cap);
		s.Field("spread", spread);
		s.Field("height_lo", height_lo);
		s.Field("height_span", height_span);
		s.Field("speed", speed);
		s.Field("speed_spread", speed_spread);
		s.Field("speed_min", speed_min);
		s.Field("gravity", gravity);
		s.Field("spin", spin);
		s.Field("spin_spread", spin_spread);
		s.Field("life_s", life_s);
		s.Field("picks", picks);
		s.Field("length", length);
		s.Field("draw_reach", draw_reach);
		s.Field("trail_every_s", trail_every_s);
		s.Field("trail_life_s", trail_life_s);
		s.Field("trail_size", trail_size);
		s.Field("trail_alpha", trail_alpha);
		s.Field("trail_fire_s", trail_fire_s);
		s.Field("trail_reach", trail_reach);
		s.Field("trail_colour", trail_colour);
		s.Field("trail_fire", trail_fire);
		s.Field("land_puffs", land_puffs);
		s.Field("land_size", land_size);
		s.Field("land_life_s", land_life_s);
		s.Field("land_alpha", land_alpha);
		s.Field("land_colour", land_colour);
		s.Field("splash_puffs", splash_puffs);
		s.Field("splash_size", splash_size);
		s.Field("splash_rise", splash_rise);
		s.Field("splash_life_s", splash_life_s);
		s.Field("splash_alpha", splash_alpha);
		s.Field("splash_colour", splash_colour);
	}
};

struct ChunkSource {                  // the dying unit
	Core::Fx::Vec3 pos;               // elmos, its base
	float size[3] = {};               // DATA: width, height and length, U
	int32_t heading = 0, team = 0;
	Core::Fx::Faction faction = Core::Fx::Faction::Human;
	bool overWater = false;           // a place under height 0 is under water: no chunk is made there
};

struct Chunk {
	Core::Fx::Vec3 from, vel;         // at launch: elmos, elmos per second
	Core::Fx::Vec3 pos;               // now
	Core::Fx::Vec3 axis;              // unit length
	float born = 0.0f, spin = 0.0f, angle = 0.0f;   // seconds, degrees per second, degrees
	float length = 0.0f;              // elmos
	float nextPuff = 0.0f;
	int32_t team = 0;
	Core::Fx::Faction faction = Core::Fx::Faction::Human;
	uint8_t shape = 0;                // 0 .. CHUNK_SHAPES - 1
	bool shown = false;               // in the viewer's sight and reach
};

struct ChunkEnv {
	const void* world = nullptr;
	float (*ground)(const void* world, float x, float z) = nullptr;   // nullptr: flat at height 0 of no water
	bool (*seen)(float x, float y, float z) = nullptr;                // nullptr: everywhere
	Core::Fx::Vec3 eye;
	bool puffs = true;                // smoke, dust and splashes (off while effects are being limited)
};

// how many chunks a unit of this size number throws, least and most
void ChunkRange(const ChunksConfig& c, float bound, int32_t& least, int32_t& most);
// the size of the i-th chunk thrown (from 1): the first ones are the first of the list, as in the original
int32_t ChunkSize(const ChunksConfig& c, int32_t i, KT1::FxDraw::Random& random);
// throws a death's chunks, but for those that would start under water; how many
int32_t ThrowChunks(std::vector<Chunk>& chunks, const ChunksConfig& c, float mapUnit, const ChunkSource& from, float now,
	KT1::FxDraw::Random& random);
// moves them to `now`, lets them smoke into `smoke`, and drops the ones that landed
void StepChunks(std::vector<Chunk>& chunks, const ChunksConfig& c, float mapUnit, const ChunkEnv& env, float now,
	KT1::FxDraw::ParticlePool& smoke, KT1::FxDraw::Random& random);

} // namespace KT1::FxBuild

#endif
