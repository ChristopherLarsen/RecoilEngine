/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 UnitFx: what the exhaust of a landing or leaving carrier ship does to the ground: dust rolling outwards in the ground's own colour
// (spray on water), bits of earth, a burst as it touches down, a great bloom at its lift-off, and a scorch mark. Its flames are FxFields/CarrierFlames. Every number is DESIGN.

#include <algorithm>
#include <cmath>

#include "Game/KT1/Draw/UnitFx/UnitFxEmit.h"

namespace KT1::UnitFx {
namespace {

using Core::Commander::Carrier;

constexpr float EVERY_S = 1.0f / 15.0f;   // between two births
constexpr float PUFFS = 8.5f;             // at each, at Carrier::dust 1; eight ships at their lift-off fit the pool sprite_dust
constexpr float CLODS = 2.0f;             // dark bits thrown up with them
constexpr int32_t BURST = 50;             // of the touchdown
constexpr float FAR = 6000.0f;            // elmos from the camera
constexpr float MARK_BELOW = 20.0f;       // elmos: it burns its mark from here down
constexpr float CLOD_PULL = 90.0f;        // elmos a second, each second
constexpr float CLOD_FALL = -CLOD_PULL;

// the Human ship raises most; the Grey engines blow clean and narrow
float DustOf(Core::Fx::Faction f) {
	switch (f) {
		case Core::Fx::Faction::Human: return 1.3f;
		case Core::Fx::Faction::Grey: return 0.7f;
		default: return 1.0f;
	}
}

// force: Carrier::dust. Up to 1 (landing, idling) the exhaust sweeps the place under the hull clear: the dust starts at the hull's edge, lies
// low and thin and rolls away, so that the ramp and the commander stay in sight (film of 1296: a brown shape in a brown cloud). Dust of a
// lift-off rises under the hull, goes out further, stands higher and lives longer: it ends as a wide ring that fades
void Puff(UnitFxState& s, const Frame& f, const Env& e, const Carrier& c, const Rgb& tint, float force, bool water) {
	KT1::FxDraw::Random& r = s.random;
	const float turn = r.Unit() * Shape::TAU, x = std::cos(turn), z = std::sin(turn);
	const float blown = std::min(force, 2.0f), bloom = std::max(0.0f, blown - 1.0f);   // 0 to 1
	const float from = c.span * (0.75f - 0.5f * bloom + 0.5f * r.Unit());
	const float out = (60.0f + 30.0f * (1.0f - bloom) + 110.0f * r.Unit()) * (0.5f + 0.5f * blown);
	Vec3 at{c.ground.x + x * from, 0.0f, c.ground.z + z * from};
	at.y = std::max(GroundAt(e, at.x, at.z), 0.0f) + 5.0f;
	ParticleAdd p;
	p.pos = at;
	p.vel = {x * out, (6.0f + 16.0f * r.Unit()) * (0.5f + 0.9f * bloom), z * out};
	p.birth = f.time.now;
	p.life = ((water ? 1.6f : 2.4f) + 1.2f * r.Unit()) * (0.7f + 0.3f * bloom) + (water ? 0.4f : 1.1f) * bloom * (1.0f + r.Unit());
	p.size0 = 9.0f + 5.0f * r.Unit();
	p.size1 = (32.0f + 22.0f * r.Unit()) * (0.7f + 0.6f * bloom);
	p.drag = 1.25f;
	const float shade = 0.82f + 0.24f * r.Unit();
	p.color = {tint.r * shade, tint.g * shade, tint.b * shade, (0.24f + 0.12f * bloom) * std::sqrt(std::min(force, 1.0f))};
	KT1::FxDraw::AddParticle(PoolIn(s, Pool::SpriteDust), p);
}

// a bit of earth: small, dark, thrown up and out, and back to the ground
void Clod(UnitFxState& s, const Frame& f, const Env& e, const Carrier& c, const Rgb& tint, float force) {
	KT1::FxDraw::Random& r = s.random;
	const float turn = r.Unit() * Shape::TAU, x = std::cos(turn), z = std::sin(turn);
	const float from = c.span * (0.3f + 0.4f * r.Unit()), out = (70.0f + 110.0f * r.Unit()) * (0.6f + 0.2f * force);
	ParticleAdd p;
	p.pos = {c.ground.x + x * from, 0.0f, c.ground.z + z * from};
	p.pos.y = std::max(GroundAt(e, p.pos.x, p.pos.z), 0.0f) + 2.0f;
	p.vel = {x * out, 35.0f + 50.0f * r.Unit(), z * out};
	p.gravity = CLOD_FALL;
	p.birth = f.time.now;
	p.life = 2.0f * p.vel.y / CLOD_PULL;
	p.size0 = p.size1 = 1.0f + 1.5f * r.Unit();
	p.color = {tint.r * 0.4f, tint.g * 0.38f, tint.b * 0.36f, 0.9f};
	KT1::FxDraw::AddParticle(PoolIn(s, Pool::SpriteDust), p);
}

} // namespace

void EmitCarrier(UnitFxState& s, const Frame& f, const Env& e, const Carrier& c, CarrierSeen& seen, DecalOut& out) {
	const bool touched = seen.height > 0.0f && c.height <= 0.0f;     // not for a ship first seen standing
	seen.height = c.height;
	if (c.dust <= 0.01f || f.scale <= 0.0f || !e.gates.Open(Gate::Ambient) || Distance(e.camera, c.ground) > FAR || !SeenAt(f, e, c.ground)) return;
	const bool water = c.ground.y < 0.0f;
	Reseed(s, Seed::Carrier, c.unit, f.time.step);
	if (c.thrust > 0.6f && c.height <= MARK_BELOW && !seen.marked && !water && e.gates.Open(Gate::Decals)) {
		seen.marked = true;
		ScorchGround(s, f, e, c.ground, c.span * 1.7f, 0.8f, 90.0f, out);
	}
	if (!Made(s, Pool::SpriteDust)) return;
	const Rgb tint = water ? Rgb{0.92f, 0.96f, 1.0f} : DustColour(f, e.world.biomeAt != nullptr ? e.world.biomeAt(e.world.ctx, c.ground) : e.biome);
	const float much = DustOf(c.faction) * std::min(f.scale, 1.0f);
	if (f.time.step % Core::Rate::Every(EVERY_S) == 0) {
		// at 10 steps a second a birth stands for more time
		const float beats = Core::Rate::StepSeconds() * static_cast<float>(Core::Rate::Every(EVERY_S)) / EVERY_S;
		const float want = (c.dust > 1.0f ? 0.5f + 0.5f * c.dust : c.dust) * much * beats;   // a bloom: more puffs, and larger ones
		const int32_t puffs = static_cast<int32_t>(PUFFS * want + s.random.Unit()), clods = water ? 0 : static_cast<int32_t>(CLODS * want + s.random.Unit());
		for (int32_t i = 0; i < puffs; i++) Puff(s, f, e, c, tint, c.dust, water);
		for (int32_t i = 0; i < clods; i++) Clod(s, f, e, c, tint, c.dust);
	}
	if (touched)
		for (int32_t i = 0; i < static_cast<int32_t>(static_cast<float>(BURST) * much); i++) Puff(s, f, e, c, tint, 1.0f, water);
}

} // namespace KT1::UnitFx
