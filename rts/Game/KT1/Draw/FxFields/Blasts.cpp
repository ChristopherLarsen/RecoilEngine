/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 FxFields: the blast extras (gamedata/fx_blast.lua B.Plan and fx_blasts.lua's particles).

#include "Game/KT1/Draw/FxFields/Blasts.h"

#include <algorithm>
#include <cmath>

namespace KT1::FxFields {
namespace {

using Core::Fx::BlastClass;
using Core::Fx::BlastFamily;
using Core::Fx::Medium;
using Core::Fx::Vec3;
using KT1::FxDraw::ParticleAdd;
using KT1::FxDraw::Rgba;

constexpr float TAU = 6.28318530717958647692f;   // DESIGN: a full turn
constexpr float DARK[4] = {0.12f, 0.11f, 0.10f, 0.75f}, STEAM[4] = {0.85f, 0.88f, 0.9f, 0.45f};   // DESIGN: fx_blasts.lua

int Index(BlastClass cls) { return static_cast<int>(cls) - 1; }
bool IsDeath(BlastClass cls) { return cls == BlastClass::BuildingDeath || cls == BlastClass::ExperimentalDeath; }
int32_t Rounded(float v) { return static_cast<int32_t>(std::floor(v + 0.5f)); }   // DESIGN: to the nearest

void Smoke(BlastState& s, const BlastConfig& c, const BlastClassLook& e, bool death, const Vec3& at, int32_t n, SmokeLook look,
	const KT1::FxDraw::FactionLook& faction, float now) {
	Rgba col{faction.smoke[0], faction.smoke[1], faction.smoke[2], c.hit_smoke_alpha};   // DESIGN: red, green, blue
	float k = 1.0f;
	if (!death) {
		const float w = c.hit_whiten;
		col.r += (c.hit_white[0] - col.r) * w;
		col.g += (c.hit_white[1] - col.g) * w;
		col.b += (c.hit_white[2] - col.b) * w;   // DESIGN: red, green, blue
	} else {
		col = {c.death_smoke[0], c.death_smoke[1], c.death_smoke[2], c.death_smoke_alpha};   // DESIGN: red, green, blue
		k = c.death_smoke_size;
	}
	if (look == SmokeLook::Dark) col = {DARK[0], DARK[1], DARK[2], DARK[3]};   // DESIGN: the four channels
	else if (look == SmokeLook::Steam) col = {STEAM[0], STEAM[1], STEAM[2], STEAM[3]};   // DESIGN: the four channels
	for (int32_t i = 0; i < n; ++i) {
		const float ang = s.random.Unit() * TAU, rad = s.random.Unit() * e.smoke_size * 0.6f;   // DESIGN: the Lua's shares
		const float cx = std::cos(ang), cz = std::sin(ang);
		ParticleAdd p;
		p.life = e.smoke_life * (0.8f + 0.4f * s.random.Unit());   // DESIGN
		p.pos = {at.x + cx * rad * k, at.y + e.smoke_size * 0.3f * k, at.z + cz * rad * k};   // DESIGN
		p.vel = {cx * e.smoke_size * 0.6f * k, e.smoke_rise * (0.7f + 0.6f * s.random.Unit()) * (k < 1.0f ? 1.6f : 1.0f),   // DESIGN
			cz * e.smoke_size * 0.6f * k};   // DESIGN
		p.birth = now;
		p.size0 = e.smoke_size * k;
		p.size1 = (e.smoke_size + e.smoke_grow) * k;
		p.drag = 1.2f;   // DESIGN
		p.color = col;
		p.color.a *= 0.8f + 0.2f * s.random.Unit();   // DESIGN
		AddParticle(s.smoke, p);
	}
}

void Debris(BlastState& s, const BlastConfig& c, const BlastClassLook& e, const Vec3& at, int32_t n, bool air, float now) {
	for (int32_t i = 0; i < n; ++i) {
		const float ang = s.random.Unit() * TAU;
		const float up = air ? s.random.Signed() : 0.35f + 0.65f * s.random.Unit();   // DESIGN
		const float flat = std::sqrt(std::max(0.0f, 1.0f - up * up));
		const float sp = e.debris_speed * (0.6f + 0.6f * s.random.Unit());   // DESIGN
		ParticleAdd p;
		p.pos = {at.x, at.y + 2.0f, at.z};   // DESIGN
		p.vel = {std::cos(ang) * flat * sp, up * sp, std::sin(ang) * flat * sp};
		p.birth = now;
		p.life = e.debris_life * (0.7f + 0.6f * s.random.Unit());   // DESIGN
		p.size0 = e.debris_size;
		p.size1 = e.debris_size * 0.5f;   // DESIGN
		p.gravity = c.gravity;
		p.drag = 0.8f;   // DESIGN
		p.color = {1.0f, 0.45f + 0.2f * s.random.Unit(), 0.12f, 1.0f};   // DESIGN
		AddParticle(s.spark, p);
	}
}

void Bubbles(BlastState& s, const BlastConfig& c, int step, const Vec3& at, int32_t n, float now) {
	const float depth = std::max(4.0f, -at.y);   // DESIGN
	for (int32_t i = 0; i < n; ++i) {
		const float ang = s.random.Unit() * TAU, rad = s.random.Unit() * 6.0f * static_cast<float>(step);   // DESIGN
		ParticleAdd p;
		p.life = std::min(c.bubble_life * (0.7f + 0.6f * s.random.Unit()), depth / c.bubble_rise);   // DESIGN
		p.size0 = c.bubble_size * (0.6f + 0.8f * s.random.Unit()) * (1.0f + 0.3f * static_cast<float>(step));   // DESIGN
		p.size1 = p.size0 * 1.4f;   // DESIGN
		p.pos = {at.x + std::cos(ang) * rad, at.y, at.z + std::sin(ang) * rad};
		p.vel = {std::cos(ang) * 4.0f, c.bubble_rise * (0.7f + 0.6f * s.random.Unit()), std::sin(ang) * 4.0f};   // DESIGN
		p.birth = now;
		p.drag = 0.5f;   // DESIGN
		p.color = {0.8f, 0.92f, 1.0f, 0.7f};   // DESIGN
		AddParticle(s.bubble, p);
	}
}

} // namespace

Medium MediumOf(const BlastConfig& c, float y, float ground) {
	if (ground < 0.0f && y < -c.surface) return Medium::Underwater;
	if (y - std::max(ground, 0.0f) > c.air_above) return Medium::Air;
	return ground < 0.0f ? Medium::Water : Medium::Ground;
}

BlastPlan PlanBlast(const BlastConfig& c, BlastClass cls, BlastFamily family, Medium medium, const BlastView& view) {
	BlastPlan p;
	const int at = Index(cls);
	if (at < 0 || at >= BLAST_CLASSES) return p;
	const BlastClassLook& x = c.classes[at];
	const int fam = static_cast<int>(family) - 1;
	const BlastFamilyLook& f = c.families[(fam >= 0 && fam < BLAST_FAMILIES) ? fam : 0];
	if (!view.effects) p.skipped = "effects off";
	else if (!view.on) p.skipped = "switch";
	else if (view.limiting && view.guard) p.skipped = "guard";
	else if (view.dist > x.far_dist) p.skipped = "far";
	if (p.skipped != nullptr) return p;
	if (medium == Medium::Underwater) {
		p.bubbles = c.bubble_count * (at + 1);
		return p;
	}
	p.smoke = Rounded(static_cast<float>(x.smoke_count) * f.smoke * std::max(view.smokeWeight, family == BlastFamily::Flak ? 1.0f : 0.0f));
	p.debris = Rounded(static_cast<float>(x.debris_count) * f.debris);
	if (f.dark) p.look = SmokeLook::Dark;
	if (medium == Medium::Water && p.smoke > 0) p.look = SmokeLook::Steam;
	return p;
}

bool HasExtras(BlastClass cls, uint32_t weaponFlags) { return IsDeath(cls) || (weaponFlags & Core::Fx::WeaponFlag::BallOff) == 0; }

int32_t Admit(const BlastConfig& c, int32_t used, int32_t wanted) { return std::max(0, std::min(wanted, c.per_frame - used)); }

void EmitBlast(BlastState& s, const BlastConfig& c, const Core::Fx::Blast& e, const BlastPlan& plan, Medium medium,
	const KT1::FxDraw::FactionLook& faction, float now, uint32_t frame) {
	const int at = Index(e.cls);
	if (at < 0 || at >= BLAST_CLASSES) return;
	if (frame != s.frame) {
		s.frame = frame;
		s.used = 0;
	}
	const int32_t want = plan.smoke + plan.debris + plan.bubbles;
	const int32_t ok = Admit(c, s.used, want);
	if (ok < want) ++s.stats.skipCap;
	if (want <= 0 || ok == 0) return;
	const float k = static_cast<float>(ok) / static_cast<float>(want);
	const auto part = [k](int32_t n) { return Rounded(static_cast<float>(n) * k); };
	const int32_t smoke = part(plan.smoke), debris = part(plan.debris), bubbles = part(plan.bubbles);
	s.used += smoke + debris + bubbles;
	s.stats.smoke += smoke;
	s.stats.debris += debris;
	s.stats.bubbles += bubbles;
	const BlastClassLook& x = c.classes[at];
	Smoke(s, c, x, IsDeath(e.cls), e.pos, smoke, plan.look, faction, now);
	Debris(s, c, x, e.pos, debris, medium == Medium::Air, now);
	Bubbles(s, c, at + 1, e.pos, bubbles, now);
	if (!plan.fire || smoke <= 0 || medium == Medium::Underwater) return;
	const float size = x.smoke_size * c.fire_size;
	ParticleAdd p;
	p.pos = {e.pos.x, e.pos.y + size * 0.35f, e.pos.z};   // DESIGN
	p.vel.y = size * 0.25f;   // DESIGN
	p.birth = now;
	p.life = c.fire_life;
	p.size0 = size * 0.8f;   // DESIGN
	p.size1 = size * 1.3f;   // DESIGN
	p.drag = 0.5f;           // DESIGN
	AddParticle(s.fire, p);
}

} // namespace KT1::FxFields
