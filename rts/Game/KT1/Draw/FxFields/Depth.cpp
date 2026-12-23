/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 FxFields: the depth effects' plans (LuaRules/depth_fx.lua).

#include "Game/KT1/Draw/FxFields/Depth.h"

#include <algorithm>
#include <cmath>

namespace KT1::FxFields {
namespace {

using Core::Fx::Vec3;
using KT1::FxDraw::Random;
using Out = std::vector<DelayedParticle>;

constexpr float TAU = 6.28318530717958647692f;   // DESIGN: a full turn

float Turn(int32_t i, int32_t n) { return static_cast<float>(i) / static_cast<float>(std::max(n, 1)) * TAU; }
int32_t Scaled(int32_t n, float k) { return static_cast<int32_t>(std::floor(static_cast<float>(n) * k + 0.5f)); }   // DESIGN: to the nearest

DelayedParticle& Put(Out& out, DepthPool pool, const Puff& f, const Vec3& pos, const Vec3& vel, float k) {
	DelayedParticle d;
	d.pool = pool;
	d.add.pos = pos;
	d.add.vel = vel;
	d.add.life = f.life;
	d.add.size0 = f.size * k;
	d.add.size1 = f.size1 * k;
	d.add.drag = f.drag;
	d.add.color = {f.colour[0], f.colour[1], f.colour[2], f.colour[3]};   // DESIGN: the four channels
	out.push_back(d);
	return out.back();
}

void Dome(const DepthConfig& c, const Vec3& at, float k, Random& r, Out& out) {
	const float sy = 0.5f;   // DESIGN: on the surface
	DelayedParticle& mid = Put(out, DepthPool::Smoke, c.dome_centre, {at.x, sy, at.z}, {0.0f, c.dome_centre.rise, 0.0f}, k);
	mid.delay = c.dome_delay;
	mid.add.gravity = -c.dome_centre.rise;
	const Puff& f = c.dome_ring;
	for (int32_t i = 0; i < f.count; ++i) {
		const float a = Turn(i, f.count), x = std::cos(a), z = std::sin(a);
		DelayedParticle& p = Put(out, DepthPool::Smoke, f, {at.x + x * f.radius * k, sy, at.z + z * f.radius * k},
			{x * f.spread * k, f.rise * 0.3f, z * f.spread * k}, k);   // DESIGN
		p.delay = c.dome_delay;
		p.add.life = f.life * (0.8f + 0.3f * r.Unit());   // DESIGN
		p.add.gravity = -f.rise * 0.3f;                   // DESIGN
		p.add.color.a *= 0.85f;                           // DESIGN
	}
}

} // namespace

DepthMedium DepthMediumOf(const DepthConfig& c, float y, float ground) {
	if (ground < 0.0f) {
		if (y < -c.surface) return DepthMedium::Under;
		return y <= c.surface ? DepthMedium::Surface : DepthMedium::Air;
	}
	return y - ground > c.air_above ? DepthMedium::Air : DepthMedium::Ground;
}

DepthMedium HitPlan(const DepthConfig& c, const Vec3& at, float ground, int32_t tier, Random& r, Out& out) {
	const float k = c.tier_factor[std::clamp(tier, 1, static_cast<int32_t>(std::size(c.tier_factor))) - 1];
	const DepthMedium medium = DepthMediumOf(c, at.y, ground);
	if (medium == DepthMedium::Surface) {
		const Puff& f = c.surface_patch;
		for (int32_t i = 0; i < f.count; ++i) {
			const float a = Turn(i, f.count), x = std::cos(a), z = std::sin(a);
			Put(out, DepthPool::Smoke, f, {at.x + x * f.radius * k, 0.5f, at.z + z * f.radius * k},   // DESIGN: on the surface
				{x * f.spread * k, 0.0f, z * f.spread * k}, k);
		}
	}
	if (medium != DepthMedium::Under) return medium;
	Put(out, DepthPool::Glow, c.hit_flash, at, {}, k);
	const Puff& b = c.hit_bubbles;
	const int32_t bubbles = Scaled(b.count, k);
	for (int32_t i = 1; i <= bubbles; ++i) {
		const float a = r.Unit() * TAU, rad = r.Unit() * b.spread * k;
		const float rise = b.rise * (0.7f + 0.6f * r.Unit());                // DESIGN
		const float s = b.size * k * (0.6f + 0.8f * r.Unit());               // DESIGN
		DelayedParticle& p = Put(out, DepthPool::Bubble, b, {at.x + std::cos(a) * rad, at.y, at.z + std::sin(a) * rad},
			{std::cos(a) * 6.0f, rise, std::sin(a) * 6.0f}, k);              // DESIGN
		p.delay = 0.02f * static_cast<float>(i % 4);                         // DESIGN
		p.add.life = std::min(b.life * (0.7f + 0.6f * r.Unit()), -at.y / rise);   // DESIGN
		p.add.size0 = s;
		p.add.size1 = s * b.size1 / b.size;
		p.add.drag = 0.4f;                                                   // DESIGN
	}
	const Puff& ring = c.hit_ring;
	const int32_t n = Scaled(ring.count, k);
	for (int32_t i = 0; i < n; ++i) {
		const float a = Turn(i, n);
		Put(out, DepthPool::Bubble, ring, at, {std::cos(a) * ring.speed * k, 0.0f, std::sin(a) * ring.speed * k}, k);
	}
	if (-at.y <= c.dome_max_depth) Dome(c, at, k, r, out);
	return medium;
}

DepthMedium InterceptPlan(const DepthConfig& c, const Vec3* from, const Vec3& at, float ground, Random& r, Out& out) {
	const DepthMedium medium = DepthMediumOf(c, at.y, ground);
	const float t = c.intercept_travel;
	if (from != nullptr) {
		for (int32_t i = 0; i < c.intercept_shot.count; ++i) {
			DelayedParticle& p = Put(out, DepthPool::Spark, c.intercept_shot, *from,
				{(at.x - from->x) / t, (at.y - from->y) / t, (at.z - from->z) / t}, 1.0f);
			p.delay = static_cast<float>(i) * 0.015f;   // DESIGN
			p.add.life = t;
		}
	}
	const float begin = from != nullptr ? t : 0.0f;
	Put(out, DepthPool::Glow, c.intercept_burst, at, {}, 1.0f).delay = begin;
	const Puff& s = c.intercept_sparks;
	for (int32_t i = 0; i < s.count; ++i) {
		const float a = Turn(i, s.count), up = r.Signed(), flat = std::sqrt(std::max(0.0f, 1.0f - up * up));
		Put(out, DepthPool::Spark, s, at, {std::cos(a) * flat * s.speed, up * s.speed, std::sin(a) * flat * s.speed}, 1.0f).delay = begin;
	}
	if (medium != DepthMedium::Under) return medium;
	const Puff& b = c.intercept_bubbles;
	for (int32_t i = 0; i < b.count; ++i) {
		const float a = r.Unit() * TAU, rad = r.Unit() * 4.0f;               // DESIGN
		DelayedParticle& p = Put(out, DepthPool::Bubble, b, {at.x + std::cos(a) * rad, at.y, at.z + std::sin(a) * rad},
			{std::cos(a) * 8.0f, b.rise * (0.7f + 0.6f * r.Unit()), std::sin(a) * 8.0f}, 1.0f);   // DESIGN
		p.delay = begin;
		p.add.life = std::min(b.life, -at.y / b.rise);
		p.add.drag = 0.5f;                                                   // DESIGN
	}
	return medium;
}

void EntryPlan(const DepthConfig& c, float x, float z, Random& r, Out& out) {
	const Puff& ring = c.entry_ring;
	for (int32_t i = 0; i < ring.count; ++i) {
		const float a = Turn(i, ring.count), cx = std::cos(a), cz = std::sin(a);
		Put(out, DepthPool::Smoke, ring, {x + cx * ring.radius, 0.5f, z + cz * ring.radius}, {cx * ring.speed, 0.0f, cz * ring.speed}, 1.0f);   // DESIGN
	}
	const Puff& d = c.entry_drops;
	for (int32_t i = 0; i < d.count; ++i) {
		const float a = r.Unit() * TAU;
		Put(out, DepthPool::Spark, d, {x, 1.0f, z}, {std::cos(a) * d.speed, d.rise * (0.7f + 0.6f * r.Unit()), std::sin(a) * d.speed}, 1.0f)   // DESIGN
			.add.gravity = c.drop_gravity;
	}
}

void LaunchPlan(const DepthConfig& c, const Vec3& at, Random& r, Out& out) {
	const Puff& f = c.launch_smoke;
	for (int32_t i = 0; i < f.count; ++i) {
		const float a = r.Unit() * TAU;
		Put(out, DepthPool::Smoke, f, {at.x + std::cos(a) * 2.0f, std::max(at.y, 0.0f) + 1.0f, at.z + std::sin(a) * 2.0f},   // DESIGN
			{std::cos(a) * 3.0f, f.rise, std::sin(a) * 3.0f}, 1.0f).add.drag = 1.0f;   // DESIGN
	}
}

void EmitDepth(DepthState& s, const DepthConfig& c, float now, uint32_t frame) {
	if (frame != s.frame) {
		s.frame = frame;
		s.used = 0;
	}
	for (DelayedParticle& d: s.plan) {
		if (s.used >= c.per_frame) {
			++s.stats.skipped;
			break;
		}
		d.add.birth = now + d.delay;
		d.add.lead = d.delay;
		AddParticle(s.pools[static_cast<int>(d.pool)], d.add);
		++s.used;
		++s.stats.particles;
		if (d.pool == DepthPool::Smoke && d.add.pos.y < -c.surface) ++s.stats.smokeUnder;
	}
	s.plan.clear();
}

} // namespace KT1::FxFields
