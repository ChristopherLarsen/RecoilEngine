/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 EFFECTS draw: the particle pool (LUA-FREE D03; the CPU half of LuaRules/cfx_particles_gl4.lua).

#include "Game/KT1/Draw/FxCommon/FxParticles.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "Game/KT1/Draw/FxCommon/FxRandom.h"

namespace KT1::FxDraw {
namespace {
constexpr float CATCH_UP_S = 2.4f;                 // PARITY: 24 ticks of 0.1 s (faf-re CEfxEmitter.cpp:1155-1158)
constexpr float FREE = -std::numeric_limits<float>::infinity();   // DESIGN: the end of a slot never written
constexpr float TAU = 6.28318530717958647692f;     // DESIGN: a full turn

void MarkDirty(ParticlePool& pool, int32_t slot) {
	const int32_t size = static_cast<int32_t>(pool.slots.size());
	if (pool.dirtyHi <= pool.dirtyLo) {
		pool.dirtyLo = slot;
		pool.dirtyHi = slot + 1;
	} else if (slot < pool.dirtyLo) {     // wrapped since the last upload: all of it
		pool.dirtyLo = 0;
		pool.dirtyHi = size;
	} else {
		pool.dirtyHi = std::max(pool.dirtyHi, slot + 1);
	}
}
} // namespace

ParticleLook LookOf(const std::string& name) {
	if (name == "spark") return ParticleLook::Spark;
	if (name == "bubble") return ParticleLook::Bubble;
	if (name == "glow") return ParticleLook::Glow;
	if (name == "arcs") return ParticleLook::Arcs;
	return ParticleLook::Smoke;
}

float GrowthAt(float age, float grow) {
	return grow == 0.5f || !(grow > 0.0f) ? std::sqrt(age) : std::pow(age, grow);   // DESIGN: the square root is the default
}

void InitPool(ParticlePool& pool, const ParticlePoolConfig& config) {
	pool.config = config;
	pool.slots.assign(static_cast<size_t>(std::max(config.max, 0)), ParticleInstance{});
	pool.ends.assign(pool.slots.size(), FREE);
	pool.serials.assign(pool.slots.size(), 0);
	pool.full = false;
	pool.next = pool.used = 0;
	pool.dirtyLo = pool.dirtyHi = 0;
	pool.lastEnd = 0.0f;
	pool.added = 0;
}

// KT1 hot
int32_t AddParticle(ParticlePool& pool, const ParticleAdd& p) {
	const int32_t size = static_cast<int32_t>(pool.slots.size());
	if (size == 0) return -1;
	const float now = p.birth - p.lead;
	if (pool.full && now < pool.fullUntil) return -1;                  // looked through already: nothing has ended since
	int32_t slot = pool.next;
	float first = std::numeric_limits<float>::infinity();
	for (int32_t looked = 0; pool.ends[slot] > now; slot = (slot + 1) % size) {
		first = std::min(first, pool.ends[slot]);
		if (++looked < size) continue;
		pool.full = true;
		pool.fullUntil = first;
		return -1;
	}
	pool.full = false;
	pool.slots[slot] = {{p.pos.x, p.pos.y, p.pos.z, p.birth}, {p.vel.x, p.vel.y, p.vel.z, p.life},
		{p.size0, p.size1, p.gravity, p.drag}, {p.color.r, p.color.g, p.color.b, p.litAtBirth ? -p.color.a : p.color.a}};
	MarkDirty(pool, slot);
	pool.next = (slot + 1) % size;
	pool.used = std::min(pool.used + 1, size);
	pool.lastEnd = std::max(pool.lastEnd, p.birth + p.life);
	pool.ends[slot] = p.birth + p.life;
	pool.serials[slot] = ++pool.added;
	return slot;
}

int32_t BirthGate::Add(ParticlePool& pool, const ParticleAdd& p, const Vec3& emitter, float cutoff, float emitterEnds) {
	const int32_t slot = AddParticle(pool, p);
	if (cutoff > 0.0f && slot >= 0) waiting.push_back({&pool, slot, pool.added, p.birth, p.life, cutoff, emitterEnds, false, emitter});
	return slot;
}

void BirthGate::Run(float now, const Visible& visible) {
	size_t keep = 0;
	const auto done = [&](Unborn& u) {
		if (u.birth > now) return false;
		if (u.pool->serials[u.slot] != u.serial) return true;                        // a later particle has the slot
		if (u.hidden && (now > u.ends || now - u.birth > CATCH_UP_S)) return true;   // the emitter is gone, or this tick is too old
		const bool seen = visible(u.emitter, u.cutoff);
		if (seen == u.hidden) {
			u.pool->slots[u.slot].velLife[3] = seen ? u.life : 0.0f;                 // no life: the shader draws none
			MarkDirty(*u.pool, u.slot);
			u.hidden = !seen;
		}
		return seen;
	};
	for (Unborn& u: waiting)
		if (!done(u)) waiting[keep++] = u;
	waiting.resize(keep);
}

void Implode(ParticlePool& pool, const Vec3& centre, float radius, int32_t n, float birth, float life, float size0,
	float size1, const Rgba& color, const Vec3& centreVel, uint32_t seed) {
	if (life <= 0.0f) return;
	Random random(seed);
	for (int32_t i = 0; i < n; i++) {
		const float u = random.Signed();
		const float v = random.Unit() * TAU;
		const float k = std::sqrt(std::max(1.0f - u * u, 0.0f));
		const Vec3 d{k * std::cos(v) * radius, u * radius, k * std::sin(v) * radius};
		ParticleAdd p;
		p.pos = {centre.x + d.x, centre.y + d.y, centre.z + d.z};
		p.vel = {centreVel.x - d.x / life, centreVel.y - d.y / life, centreVel.z - d.z / life};
		p.birth = birth;
		p.life = life;
		p.size0 = size0;
		p.size1 = size1;
		p.color = color;
		AddParticle(pool, p);
	}
}

void ClearPool(ParticlePool& pool) {
	std::fill(pool.slots.begin(), pool.slots.end(), ParticleInstance{});
	std::fill(pool.ends.begin(), pool.ends.end(), FREE);
	std::fill(pool.serials.begin(), pool.serials.end(), 0u);
	pool.full = false;
	pool.next = pool.used = 0;
	pool.dirtyLo = 0;
	pool.dirtyHi = static_cast<int32_t>(pool.slots.size());
	pool.lastEnd = 0.0f;
}

} // namespace KT1::FxDraw
