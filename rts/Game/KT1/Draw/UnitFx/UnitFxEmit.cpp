/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 UnitFx: what the logic files share (LUA-FREE D03).

#include "Game/KT1/Draw/UnitFx/UnitFxEmit.h"

#include <algorithm>

namespace KT1::UnitFx {

Why WhyNot(const KT1::FxDraw::SwitchState& state) {
	if (!state.effects) return Why::EffectsOff;
	if (!state.on) return Why::Switch;
	return (state.limiting && state.guard) ? Why::Guard : Why::Open;
}

float Distance(const Vec3& a, const Vec3& b) {
	const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
	return std::sqrt(x * x + y * y + z * z);
}

void Count(const Env& e, uint32_t Counters::* field, uint32_t n) {
	if (e.counters != nullptr) e.counters->*field += n;
}

void CountSkip(const Env& e, Skip why) {
	if (e.counters != nullptr) e.counters->skipped[static_cast<size_t>(why)]++;
}

void CountClosed(const Env& e, Gate gate) {
	switch (e.gates.Of(gate)) {
		case Why::EffectsOff: CountSkip(e, Skip::EffectsOff); break;
		case Why::Switch: CountSkip(e, Skip::Switch); break;
		case Why::Guard: CountSkip(e, Skip::Guard); break;
		case Why::Open: break;
	}
}

bool Admit(const Env& e, Core::Fx::Priority priority) {
	return e.world.admit == nullptr || e.world.admit(e.world.ctx, priority);
}

bool AdmitOrSkip(const Env& e, Core::Fx::Priority priority) {
	if (Admit(e, priority)) return true;
	CountSkip(e, Skip::Budget);
	return false;
}

bool SeenAt(const Frame& f, const Env& e, const Vec3& at) {
	if (f.fullView) return true;
	return e.world.seen != nullptr && e.world.seen(e.world.ctx, at);
}

float GroundAt(const Env& e, float x, float z) { return e.world.ground != nullptr ? e.world.ground(e.world.ctx, x, z) : 0.0f; }

bool Made(const UnitFxState& s, Pool pool) { return pool < Pool::Count && !s.pools[static_cast<int>(pool)].slots.empty(); }
KT1::FxDraw::ParticlePool& PoolIn(UnitFxState& s, Pool pool) { return s.pools[static_cast<int>(pool)]; }

Rgb Role(const Frame& f, Core::Fx::Faction faction, PaletteRole role) {
	return KT1::FxDraw::ColourOf(KT1::FxDraw::LookOfFaction(f.roster, faction), role);
}

Rgb Energy(const Frame& f, Core::Fx::Faction faction) {
	const KT1::FxDraw::FactionLook& look = KT1::FxDraw::LookOfFaction(f.roster, faction);
	return KT1::FxDraw::ColourOf(look, KT1::FxDraw::RoleOf(look.energy_role));
}

Rgb PartColour(const Frame& f, Core::Fx::Faction faction, const Part& p) {
	if (p.role < 0) return {p.rgb[0], p.rgb[1], p.rgb[2]};
	return Role(f, faction, static_cast<PaletteRole>(p.role));
}

Rgb DustColour(const Frame& f, std::string_view biome) {
	const BiomeColour* meadow = nullptr;
	for (const BiomeColour& row : f.config.biome_dust) {
		if (row.biome == biome) return {row.rgb[0], row.rgb[1], row.rgb[2]};
		if (row.biome == "meadow") meadow = &row;
	}
	if (meadow == nullptr) return {};
	return {meadow->rgb[0], meadow->rgb[1], meadow->rgb[2]};
}

// KT1 hot
void Mote(KT1::FxDraw::ParticlePool& pool, const Vec3& pos, const Vec3& vel, float birth, float life, float size0,
	float size1, const Rgb& colour, float alpha, float gravity, float drag) {
	KT1::FxDraw::AddParticle(pool, {pos, vel, birth, life, size0, size1, gravity, drag, {colour.r, colour.g, colour.b, alpha}});
}

// KT1 hot
void EmitPart(UnitFxState& s, const Frame& f, const Part& p, const Vec3& pos, const Rgb& colour, float mul,
	const Vec3* inherited) {
	const Pool pool = Made(s, p.sprite) ? p.sprite : p.pool;
	if (!Made(s, pool)) return;
	KT1::FxDraw::Random& r = s.random;
	const float angle = r.Unit() * Shape::TAU;
	const float speed = p.spread * mul * (Shape::SPREAD_MIN + Shape::SPREAD_VAR * r.Unit());
	const float life = p.life * (Shape::LIFE_MIN + Shape::LIFE_VAR * r.Unit());
	Rgb c = colour;
	if (p.dark > 0.0f) {
		const float k = 1.0f - p.dark * r.Unit();
		c = {c.r * k, c.g * k, c.b * k};
	}
	if (p.grey > 0.0f) {
		const float t = p.grey * r.Unit(), grey = f.config.smoke_grey;
		c = {c.r + (grey - c.r) * t, c.g + (grey - c.g) * t, c.b + (grey - c.b) * t};
	}
	const float rise = p.rise * (Shape::RISE_MIN + Shape::RISE_VAR * r.Unit()) * std::sqrt(std::max(mul, 1.0f));
	Vec3 vel{std::cos(angle) * speed, rise, std::sin(angle) * speed};
	if (inherited != nullptr) {
		vel.x += inherited->x;
		vel.y += inherited->y;
		vel.z += inherited->z;
	}
	Mote(PoolIn(s, pool), pos, vel, f.time.now, life, p.size0 * mul,
		p.size1 * mul, c, p.alpha, p.gravity, p.drag);
}

} // namespace KT1::UnitFx
