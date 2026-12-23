/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 FxBuild: the flight of the chunks a death throws (Chunks.h).

#include "Game/KT1/Draw/FxBuild/Chunks.h"

#include <algorithm>
#include <cmath>

namespace KT1::FxBuild {
namespace {

namespace Fx = Core::Fx;
using KT1::FxDraw::AddParticle;
using KT1::FxDraw::ParticlePool;
using KT1::FxDraw::Random;

constexpr float TURN = 6.28318530717958647692f;       // DESIGN: a full turn
constexpr float HEADING_TURNS = 1.0f / 65536.0f;      // DESIGN: turns per unit of engine heading
constexpr float LAND_AFTER_S = 0.1f;                  // DESIGN: a chunk leaves the hull before the ground can stop it
constexpr float SKID = 0.35f;                         // DESIGN: elmos a dust puff starts from the landing, per elmo of size
constexpr float SPREAD_PER_S = 2.5f;                  // DESIGN: elmos per second a dust puff drifts, per elmo of size
constexpr float TRAIL_GROWTH = 2.0f;                  // DESIGN: the smoke widens as it thins
constexpr float DUST_GROWTH = 2.2f;                   // DESIGN
constexpr float SPLASH_FALL = -26.0f;                 // DESIGN: elmos per second squared

KT1::FxDraw::Rgba Colour(const float (&rgb)[3], float alpha) { return {rgb[0], rgb[1], rgb[2], alpha}; }   // DESIGN: rgb

float DistanceSquared(const Fx::Vec3& a, const Fx::Vec3& b) {
	const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
	return x * x + y * y + z * z;
}

void Trail(ParticlePool& smoke, const ChunksConfig& c, const Chunk& chunk, float now) {
	if (now - chunk.born < 1.0f)      // DESIGN: it burns for its first second
		AddParticle(smoke, {chunk.pos, {}, now, c.trail_fire_s, c.trail_size, c.trail_size * TRAIL_GROWTH, 0.0f, 0.0f,
			Colour(c.trail_fire, 1.0f)});
	AddParticle(smoke, {chunk.pos, {}, now, c.trail_life_s, c.trail_size, c.trail_size * TRAIL_GROWTH, 0.0f, 0.0f,
		Colour(c.trail_colour, c.trail_alpha)});
}

void Dust(ParticlePool& smoke, const ChunksConfig& c, const Fx::Vec3& at, float now, Random& random) {
	for (int32_t i = 0; i < c.land_puffs; i++) {
		const float size = c.land_size * random.Range(0.6f, 1.4f);     // DESIGN
		const float turn = random.Unit() * TURN;
		const float x = std::cos(turn) * size, z = std::sin(turn) * size;
		AddParticle(smoke, {{at.x + x * SKID, at.y + size * SKID, at.z + z * SKID},
			{x * SPREAD_PER_S, size, z * SPREAD_PER_S}, now, c.land_life_s * random.Range(0.7f, 1.0f), size,     // DESIGN
			size * DUST_GROWTH, 0.0f, 1.0f, Colour(c.land_colour, c.land_alpha)});     // DESIGN: drag 1 a second
	}
}

void Splash(ParticlePool& smoke, const ChunksConfig& c, const Fx::Vec3& at, float now, Random& random) {
	for (int32_t i = 0; i < c.splash_puffs; i++) {
		const float size = c.splash_size * random.Range(0.4f, 0.8f);   // PARITY: the original's splash scale
		const float drift = random.Signed() * size, side = random.Signed() * size;
		const float rise = c.splash_rise * random.Range(0.5f, 1.0f);   // DESIGN
		const float narrow = size * 0.5f, wide = size * 1.5f;          // DESIGN: as it falls apart
		AddParticle(smoke, {{at.x, 0.0f, at.z}, {drift, rise, side}, now, c.splash_life_s, narrow, wide, SPLASH_FALL, 0.0f,
			Colour(c.splash_colour, c.splash_alpha)});
	}
}

} // namespace

void ChunkRange(const ChunksConfig& c, float bound, int32_t& least, int32_t& most) {
	least = static_cast<int32_t>(std::floor(1.0f + c.count_lo * bound));   // PARITY: 1 + 6 x size
	most = std::max(least, static_cast<int32_t>(std::floor(c.count_hi * bound)));
	least = std::min(least, c.count_cap);
	most = std::min(most, c.count_cap);
}

int32_t ChunkSize(const ChunksConfig& c, int32_t i, Random& random) {
	// a Schema reads lists of floats only
	const auto places = [&c](int32_t size) { return static_cast<int32_t>(c.picks[size]); };
	int32_t list = 0;
	for (int32_t size = 0; size < CHUNK_SIZES; size++) list += places(size);
	int32_t place = std::min(list, random.Int(1, std::max(1, i)));
	for (int32_t size = 0; size < CHUNK_SIZES; size++) {
		if (place <= places(size)) return size;
		place -= places(size);
	}
	return 0;
}

int32_t ThrowChunks(std::vector<Chunk>& chunks, const ChunksConfig& c, float mapUnit, const ChunkSource& from, float now,
	Random& random) {
	if (!c.on) return 0;
	const float width = from.size[0], height = from.size[1], length = from.size[2];
	const float bound = c.bound_factor * (width + height + length);
	if (!(bound > 0.0f)) return 0;
	int32_t least = 0, most = 0;
	ChunkRange(c, bound, least, most);
	const int32_t room = std::max(0, c.live_max - static_cast<int32_t>(chunks.size()));
	const int32_t n = std::min(room, random.Int(least, most));
	const float turn = static_cast<float>(from.heading) * HEADING_TURNS * TURN;
	const float cosine = std::cos(turn), sine = std::sin(turn);
	const auto turned = [&](float x, float y, float z) {
		return Fx::Vec3{x * cosine + z * sine, y, z * cosine - x * sine};
	};
	int32_t made = 0;
	for (int32_t i = 1; i <= n; i++) {
		// the same draws place it and send it: a chunk from the left side flies to the left
		const float r1 = random.Unit(), r2 = random.Unit(), r3 = random.Unit();
		const float side = r1 * 2.0f - 1.0f, ahead = r3 * 2.0f - 1.0f;     // PARITY: -1 to 1
		const float up = 1.0f + r2 * 2.0f;                                 // PARITY: at least as much as out
		const Fx::Vec3 at = turned(side * c.spread * width, (c.height_lo + c.height_span * r2) * height,
			ahead * c.spread * length);
		if (from.overWater && from.pos.y + at.y * mapUnit < 0.0f) continue;   // PARITY: DestroyOnWater, as MainBlast says
		const Fx::Vec3 way = turned(side, up, ahead);
		const float reach = std::sqrt(way.x * way.x + way.y * way.y + way.z * way.z);
		const float speed = std::max(c.speed_min, c.speed + random.Signed() * c.speed_spread) * mapUnit / reach;
		Chunk& k = chunks.emplace_back();
		k.from = {from.pos.x + at.x * mapUnit, from.pos.y + at.y * mapUnit, from.pos.z + at.z * mapUnit};
		k.vel = {way.x * speed, way.y * speed, way.z * speed};
		k.pos = k.from;
		const float axisUp = random.Signed(), around = random.Unit() * TURN;
		const float flat = std::sqrt(std::max(0.0f, 1.0f - axisUp * axisUp));
		k.axis = {std::cos(around) * flat, axisUp, std::sin(around) * flat};
		k.born = now;
		k.spin = c.spin + random.Signed() * c.spin_spread;
		k.length = c.length[ChunkSize(c, i, random)];
		k.nextPuff = now + random.Unit() * c.trail_every_s;
		k.team = from.team;
		k.faction = from.faction;
		k.shape = static_cast<uint8_t>(random.Int(0, CHUNK_SHAPES - 1));
		made++;
	}
	return made;
}

void StepChunks(std::vector<Chunk>& chunks, const ChunksConfig& c, float mapUnit, const ChunkEnv& env, float now,
	ParticlePool& smoke, Random& random) {
	const float half = c.gravity * mapUnit * 0.5f;     // DESIGN: free fall, half of gravity times the time squared
	std::erase_if(chunks, [&](Chunk& k) {
		const float t = now - k.born;
		if (t < 0.0f || t > c.life_s) return true;     // before its launch: the game was set back
		k.pos = {k.from.x + k.vel.x * t, k.from.y + k.vel.y * t - half * t * t, k.from.z + k.vel.z * t};
		k.angle = std::fmod(k.spin * t, 360.0f);       // DESIGN: degrees
		const float away = DistanceSquared(k.pos, env.eye);
		const bool seen = env.seen == nullptr || env.seen(k.pos.x, k.pos.y, k.pos.z);
		k.shown = seen && away <= c.draw_reach * c.draw_reach;
		const bool smokes = seen && env.puffs && !smoke.slots.empty() && away <= c.trail_reach * c.trail_reach;
		const float ground = env.ground != nullptr ? env.ground(env.world, k.pos.x, k.pos.z) : 0.0f;
		if (k.pos.y <= 0.0f && ground < 0.0f) {
			if (smokes) Splash(smoke, c, k.pos, now, random);
			return true;
		}
		if (t > LAND_AFTER_S && k.pos.y <= ground) {
			if (smokes) Dust(smoke, c, {k.pos.x, ground, k.pos.z}, now, random);
			return true;
		}
		if (smokes && now >= k.nextPuff) {
			k.nextPuff = now + c.trail_every_s;
			Trail(smoke, c, k, now);
		}
		return false;
	});
}

} // namespace KT1::FxBuild
