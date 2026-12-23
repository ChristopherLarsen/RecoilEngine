/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild Core tests: the wreckage a death throws (Draw/FxBuild/Chunks.h). The numbers are the original's
// (lua/defaultexplosions.lua CreateScalableUnitExplosion, lines 328-381, and its three debris projectiles).

#include <cmath>
#include <vector>

#include "Game/KT1/Test/FxBuild/FxBuildTestRig.h"

using namespace FxBuildTest;

namespace {

constexpr float U = 8.0f;     // elmos per map unit

float Ground(const void* world, float, float) { return *static_cast<const float*>(world); }
bool Never(float, float, float) { return false; }

struct Rig {
	ChunksConfig c;
	std::vector<Chunk> chunks;
	KT1::FxDraw::ParticlePool smoke;
	KT1::FxDraw::Random random{7};
	float ground = 0.0f;
	ChunkEnv env;

	Rig() {
		KT1::FxDraw::ParticlePoolConfig pool;
		pool.max = 4096;
		KT1::FxDraw::InitPool(smoke, pool);
		env.world = &ground;
		env.ground = &Ground;
	}
	int32_t Throw(float width, float height, float length, float at = 0.0f, float now = 0.0f) {
		return ThrowChunks(chunks, c, U, {{0.0f, at, 0.0f}, {width, height, length}, 0, 3, Fx::Faction::Grey}, now, random);
	}
	void Step(float now) { StepChunks(chunks, c, U, env, now, smoke, random); }
};

} // namespace

KT1_CASE("FXC-CHUNK-COUNT", "1 + 6 to 15 chunks per unit of size, never over 100, and none past the room there is") {
	const ChunksConfig c;
	int32_t least = 0, most = 0;
	ChunkRange(c, 1.0f, least, most);
	KT1_CHECK(least == 7 && most == 15);
	ChunkRange(c, 0.1f, least, most);
	KT1_CHECK(least == 1 && most == 1);
	ChunkRange(c, 50.0f, least, most);
	KT1_CHECK(least == 100 && most == 100);
	for (int i = 0; i < 40; i++) {
		Rig rig;
		rig.random.Seed(100 + i);
		const int32_t n = rig.Throw(2.0f, 2.0f, 2.0f);              // size 0.996: 6 or 7 to 14
		KT1_CHECK(n >= 6 && n <= 14 && static_cast<size_t>(n) == rig.chunks.size());
	}
	Rig full;
	full.c.live_max = 5;
	KT1_CHECK_EQ(full.Throw(4.0f, 4.0f, 4.0f), 5);
	KT1_CHECK_EQ(full.Throw(4.0f, 4.0f, 4.0f), 0);
	Rig off;
	off.c.on = false;
	KT1_CHECK_EQ(off.Throw(4.0f, 4.0f, 4.0f), 0);
	KT1_CHECK_EQ(full.Throw(0.0f, 0.0f, 0.0f), 0);
}

KT1_CASE("FXC-CHUNK-SIZE", "the first four chunks are the middle size; the big ones come with the count") {
	const ChunksConfig c;
	KT1::FxDraw::Random random(3);
	for (int n = 0; n < 200; n++)
		for (int32_t i = 1; i <= 4; i++) KT1_CHECK_EQ(ChunkSize(c, i, random), 0);
	int32_t big = 0;
	for (int n = 0; n < 1000; n++) big += ChunkSize(c, 100, random) == 2 ? 1 : 0;
	KT1_CHECK(big > 880 && big < 970);                             // 93 of 100
}

KT1_CASE("FXC-CHUNK-LAUNCH", "a chunk starts inside the hull, flies up and to the side it started on, and keeps the unit's faction") {
	Rig rig;
	KT1_CHECK(rig.Throw(10.0f, 5.0f, 20.0f, 100.0f, 2.0f) > 0);
	for (const Chunk& k : rig.chunks) {
		KT1_CHECK(std::fabs(k.from.x) <= 0.4f * 10.0f * U + 0.01f && std::fabs(k.from.z) <= 0.4f * 20.0f * U + 0.01f);
		KT1_CHECK(k.from.y >= 100.0f + 0.08f * 5.0f * U - 0.01f && k.from.y <= 100.0f + 0.48f * 5.0f * U + 0.01f);
		KT1_CHECK(k.vel.y > 0.0f && k.vel.x * k.from.x >= 0.0f && k.vel.z * k.from.z >= 0.0f);
		const float speed = std::sqrt(k.vel.x * k.vel.x + k.vel.y * k.vel.y + k.vel.z * k.vel.z) / U;
		KT1_CHECK(speed >= 0.49f && speed <= 11.51f);
		KT1_CHECK(k.spin >= 180.0f && k.spin <= 540.0f);
		KT1_CHECK(k.faction == Fx::Faction::Grey && k.team == 3 && k.shape < CHUNK_SHAPES);
		KT1_CHECK(Near(k.axis.x * k.axis.x + k.axis.y * k.axis.y + k.axis.z * k.axis.z, 1.0f));
	}
	// a unit turned a quarter: its length lies along x
	Rig turned;
	ThrowChunks(turned.chunks, turned.c, U, {{0.0f, 0.0f, 0.0f}, {0.1f, 5.0f, 40.0f}, 16384, 0, Fx::Faction::Human}, 0.0f,
		turned.random);
	for (const Chunk& k : turned.chunks) KT1_CHECK(std::fabs(k.from.z) < 0.5f);
}

