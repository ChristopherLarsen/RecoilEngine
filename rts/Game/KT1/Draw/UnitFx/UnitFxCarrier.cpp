/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 UnitFx: what the exhaust of a landing or leaving carrier ship does to the ground: dust rolling outwards in the ground's own colour
// (spray on water), a burst as it touches down, and a scorch mark. Its flames are FxFields/CarrierFlames. Every number is DESIGN.

#include <algorithm>
#include <cmath>

#include "Game/KT1/Draw/UnitFx/UnitFxEmit.h"

namespace KT1::UnitFx {
namespace {

using Core::Commander::Carrier;

constexpr float EVERY_S = 1.0f / 15.0f;   // between two births
constexpr float PUFFS = 7.0f;             // at each, in a full blast
constexpr int32_t BURST = 26;             // of the touchdown
constexpr float FAR = 6000.0f;            // elmos from the camera

// the Human ship raises most; the Grey engines blow clean and narrow
float DustOf(Core::Fx::Faction f) {
	switch (f) {
		case Core::Fx::Faction::Human: return 1.3f;
		case Core::Fx::Faction::Grey: return 0.7f;
		default: return 1.0f;
	}
}

void Puff(UnitFxState& s, const Frame& f, const Env& e, const Carrier& c, const Rgb& tint, float force, bool water) {
	KT1::FxDraw::Random& r = s.random;
	const float turn = r.Unit() * Shape::TAU, x = std::cos(turn), z = std::sin(turn);
	const float from = c.span * (0.25f + 0.45f * r.Unit());
	const float out = (55.0f + 95.0f * r.Unit()) * (0.45f + 0.55f * force);
	Vec3 at{c.ground.x + x * from, 0.0f, c.ground.z + z * from};
	at.y = std::max(GroundAt(e, at.x, at.z), 0.0f) + 4.0f;
	ParticleAdd p;
	p.pos = at;
	p.vel = {x * out, 5.0f + 11.0f * r.Unit(), z * out};
	p.birth = f.time.now;
	p.life = (water ? 1.4f : 2.3f) + 1.1f * r.Unit();
	p.size0 = 6.0f + 4.0f * r.Unit();
	p.size1 = 20.0f + 14.0f * r.Unit();
	p.drag = 1.5f;
	const float shade = 0.85f + 0.2f * r.Unit();
	p.color = {tint.r * shade, tint.g * shade, tint.b * shade, 0.42f * std::sqrt(force)};
	KT1::FxDraw::AddParticle(PoolIn(s, Pool::SpriteDust), p);
}

} // namespace

void EmitCarrier(UnitFxState& s, const Frame& f, const Env& e, const Carrier& c, CarrierSeen& seen, DecalOut& out) {
	const bool touched = seen.height > 0.0f && c.height <= 0.0f;     // not for a ship first seen standing
	seen.height = c.height;
	const float wash = Core::Commander::WashOf(c);
	if (wash <= 0.02f || f.scale <= 0.0f || !e.gates.Open(Gate::Ambient) || Distance(e.camera, c.ground) > FAR || !SeenAt(f, e, c.ground)) return;
	const bool water = c.ground.y < 0.0f;
	Reseed(s, Seed::Carrier, c.unit, f.time.step);
	if (wash > 0.6f && !seen.marked && !water && e.gates.Open(Gate::Decals)) {
		seen.marked = true;
		ScorchGround(s, f, e, c.ground, c.span * 1.7f, 0.8f, 90.0f, out);
	}
	if (!Made(s, Pool::SpriteDust)) return;
	const Rgb tint = water ? Rgb{0.92f, 0.96f, 1.0f} : DustColour(f, e.world.biomeAt != nullptr ? e.world.biomeAt(e.world.ctx, c.ground) : e.biome);
	const float much = DustOf(c.faction) * std::min(f.scale, 1.0f);
	if (f.time.step % Core::Rate::Every(EVERY_S) == 0) {
		// at 10 steps a second a birth stands for more time
		const float beats = Core::Rate::StepSeconds() * static_cast<float>(Core::Rate::Every(EVERY_S)) / EVERY_S;
		const float want = PUFFS * wash * much * beats;
		const int32_t n = static_cast<int32_t>(want + s.random.Unit());
		for (int32_t i = 0; i < n; i++) Puff(s, f, e, c, tint, wash, water);
	}
	if (touched)
		for (int32_t i = 0; i < static_cast<int32_t>(static_cast<float>(BURST) * much); i++) Puff(s, f, e, c, tint, 1.0f, water);
}

} // namespace KT1::UnitFx
