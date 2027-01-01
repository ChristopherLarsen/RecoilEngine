/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 ShotFollower: what a shot throws off while it flies (LUA-FREE D05; Puff, PathPuffs, PFX.Emit, the enter-water
// burst, Arc and FamilyFrame of LuaRules/Gadgets/gfx_shots.lua). The random numbers come from the family's generator,
// seeded by the shot and the step (the Lua used the unseeded one: look only).

#include "Game/KT1/Draw/ShotFollower/ShotTrackParts.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/ShotFollower/FarShots.h"
#include "Game/KT1/Draw/FxCommon/FxLog.h"

namespace KT1::ShotFollower::Parts {
namespace {
using KT1::FxDraw::ParticleAdd;
using KT1::FxDraw::ParticlePool;
using KT1::FxDraw::Random;

const std::string NO_TEXTURE;
constexpr float PUFF_DRAG = 0.8f;             // DESIGN (gfx_shots.lua Puff)
constexpr float ENTER_DRAG = 0.9f;            // DESIGN (gfx_shots.lua enter-water burst)
constexpr float ENTER_HEIGHT = 0.5f;          // DESIGN: elmos above the surface the burst starts
constexpr float ENTER_RISE = 0.8f;            // DESIGN: share of the burst's speed upwards
constexpr float LIFE_LOW = 0.85f;             // DESIGN: a puff lives 0.85 to 1.15 of its life unless its recipe says
constexpr float LIFE_SPAN = 0.3f;             // DESIGN
constexpr float CORE_LIFE_S = 0.0666667f;     // DESIGN (gfx_shots.lua FamilyFrame): the dark core's two frames

float Jittered(float life, Random& random) { return life * (LIFE_LOW + LIFE_SPAN * random.Unit()); }

ParticleAdd Particle(const Vec3& pos, const Vec3& vel, float birth, float life, float size0, float size1,
	const float (&colour)[4]) {
	ParticleAdd p;
	p.pos = pos;
	p.vel = vel;
	p.birth = birth;
	p.life = life;
	p.size0 = size0;
	p.size1 = size1;
	p.color = ColourOf(colour);
	return p;
}

bool Due(const Ctx& c, Slot slot, float everySeconds) {
	return everySeconds > 0.0f && Plan::DueAt(c.in.step, c.s.tracks.shots.IdOf(slot), Core::Rate::Every(everySeconds));
}

// a stream of one puff every so often: where the shot is, and where it was at the puffs due between two steps
void TimedPuffs(Ctx& c, Slot slot, const PuffStream& p, Plan::Band band, Random& random) {
	const ShotTracks& t = c.s.tracks;
	const Plan::StreamPuffs due = Plan::StreamPuffsFor(c.in.step, t.shots.IdOf(slot), p.every_s, band, p.layer_cutoff);
	const bool made = c.in.step == t.since[slot];     // a new shot has flown no step yet
	for (int32_t i = 0; i < due.count; ++i) {
		const float back = due.Back(i);
		if (made && back >= Plan::FirstReachSteps()) break;
		Puff(c, p, back > 0.0f ? Sub(t.pos[slot], Mul(t.vel[slot], back)) : t.pos[slot], t.vel[slot], 1.0f, random, back);
	}
}

// a trail laid along the path at its emission rate: this period's share, spread evenly over the stretch flown
void PathPuffs(Ctx& c, Slot slot, const ShotRecipe& r, int32_t every, Random& random) {
	const PuffStream& p = r.puffs;
	ShotTracks& t = c.s.tracks;
	const Vec3 pos = t.pos[slot], vel = t.vel[slot];
	const Plan::PathPuffs laid = Plan::PathPuffsFor(c.in.config.plan, t.path[slot], c.in.step, p.rate, Length(vel),
		p.pack_speed, every);
	// DESIGN: these two trails are the luminous body itself. Sample the same swept interval
	// as the mesh. A delayed draw spreads its bounded share across the missed steps too.
	// Keep the primary smoke, other recipes, timed streams and pooled layers on their own clocks.
	if (p.body && p.pool == "glow" && p.pfx.empty() && !p.made_unseen
		&& (r.name == "art_f.gry.s" || r.name == "pls_m.had.s.t2")) {
		const Vec3 delta = Sub(t.drawTo[slot], t.drawFrom[slot]);
		const float span = std::max(1.0f, laid.stepsBack);
		for (int32_t i = 0; i < laid.count; ++i) {
			// Include the interval start exactly. The next step owns its far endpoint.
			const float phase = static_cast<float>(i) * span / static_cast<float>(laid.count) - (span - 1.0f);
			const Vec3 at = Add(t.drawFrom[slot], Mul(phase < 0.0f ? vel : delta, phase));
			Puff(c, p, at, vel, laid.lifeK, random, -phase, true);
		}
		return;
	}
	for (int32_t i = 1; i <= laid.count; ++i) {
		const float back = (static_cast<float>(i) - 0.5f) / static_cast<float>(laid.slots) * laid.stepsBack;     // DESIGN: mid share
		Puff(c, p, Sub(pos, Mul(vel, back)), vel, laid.lifeK, random);
	}
}

Vec3 Normalised(const Vec3& v, const Vec3& otherwise) {
	const float length = Length(v);
	return length > 0.0f ? Mul(v, 1.0f / length) : otherwise;
}
Vec3 Cross(const Vec3& a, const Vec3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

// a direction inside the spread cone around `axis`, at a speed 0.6 to 1.4 of the layer's
Vec3 ConeVelocity(const PoolLayer& layer, const Vec3& axis, float cosMax, Random& random) {
	const float ct = 1.0f - random.Unit() * (1.0f - cosMax);
	const float st = std::sqrt(std::max(0.0f, 1.0f - ct * ct));
	const float turn = random.Unit() * TAU;
	const bool upright = std::fabs(axis.y) >= 0.9f;     // DESIGN: near the vertical, cross with x instead
	const Vec3 side = Normalised(Cross(axis, upright ? Vec3{1.0f, 0.0f, 0.0f} : Vec3{0.0f, 1.0f, 0.0f}), {1.0f, 0.0f, 0.0f});
	const Vec3 other = Cross(axis, side);
	const float speed = layer.speed * (0.6f + 0.8f * random.Unit());     // DESIGN (gfx_shots.lua PFX.Emit)
	return Mul(Add(Mul(axis, ct), Mul(Add(Mul(side, std::cos(turn)), Mul(other, std::sin(turn))), st)), speed);
}

float Between(const float (&range)[2], Random& random) { return range[0] + (range[1] - range[0]) * random.Unit(); }

ParticleAdd OneParticle(ParticlePool& pool, const PoolLayer& layer, const Vec3& pos, const Vec3& axis, float cosMax, float now, float lead,
	Random& random, float scale) {
	Vec3 at = pos, vel;
	if (layer.radius > 0.0f) {
		const float angle = random.Unit() * TAU, r = layer.radius * scale * std::sqrt(random.Unit());
		at.x += std::cos(angle) * r;
		at.z += std::sin(angle) * r;
	}
	if (layer.speed > 0.0f) vel = Mul(ConeVelocity(layer, axis, cosMax, random), scale);
	const float life = Between(layer.life, random);
	const float size0 = Between(layer.size0, random) * scale, size1 = Between(layer.size1, random) * scale;
	const float gain = layer.dark != 0.0f ? 0.0f : layer.gain;     // a darkening layer's colour is its ramp's alpha alone
	ParticleAdd p = Particle(at, vel, now + lead, life, size0, size1, {gain, gain, gain, 1.0f});
	p.lead = lead;
	p.gravity = layer.gravity;
	p.drag = layer.drag;
	KT1::FxDraw::AddParticle(pool, p);
	return p;
}

// two unit vectors across the direction
void Across(const Vec3& d, Vec3& a, Vec3& b) {
	a = {-d.z, 0.0f, d.x};
	float length = std::sqrt(a.x * a.x + a.z * a.z);
	if (length < 1e-4f) {     // DESIGN: straight up or down
		a = {1.0f, 0.0f, 0.0f};
		length = 1.0f;
	}
	a = Mul(a, 1.0f / length);
	b = Cross(d, a);
}

// the jagged polyline behind an electric shot, with its short forks; re-jittered from a seed of the shot and the step
void Arc(Ctx& c, Slot slot, const ArcPart& arc) {
	NamedRibbons* named = RibbonsOf(c.s, "hot");
	const Vec3 pos = c.s.tracks.pos[slot], vel = c.s.tracks.vel[slot];
	const float speed = Length(vel);
	const int32_t pieces = std::min(arc.pieces, MAX_ARC_PIECES);
	if (named == nullptr || speed < 1e-3f || pieces < 1) return;     // DESIGN: a standing shot has no arc
	const Vec3 d = Mul(vel, 1.0f / speed);
	Vec3 a, b;
	Across(d, a, b);
	Plan::Lcg random(static_cast<int64_t>(c.s.tracks.shots.IdOf(slot)) * 7919 + c.in.step);     // DESIGN (gfx_shots.lua Arc)
	const auto signedUnit = [&random] { return random.Next() * 2.0f - 1.0f; };     // DESIGN: -1 to 1
	std::array<Vec3, MAX_ARC_PIECES + 1> points{};
	for (int32_t i = 0; i <= pieces; ++i) {
		const float t = arc.length * static_cast<float>(i) / static_cast<float>(pieces);
		const float jag = i == 0 ? 0.0f : arc.jag;
		const float u = signedUnit() * jag, v = signedUnit() * jag;
		points[i] = Add(Sub(pos, Mul(d, t)), Add(Mul(a, u), Mul(b, v)));
	}
	const float now = c.in.simNow;
	const auto lay = [&](const Vec3& from, const Vec3& to, float width0, float width1, float life, const float (&colour)[4],
		float alpha) {
		KT1::FxDraw::AddSegment(named->core, {from, now}, {to, now},
			{width0, width1, life, {colour[0], colour[1], colour[2], colour[3] * alpha}}, 0.0f);
	};
	for (int32_t i = 1; i <= pieces; ++i) {
		lay(points[i], points[i - 1], arc.w0, arc.w1, arc.life, arc.rgba, 1.0f);
		if (i <= 2) lay(points[i], points[i - 1], arc.w0 * 0.45f, arc.w1 * 0.45f, arc.life, arc.core, 1.0f);     // DESIGN: its bright root
	}
	for (int32_t branch = 0; branch < arc.branches; ++branch) {
		const int32_t at = std::min(1 + static_cast<int32_t>(random.Next() * static_cast<float>(pieces - 1)), pieces);
		const Vec3 from = points[at];
		const float u = signedUnit(), v = signedUnit(), reach = arc.length * 0.3f;     // DESIGN (gfx_shots.lua Arc)
		const Vec3 tip = Add(Sub(from, Mul(d, reach * 0.5f)), Mul(Add(Mul(a, u), Mul(b, v)), reach));     // DESIGN: half
		lay(from, tip, arc.w0 * 0.6f, arc.w1 * 0.3f, arc.life * 0.8f, arc.rgba, 0.8f);     // DESIGN (gfx_shots.lua Arc)
	}
	++c.s.stats.arcs;
}
} // namespace

// KT1 hot
void Puff(Ctx& c, const PuffStream& p, const Vec3& pos, const Vec3& vel, float lifeK, Random& random, float stepsAgo, bool litTrail) {
	const bool pooled = !p.pfx.empty();
	ParticlePool* pool = pooled ? LayerPoolOf(c.s, p.pfx.front().code) : PuffPoolOf(c.s, p.pool);
	if (pool == nullptr || pool->slots.empty()) return;
	if (!c.s.puffBudget.Admit()) {
		++c.s.stats.puffsCapped;
		return;
	}
	const TrackConfig& track = c.in.config.track;
	const float back = track.puff_back * Core::Rate::StepsPerSecond();
	const auto drift = [&] { return (random.Unit() - 0.5f) * track.puff_drift; };     // DESIGN: half
	const float vx = -vel.x * back + drift();
	const float vy = p.rise + drift();
	const float vz = -vel.z * back + drift();
	const float life = lifeK * (p.life_jitter > 0.0f
		? p.life * (1.0f - p.life_jitter / 2.0f + p.life_jitter * random.Unit()) : Jittered(p.life, random));     // DESIGN: half
	const float gain = pooled ? p.pfx.front().gain : 0.0f;
	const float birth = c.in.simNow - stepsAgo * Core::Rate::StepSeconds();
	ParticleAdd add = Particle(pos, {vx, vy, vz}, birth, life, p.s0, p.s1, p.rgba);
	if (pooled) add.color = {gain, gain, gain, 1.0f};     // a textured pool: its ramp gives the colour
	// Reserve future births at the actual upload time. A future birth must not evict a live slot.
	if (litTrail) {
		add.lead = std::max(0.0f, birth - c.in.simNow);
		add.litAtBirth = true;
	}
	add.gravity = p.gravity;
	add.drag = PUFF_DRAG;
	KT1::FxDraw::AddParticle(*pool, add);
	++c.s.stats.puffs;
	if (pooled) ++c.s.stats.pfxTrail;
	if (KT1::FxDraw::LogOn()) {
		KT1::FxDraw::LogLayer log;
		log.Add(add, pos, c.in.simNow);
		const PoolLayer* l = pooled ? &p.pfx.front() : nullptr;
		log.Write("shot", c.logLook, "trail", l != nullptr ? l->code.c_str() : p.pool.c_str(), l != nullptr ? l->file : NO_TEXTURE,
			l == nullptr ? "-" : l->dark != 0.0f ? "dark" : l->straight ? "straight" : "premul", p.cutoff, pos, c.in.simNow, l == nullptr ? -1 : l->blend_code);
	}
}

void PuffStreams(Ctx& c, Slot slot, const ShotRecipe& r) {
	if ((c.s.tracks.flags[slot] & TrackFlag::Far) != 0 && !Core::FarShots::KeepsSmoke(r.name)) return;
	const bool coreOnly = !c.mode.puffs;
	if (coreOnly && !(c.mode.keep && CoreOf(r).puffs)) return;
	ShotTracks& t = c.s.tracks;
	const int32_t id = t.shots.IdOf(slot);
	const Plan::Band band = static_cast<Plan::Band>(t.band[slot]);
	Random random;
	random.SeedFrom(static_cast<uint32_t>(id), static_cast<uint32_t>(c.in.step), SALT_PUFF);
	c.logLook = r.name.c_str();
	const bool unseen = (t.flags[slot] & TrackFlag::Unseen) != 0;
	const PuffStream& p = r.puffs;
	if ((!p.pool.empty() || !p.pfx.empty()) && (!unseen || p.made_unseen)
		&& Plan::StreamIn(p.layer_cutoff, p.cutoff, t.depth[slot], band, p.body, r.tiers)) {
		if (p.rate > 0.0f) {
			const int32_t base = p.every_s > 0.0f ? Core::Rate::Every(p.every_s) : Plan::EveryFromRate(p.rate);
			const int32_t every = Plan::StreamEverySteps(base, band, p.layer_cutoff);
			if (Plan::DueAt(c.in.step, id, every)) PathPuffs(c, slot, r, every, random);
		} else if (p.medium != "under" || t.pos[slot].y < c.in.config.track.under_depth) {
			TimedPuffs(c, slot, p, band, random);
		}
	}
	if (coreOnly) return;
	for (const PuffStream& q : r.extra_puffs) {     // further streams: their own cut-off, else near and mid
		if ((!unseen || q.made_unseen) && Plan::ExtraStreamIn(q.layer_cutoff, q.cutoff, t.depth[slot], band) && q.every_s > 0.0f)
			TimedPuffs(c, slot, q, Plan::BAND_NEAR, random);     // no thinning in the mid band
	}
}

// the burst where the shot crosses the surface, once each way (PARITY: the original's OnEnterWater and OnExitWater emitters)
static void SurfaceBurst(Ctx& c, Slot slot, const std::vector<Burst>& bursts, const std::vector<PoolLayer>& layers, uint16_t crossed, uint16_t done) {
	ShotTracks& t = c.s.tracks;
	uint16_t& flags = t.flags[slot];
	if ((bursts.empty() && layers.empty()) || !c.mode.puffs || t.band[slot] > Plan::BAND_MID || (flags & crossed) == 0 || (flags & done) != 0)
		return;
	flags |= done;
	Random random;
	random.SeedFrom(static_cast<uint32_t>(t.shots.IdOf(slot)), static_cast<uint32_t>(c.in.step), SALT_ENTER);
	const Vec3 at{t.pos[slot].x, ENTER_HEIGHT, t.pos[slot].z};
	c.s.stats.pfxWater += EmitLayers(c, layers, at, {0.0f, 1.0f, 0.0f},
		static_cast<uint32_t>(t.shots.IdOf(slot)) * 31u + SALT_ENTER, "surface");     // DESIGN: seed
	for (const Burst& b : bursts) {
		if (b.cutoff > 0.0f && t.depth[slot] > b.cutoff) continue;
		ParticlePool* pool = PuffPoolOf(c.s, b.pool);
		if (pool == nullptr) continue;
		for (int n = 0; n < b.count; ++n) {
			if (!c.s.puffBudget.Admit()) {
				++c.s.stats.puffsCapped;
				break;
			}
			const float angle = random.Unit() * TAU;
			const float v = b.speed * (0.5f + random.Unit() * 0.5f);     // DESIGN: half to full speed
			const float life = Jittered(b.life, random);
			ParticleAdd p = Particle(at, {std::cos(angle) * v, v * ENTER_RISE, std::sin(angle) * v}, c.in.simNow, life, b.s0, b.s1, b.rgba);
			p.drag = ENTER_DRAG;
			KT1::FxDraw::AddParticle(*pool, p);
			++c.s.stats.puffs;
		}
	}
}

void EnterWater(Ctx& c, Slot slot, const ShotRecipe& r) {
	SurfaceBurst(c, slot, r.enter_water, r.enter_layers, CROSSED, TrackFlag::Entered);
	SurfaceBurst(c, slot, r.exit_water, r.exit_layers, SURFACED, TrackFlag::Exited);
}

uint32_t EmitLayers(Ctx& c, const std::vector<PoolLayer>& list, const Vec3& pos, const Vec3& dir, uint32_t seed, const char* stage,
	float scale) {
	if (list.empty()) return 0;
	const bool logOn = KT1::FxDraw::LogOn();
	uint32_t added = 0;
	const float depth = Plan::ViewDepth(pos.x, pos.y, pos.z, c.in.camPos.x, c.in.camPos.y, c.in.camPos.z, c.in.forward.x,
		c.in.forward.y, c.in.forward.z, c.in.detailScale);
	const Vec3 up{0.0f, 1.0f, 0.0f};
	const Vec3 along = Normalised(dir, up);
	Random random;
	random.SeedFrom(seed, static_cast<uint32_t>(c.in.step));
	for (const PoolLayer& layer : list) {
		if (!logOn && layer.cutoff > 0.0f && depth > layer.cutoff) continue;
		ParticlePool* pool = LayerPoolOf(c.s, layer.code);
		if (pool == nullptr || pool->slots.empty()) continue;
		const uint32_t before = pool->added;
		const Vec3 axis = layer.along != 0.0f ? along : up;
		const float cosMax = std::cos(std::min(180.0f, layer.spread) * TAU / 360.0f);     // DESIGN: degrees
		KT1::FxDraw::LogLayer log;
		for (const Birth& birth : layer.births)
			for (int n = 0; n < birth.count; ++n) {
				const ParticleAdd made = OneParticle(*pool, layer, pos, axis, cosMax, c.in.simNow, birth.at_s, random, scale);
				if (logOn) log.Add(made, pos, c.in.simNow);
			}
		added += pool->added - before;
		if (logOn)
			log.Write("shot", c.logLook, stage, layer.code.c_str(), layer.file,
				layer.dark != 0.0f ? "dark" : layer.straight ? "straight" : "premul", layer.cutoff, pos, c.in.simNow, layer.blend_code);
	}
	return added;
}

// an energy family's frame: its arc, trail waves, puffs falling in to the shot, and the dark core riding with it
void FamilyStep(Ctx& c, Slot slot, const ShotRecipe& r) {
	const ShotTracks& t = c.s.tracks;
	const Vec3 pos = t.pos[slot];
	const Vec3 perSecond = Mul(t.vel[slot], static_cast<float>(Core::Rate::StepsPerSecond()));
	const float now = c.in.simNow;
	if (r.arc.on && Due(c, slot, r.arc.every_s)) Arc(c, slot, r.arc);
	const Burst& w = r.waves;
	if (Due(c, slot, w.every_s)) {
		KT1::FxDraw::AddParticle(c.s.puffs[BUBBLE], Particle(pos, {}, now, w.life, w.s0, w.s1, w.rgba));
		++c.s.stats.waves;
	}
	const Burst& m = r.implode;
	if (Due(c, slot, m.every_s)) {
		KT1::FxDraw::Implode(c.s.puffs[GLOW], pos, m.radius, m.count, now, m.life, m.s0, m.s1, ColourOf(m.rgba), perSecond,
			static_cast<uint32_t>(t.shots.IdOf(slot)) * 31u + static_cast<uint32_t>(c.in.step));     // DESIGN
		c.s.stats.implode += static_cast<uint32_t>(std::max(m.count, 0));
	}
	if (r.core_size > 0.0f)
		KT1::FxDraw::AddParticle(c.s.puffs[SMOKE],
			Particle(pos, perSecond, now, CORE_LIFE_S, r.core_size, r.core_size, r.core_colour));
}

} // namespace KT1::ShotFollower::Parts
