/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 FxFields: the large blast's player (LuaUI/fx/nuke_blast.lua).

#include "Game/KT1/Draw/FxFields/NukeBlast.h"
#include "Game/KT1/Draw/FxFields/Strategic.h"

#include <algorithm>
#include <cmath>

namespace KT1::FxFields {
namespace {

constexpr float TAU = 6.28318530717958647692f;   // DESIGN: a full turn
constexpr float HALF = 0.5f;                     // DESIGN

float LuaMod(float a, float b) { return a - std::floor(a / b) * b; }

struct Dice {
	LuaRandom& rng;
	float In(const Range& r, float k) { return r.given ? (r.lo + (r.hi - r.lo) * rng.Unit()) * k : 0.0f; }
};

bool Kept(const NukeLayer& l, const NukeState& s, const NukePlan& plan) {
	if (l.ground && plan.water) return false;
	if (l.water && !plan.water) return false;
	if (s.reduced && l.extra) return false;
	return !l.unitOnly || s.unitHit;
}

template<class T> const T* ByName(const std::vector<T>& list, const std::string& name) {
	const auto at = std::find_if(list.begin(), list.end(), [&](const T& t) { return t.name == name; });
	return at != list.end() ? &*at : nullptr;
}

} // namespace

float LauncherRingGrade(const Core::Fx::Vec3& base, const GroundAt& ground) {
	if (ground.height == nullptr) return 0.0f;
	// DESIGN: sample eight directions at 16 map units, near the middle of the ring's travel.
	// Limit rise to 1 in 10 so a cliff cannot haul the whole sprite into the air.
	constexpr float RADIUS = 128.0f, MAX_GRADE = 0.1f;
	constexpr int SAMPLES = 8;
	float rise = 0.0f;
	for (int i = 0; i < SAMPLES; ++i) {
		const float angle = TAU * i / SAMPLES;
		const float h = ground.height(ground.ctx, base.x + RADIUS * std::cos(angle), base.z + RADIUS * std::sin(angle));
		rise = std::max(rise, h - base.y);
	}
	return std::min(MAX_GRADE, rise / RADIUS);
}

float LauncherRingSpeed(float grade, float lift, float endRadius, float life) {
	// fx8_ring grows linearly. Keep its initial lift and add only the missing clearance by the end.
	return life > 0.0f ? std::max(0.0f, grade * endRadius - lift) / life : 0.0f;
}

LuaRandom::LuaRandom(float seed): s(LuaMod(std::floor(seed), 2147483646.0f) + 1.0f) {}   // DESIGN: Park and Miller's generator

float LuaRandom::Unit() {
	s = LuaMod(s * 16807.0f, 2147483647.0f);     // DESIGN: the generator's constants
	return (s - 1.0f) / 2147483646.0f;           // DESIGN
}

const NukeVariant* NukeConfig::Find(std::string_view name) const {
	return ByName(variants, std::string(name));
}

float NukeSeed(float x, float z, int32_t step) {
	return LuaMod(std::floor(x) * 73856.0f + std::floor(z) * 19349.0f + static_cast<float>(step) * 83492.0f, 2147483646.0f) + 1.0f;   // DESIGN: hash
}

NukeWave WaveOf(float radius, int32_t steps, float spreadS, float delayS) {
	NukeWave w;
	if (radius <= 0.0f || spreadS <= 0.0f || steps < 2) return w;   // DESIGN: one step is no wave
	const float n = static_cast<float>(steps), width = radius / n, dt = spreadS / n;
	w = {true, width, width / dt, radius, (n - 1.0f) * dt, -delayS};
	return w;
}

void PlanLaunch(const std::vector<NukeLayer>& layers, bool fromOrder, NukePlan& out) {
	out = {};
	for (const NukeLayer& l: layers)
		if (l.fromOrder == fromOrder) out.layers.push_back({&l, l.count, false});
}

void PlanNuke(const NukeConfig& c, std::string_view variant, const NukeState& state, NukePlan& out) {
	out = {};
	const NukeVariant* v = c.Find(variant);
	if (v == nullptr) return;
	out.scale = v->scale;
	// PARITY (faf-re CEfxEmitter.cpp:91-99, 550-560, 610-640): a large blast has no far version. Each of its emitters stops at its own
	// LODCutoff (0 or less: never) while it emits, whatever the camera mode (BirthGate, FxParticles.h); the marks, the light and the effect are thrown from any height.
	// PARITY (effects.nx2 nuke_base, nuke_head_*, nuke_plume: EmitIfVisible = false): the emitters never ask whether they are seen, so
	// every layer and the effect are thrown in fog and off the map too. The light flash and the camera shake (faf-re entity/Entity.cpp:4594-4647,
	// render/camera/CameraImpl.cpp:1164-1180: range and strength only) do not ask either. The marks and the mesh bodies do, while they
	// last (SeeMark, BodyShown), and the sound does when it starts.
	// PARITY (effects/emitters, the parts of TMissileHit01-02, CMissileHit02, AMissileHit01, SLaanseMissleHit: EmitIfVisible = true): a tactical
	// hit's emitters do ask, so an unseen one throws no layer and no effect, and leaves its marks.
	out.ok = true;
	out.water = state.water;
	out.wave = state.wave;
	for (const int at: v->layers) {
		if (state.hidden) break;
		const NukeLayer& l = c.layers[at];
		if (!Kept(l, state, out)) continue;
		const float n = static_cast<float>(l.count) * v->count * (state.reduced ? c.reduced : 1.0f);
		const bool waved = state.wave.on && std::find(c.shock.begin(), c.shock.end(), l.id) != c.shock.end();
		out.layers.push_back({&l, std::max(1, static_cast<int32_t>(std::floor(n + HALF))), waved});
	}
	const NukeDecalSet* ground = v->decals.empty() || !state.decals ? nullptr : ByName(c.decalSets, v->decals);
	if (ground != nullptr && state.marks && !ground->marks.empty()) out.marks = &ground->marks;
	else if (!out.water) out.decals = ground;
	if (!v->bodies.empty() && !out.water && !state.reduced) out.bodies = ByName(c.bodySets, v->bodies);
	if (!v->light.empty() && state.lights && !state.reduced) out.light = ByName(c.lights, v->light);
	if (!v->effect.empty() && !state.reduced && !state.hidden) out.effect = &v->effect;
	out.pulse = v->pulse && state.shake && !state.reduceMotion && !state.reduced;
	out.shake = v->shake.empty() ? nullptr : &v->shake;
	if (state.reduceMotion) out.flashScale = c.flashDim;
}

NukeEmitted EmitNuke(const NukePlan& plan, const Core::Fx::Vec3& at, float now, float seed, const NukeAdd& add) {
	LuaRandom rng(seed);
	Dice dice{rng};
	const float S = plan.scale;
	const float LS = std::pow(S, 0.25f);     // DESIGN: a larger blast lasts a little longer
	NukeEmitted out;
	for (const NukePlanLayer& e: plan.layers) {
		const NukeLayer& l = *e.layer;
		const bool hemi = l.shape == "hemi", ring = l.shape == "ring", column = l.shape == "column";
		const float n = static_cast<float>(e.count);
		const float drag = e.waved ? 0.0f : l.drag;
		KT1::FxDraw::ParticleAdd p;
		p.drag = drag;
		p.gravity = l.gravity * S;
		p.color = {l.color[0], l.color[1], l.color[2], l.color[3] * (l.pool == "flash" ? plan.flashScale : 1.0f)};
		for (int32_t i = 0; i < e.count; ++i) {
			const float k = static_cast<float>(i);
			p.birth = now + l.t0 + (l.dur > 0.0f ? l.dur * (k + rng.Unit()) / n : 0.0f);
			p.life = dice.In(l.life, LS);
			if (e.waved) {
				p.birth = now + plan.wave.t0;
				p.life = plan.wave.life;
			}
			p.lead = p.birth - now;
			p.size0 = dice.In(l.size0, S);
			p.size1 = dice.In(l.size1, S);
			const float a = ring ? TAU * (k + rng.Unit() * HALF) / n : TAU * rng.Unit();
			const float ca = std::cos(a), sa = std::sin(a);
			p.pos = at;
			const float sp = e.waved ? plan.wave.speed : dice.In(l.speed, S);
			if (hemi) {
				const float el = rng.Unit() * TAU / 4.0f;     // DESIGN: a quarter turn
				const float ce = std::cos(el), se = std::sin(el);
				const float r0 = dice.In(l.radius, S);
				p.pos = {at.x + r0 * ce * ca, at.y + r0 * se, at.z + r0 * ce * sa};
				p.vel.x = sp * ce * ca;
				p.vel.z = sp * ce * sa;
				p.vel.y = dice.In(l.up, S) + sp * se * HALF;
				p.life *= 1.0f - l.topShorter * se;
			} else {
				const float r0 = e.waved ? plan.wave.r0 : dice.In(l.radius, S);
				p.pos.x = at.x + r0 * ca;
				p.pos.z = at.z + r0 * sa;
				if (l.y0.given) p.pos.y = at.y + dice.In(l.y0, S);
				p.vel.x = l.tangent ? -sp * sa : sp * ca;
				p.vel.z = l.tangent ? sp * ca : sp * sa;
				if (l.height.given) {
					const float h = column ? (l.height.lo + (l.height.hi - l.height.lo) * (k + rng.Unit()) / n) * S : dice.In(l.height, S);
					p.vel.y = h * drag;
				} else {
					p.vel.y = dice.In(l.up, S);
				}
			}
			add(l, p);
			++out.total;
			out.last = std::max(out.last, p.birth + p.life - now);
		}
	}
	return out;
}

std::vector<NukeBodyNow> BodiesAt(const NukePlan& plan, float age) {
	std::vector<NukeBodyNow> out;
	if (!plan.ok || plan.bodies == nullptr) return out;
	for (const NukeBody& b: plan.bodies->bodies) {
		const float local = age - b.t0;
		if (local < 0.0f || local >= b.life) continue;
		const float grown = b.growS > 0.0f ? std::clamp(local / b.growS, 0.0f, 1.0f) : 1.0f;
		const bool placed = b.shape == "cap" || b.shape == "sphere";   // DESIGN: its h is where it sits, not how far it has risen
		NukeBodyNow now;
		now.body = &b;
		now.radius = (b.r0 + (b.r1 - b.r0) * grown) * plan.scale;
		now.height = (placed ? b.h : b.h * grown) * plan.scale;
		now.vert = now.radius;
		if (!b.stages.empty()) {   // a mesh body: the original's scale stages (port 21-037)
			const NukeMeshScale m = MeshScaleAt(b, local);
			now.radius = b.r0 * m.xz * plan.scale;
			now.vert = b.r0 * m.y * plan.scale;
			now.height = (b.h + m.rise) * plan.scale;
		}
		const float fadeIn = std::clamp(local / 0.3f, 0.0f, 1.0f);                       // DESIGN: as the decals fade in
		const float fadeS = b.life * 0.25f;                                              // DESIGN: gone over its last quarter
		const float fadeOut = fadeS > 0.0f ? std::clamp((b.life - local) / fadeS, 0.0f, 1.0f) : 1.0f;
		now.alpha = b.color[3] * fadeIn * fadeOut;
		if (b.fadeS > 0.0f) now.alpha = b.color[3] * std::clamp(1.0f - (local - b.fadeAt) / b.fadeS, 0.0f, 1.0f);
		now.shift = b.scroll * local - std::floor(b.scroll * local);
		if (b.shape == "dome" || b.shape == "flash") now.alpha *= plan.flashScale;       // DESIGN: a flash, dimmed under reduce motion
		out.push_back(now);
	}
	return out;
}

NukeMeshScale MeshScaleAt(const NukeBody& b, float local) {
	NukeMeshScale m;
	m.xz = m.y = b.k0;
	const size_t n = b.stages.size() / 5;
	for (size_t i = 0; i < n; ++i) {
		const float* s = &b.stages[i * 5];
		const float until = i + 1 < n ? std::min(local, b.stages[(i + 1) * 5]) : local;
		if (until <= s[0]) break;
		const float dt = until - s[0];
		m.xz += s[1] * dt;
		m.y += s[2] * dt;
		m.rise += s[3] * dt + 0.5f * s[4] * dt * dt;
	}
	m.xz = std::max(0.0f, m.xz);
	m.y = std::max(0.0f, m.y);
	return m;
}

bool SeeMark(float x, float z, float radius, const SeesPoint& sees) {
	const int n = std::max(1, std::min(MARK_POINTS, static_cast<int>(std::ceil(2.0f * radius / MARK_CELL))));
	for (int i = 0; i <= n; ++i)
		for (int k = 0; k <= n; ++k)
			if (sees(x - radius + 2.0f * radius * i / n, z - radius + 2.0f * radius * k / n)) return true;
	return false;
}

bool BodyShown(bool own, bool playable, bool sees, bool everyone) { return everyone || (own ? playable : sees); }

float BodyEnds(const NukePlan& plan) {
	float ends = 0.0f;
	if (plan.bodies != nullptr)
		for (const NukeBody& b: plan.bodies->bodies) ends = std::max(ends, b.t0 + b.life);
	if (plan.decals != nullptr)
		for (const NukeDecal& d: plan.decals->decals) ends = std::max(ends, d.life);
	if (plan.marks != nullptr)
		for (const NukeMark& m: *plan.marks) ends = std::max(ends, m.t0 + 1.0f);     // DESIGN: kept until they are laid
	return ends;
}

} // namespace KT1::FxFields