KT1_CASE("FXC-CHUNK-FLIGHT", "it falls at the original's gravity, stands still with the clock and is gone where it lands") {
	Rig rig;
	rig.Throw(4.0f, 4.0f, 4.0f, 200.0f);
	const Chunk first = rig.chunks[0];
	rig.Step(0.5f);
	KT1_CHECK(Near(rig.chunks[0].pos.y, first.from.y + first.vel.y * 0.5f - 0.5f * 4.9f * U * 0.25f, 0.01f));
	const Chunk half = rig.chunks[0];
	rig.Step(0.5f);
	KT1_CHECK(At(rig.chunks[0].pos, half.pos.x, half.pos.y, half.pos.z) && rig.chunks[0].angle == half.angle);
	for (float t = 0.5f; t < 12.0f; t += 0.1f) rig.Step(t);
	KT1_CHECK(rig.chunks.empty());
	KT1_CHECK(rig.smoke.added > 0u);
	Rig back;                                                       // the game was set back before the death
	back.Throw(4.0f, 4.0f, 4.0f, 0.0f, 10.0f);
	back.Step(3.0f);
	KT1_CHECK(back.chunks.empty());
}

KT1_CASE("FXC-CHUNK-LAND", "it lands on the ground with dust and in the water with a splash; unseen or limited it does neither") {
	for (const float ground : {60.0f, -30.0f}) {
		Rig rig;
		rig.ground = ground;
		rig.c.trail_reach = 1e6f;
		rig.c.trail_every_s = 100.0f;                               // only what the landing makes
		const int32_t n = rig.Throw(4.0f, 4.0f, 4.0f, ground > 0.0f ? ground : 0.0f);
		for (Chunk& k : rig.chunks) k.nextPuff = 1000.0f;
		for (float t = 0.0f; t < 8.0f; t += 0.03f) rig.Step(t);
		KT1_CHECK(rig.chunks.empty());
		KT1_CHECK_EQ(rig.smoke.added, static_cast<uint32_t>(n * (ground > 0.0f ? rig.c.land_puffs : rig.c.splash_puffs)));
		KT1_CHECK(rig.smoke.slots[0].posBirth[1] >= (ground > 0.0f ? ground : 0.0f));
	}
	for (const bool hidden : {false, true}) {
		Rig rig;
		if (hidden) rig.env.seen = &Never;
		else rig.env.puffs = false;
		rig.Throw(4.0f, 4.0f, 4.0f, 100.0f);
		rig.Step(0.3f);
		KT1_CHECK_EQ(rig.chunks[0].shown, !hidden);
		for (float t = 0.3f; t < 12.0f; t += 0.1f) rig.Step(t);
		KT1_CHECK(rig.chunks.empty() && rig.smoke.added == 0u);
	}
}

KT1_CASE("FXC-CHUNK-DEATH", "a death throws its chunks at its main blast; one under water, the shallows of the Land layer too, throws only those that start above the surface") {
	// a cube of 2 map units throws from 0.16 to 0.96 map units over its base (1.3 to 7.7 elmos)
	struct Place { float y; bool water, some, all; };
	for (const Place& place : {Place{20.0f, false, true, true}, Place{-4.0f, false, true, false}, Place{-8.0f, false, false, false}, Place{0.0f, true, true, true},
			Place{-4.0f, true, true, false}, Place{-8.0f, true, false, false}}) {
		FxBuildConfig c;
		c.criteria.chunks.count_lo = c.criteria.chunks.count_hi = 50.0f;
		CriteriaState s;
		CriteriaBook book;
		CriteriaEnv env;
		std::vector<DeathMarkAsk> marks;
		InitCriteria(s, book, c.criteria);
		Fx::CritDeath e;
		e.pos = {500, place.y, 600};
		e.medium = place.water ? Fx::DeathMedium::Water : Fx::DeathMedium::Land;
		e.bound = 1.0f;
		e.mainS = 1.0f;
		e.size[0] = e.size[1] = e.size[2] = 2.0f;
		Fx::UnitDefFx def;
		def.faction = Fx::Faction::Hadean;
		OnDeath(s, book, c.criteria, c.timing, e, def, 3.0f);
		StepCriteria(s, book, c.criteria, c.shake, env, 3.9f, 1, marks);
		KT1_CHECK(s.chunks.empty());
		StepCriteria(s, book, c.criteria, c.shake, env, 4.01f, 2, marks);
		int32_t least = 0, most = 0;
		ChunkRange(c.criteria.chunks, c.criteria.chunks.bound_factor * 6.0f, least, most);
		KT1_CHECK_EQ(s.stats.chunks > 0u, place.some);
		KT1_CHECK_EQ(s.stats.chunks >= static_cast<uint32_t>(least), place.all);
		KT1_CHECK_EQ(s.chunks.size(), static_cast<size_t>(s.stats.chunks));
		for (const Chunk& k : s.chunks) KT1_CHECK(k.from.y >= 0.0f);     // PARITY: DestroyOnWater goes by the piece, not the unit (faf-re projectile/Projectile.cpp:650-652)
		if (place.some) KT1_CHECK(s.chunks[0].faction == Fx::Faction::Hadean);
	}
}
