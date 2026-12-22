/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 StrategicFx large blast player, engine-free, on a made-up set: the cases of the removed Lua (fx_nuke.lua). Run:
// python -I tools/engine/core_tests.py --tree rc-<yours> --only NUKE-

#include "../KT1Test.h"

#include "Game/KT1/Draw/FxFields/NukeBlast.h"

#include <cmath>
#include <vector>

using namespace KT1::FxFields;
using KT1::FxDraw::ParticleAdd;

namespace {

bool Near(float a, float b) { return std::fabs(a - b) < 1e-3f; }

NukeLayer Layer(const char* id, const char* pool, int count) {
	NukeLayer l;
	l.id = id;
	l.pool = pool;
	l.shape = "ring";
	l.count = count;
	l.life = {true, 2.0f, 3.0f};
	l.size0 = {true, 10.0f, 20.0f};
	l.speed = {true, 50.0f, 60.0f};
	l.drag = 0.5f;
	return l;
}

// flash (kept far and in fog), shock (a shock ring), dust (ground only), spray (water only), bits (extra), hits (units only)
NukeConfig Set() {
	NukeConfig c;
	c.layers = {Layer("flash", "flash", 1), Layer("shock", "smoke", 10), Layer("dust", "smoke", 10), Layer("spray", "smoke", 4),
		Layer("bits", "spark", 8), Layer("hits", "spark", 3)};
	c.layers[0].far = c.layers[0].fog = true;
	c.layers[2].ground = true;
	c.layers[3].water = true;
	c.layers[4].extra = true;
	c.layers[5].unitOnly = true;
	c.shock = {"shock"};
	c.decalSets = {{"soot", {{}}}};
	c.lights = {{"big", 1.0f, 100.0f}};
	NukeBody dome; dome.name = "dome"; dome.shape = "dome"; dome.t0 = 0.0f; dome.growS = 0.94f; dome.life = 2.73f; dome.r0 = 120.0f; dome.r1 = 1470.0f;
	NukeBody ring; ring.name = "shock"; ring.shape = "ring"; ring.growS = 2.73f; ring.life = 2.73f; ring.r0 = 140.0f; ring.r1 = 1680.0f;
	NukeBody stem; stem.name = "stem"; stem.shape = "stem"; stem.growS = 4.7f; stem.life = 9.45f; stem.r0 = 100.0f; stem.r1 = 441.0f; stem.h = 945.0f;
	NukeBody cap; cap.name = "cap"; cap.shape = "cap"; cap.t0 = 4.7f; cap.growS = 1.5f; cap.life = 4.75f; cap.r0 = 441.0f; cap.r1 = 735.0f; cap.h = 945.0f;
	NukeBody sphere; sphere.name = "distortion"; sphere.shape = "sphere"; sphere.growS = 0.3f; sphere.life = 1.26f; sphere.r0 = 50.0f; sphere.r1 = 336.0f;
	sphere.h = 168.0f; sphere.color[3] = 0.18f;
	c.bodySets = {{"main", {dome, ring, stem, cap, sphere}}};
	NukeVariant v;
	v.name = "big";
	v.decals = "soot";
	v.light = "big";
	v.bodies = "main";
	v.layers = {0, 1, 2, 3, 4, 5};
	v.pulse = true;
	c.variants = {v};
	v.name = "tiered";
	v.tierMid = 3500.0f;
	v.tierFar = 6000.0f;
	c.variants.push_back(v);
	return c;
}

std::string Ids(const NukePlan& p) {
	std::string s;
	for (const NukePlanLayer& l: p.layers) s += l.layer->id + " ";
	return s;
}

std::string Planned(const NukeConfig& c, const NukeState& s, NukePlan& p, const char* name = "big") {
	PlanNuke(c, name, s, p);
	return Ids(p);
}

std::vector<ParticleAdd> Emitted(const NukePlan& p, float seed, NukeEmitted& out) {
	std::vector<ParticleAdd> list;
	out = EmitNuke(p, {0.0f, 0.0f, 0.0f}, 5.0f, seed, [&](const NukeLayer&, const ParticleAdd& a) { list.push_back(a); });
	return list;
}

const NukeBodyNow* FindBody(const std::vector<NukeBodyNow>& list, const char* name) {
	for (const NukeBodyNow& b: list)
		if (b.body != nullptr && b.body->name == name) return &b;
	return nullptr;
}

} // namespace

KT1_CASE("NUKE-LAYERS", "ground and water, unit hits, reduced, fog and far each keep their layers") {
	const NukeConfig c = Set();
	NukePlan p;
	NukeState s;
	KT1_CHECK_EQ(Planned(c, s, p), std::string("flash shock dust bits "));
	KT1_CHECK(p.ok && p.decals != nullptr && p.light != nullptr && p.pulse);
	KT1_CHECK(p.shake == nullptr);     // no phases of its own: the config's pulse
	s.water = true;
	KT1_CHECK_EQ(Planned(c, s, p), std::string("flash shock spray bits "));
	KT1_CHECK(p.decals == nullptr);
	s = {};
	s.unitHit = true;
	KT1_CHECK_EQ(Planned(c, s, p), std::string("flash shock dust bits hits "));
	s = {};
	s.reduced = true;
	KT1_CHECK_EQ(Planned(c, s, p), std::string("flash shock dust "));
	KT1_CHECK(p.layers[1].count == 4 && p.light == nullptr && !p.pulse);
	s = {};
	s.fogged = true;
	KT1_CHECK_EQ(Planned(c, s, p), std::string("flash "));
	KT1_CHECK(p.decals == nullptr && !p.pulse);
	s = {};
	s.dist = 9001.0f;
	KT1_CHECK_EQ(Planned(c, s, p), std::string("flash "));
	PlanNuke(c, "none", {}, p);
	KT1_CHECK(!p.ok);
}

KT1_CASE("NUKE-TIERS", "a tiered blast: past its middle distance the flash only, past far or in the overview nothing") {
	const NukeConfig c = Set();
	NukePlan p;
	NukeState s;
	s.dist = 1000.0f;
	KT1_CHECK_EQ(Planned(c, s, p, "tiered"), std::string("flash shock dust bits "));
	s.dist = 4000.0f;
	KT1_CHECK_EQ(Planned(c, s, p, "tiered"), std::string("flash "));
	s.dist = 7000.0f;
	Planned(c, s, p, "tiered");
	KT1_CHECK(!p.ok);
	s.dist = 1000.0f;
	s.overview = true;
	Planned(c, s, p, "tiered");
	KT1_CHECK(!p.ok);
}

KT1_CASE("NUKE-SWITCHES", "lights, decals, shake and reduce motion") {
	const NukeConfig c = Set();
	NukePlan p;
	NukeState s;
	s.lights = s.decals = s.shake = false;
	Planned(c, s, p);
	KT1_CHECK(p.light == nullptr && p.decals == nullptr && !p.pulse);
	s = {};
	s.reduceMotion = true;
	Planned(c, s, p);
	KT1_CHECK(!p.pulse && Near(p.flashScale, 0.35f));
}

KT1_CASE("NUKE-EFFECT", "a blast's own effect plays where it is seen near by: not in fog, far off, in the overview or reduced") {
	NukeConfig c = Set();
	NukePlan p;
	Planned(c, {}, p);
	KT1_CHECK(p.ok && p.effect == nullptr);            // none named: as before
	c.variants[0].effect = c.variants[1].effect = "flares";
	Planned(c, {}, p);
	KT1_CHECK(p.effect != nullptr && *p.effect == "flares");
	NukeState s;
	s.water = true;
	Planned(c, s, p);
	KT1_CHECK(p.effect != nullptr);
	for (int k = 0; k < 4; ++k) {
		s = {};
		if (k == 0) s.fogged = true;
		if (k == 1) s.reduced = true;
		if (k == 2) s.overview = true;
		if (k == 3) s.dist = 9001.0f;
		Planned(c, s, p);
		KT1_CHECK(p.ok && p.effect == nullptr);
	}
	s = {};
	s.dist = 7000.0f;                                  // past the last distance of a tiered blast
	Planned(c, s, p, "tiered");
	KT1_CHECK(!p.ok && p.effect == nullptr);
}

KT1_CASE("NUKE-SEED", "the same seed gives the same particles, another seed others; the plan's count is emitted") {
	const NukeConfig c = Set();
	NukePlan p;
	PlanNuke(c, "big", {}, p);
	NukeEmitted out, again, other;
	const auto a = Emitted(p, 12345.0f, out), b = Emitted(p, 12345.0f, again), d = Emitted(p, 999.0f, other);
	KT1_CHECK_EQ(a.size(), 29u);
	KT1_CHECK_EQ(out.total, 29);
	bool same = true, different = false;
	for (size_t i = 0; i < a.size(); ++i) {
		same = same && a[i].vel.x == b[i].vel.x && a[i].life == b[i].life;
		different = different || a[i].vel.x != d[i].vel.x;
		KT1_CHECK(a[i].life >= 2.0f && a[i].life <= 3.0f && a[i].birth >= 5.0f);
	}
	KT1_CHECK(same && different && out.last >= 2.0f && out.last <= 3.0f);
	KT1_CHECK(NukeSeed(100.0f, 200.0f, 5) != NukeSeed(101.0f, 200.0f, 5) && NukeSeed(1.0f, 2.0f, 3) >= 1.0f);
}

KT1_CASE("NUKE-WAVE", "a damage zone in bands paces the shock ring; at once, it keeps its own look") {
	const NukeWave w = WaveOf(216.0f, 20, 2.0f, 0.0f);
	KT1_CHECK(w.on && Near(w.r0, 10.8f) && Near(w.speed, 108.0f) && Near(w.reach, 216.0f) && Near(w.life, 1.9f));
	KT1_CHECK(!WaveOf(216.0f, 20, 0.0f, 0.0f).on && !WaveOf(216.0f, 1, 2.0f, 0.0f).on && !WaveOf(0.0f, 20, 2.0f, 0.0f).on);
	const NukeConfig c = Set();
	NukeState s;
	s.wave = w;
	NukePlan p;
	PlanNuke(c, "big", s, p);
	KT1_CHECK(p.layers[1].waved && !p.layers[2].waved);
	NukeEmitted out;
	const auto list = Emitted(p, 12345.0f, out);
	const ParticleAdd& ring = list[1];
	KT1_CHECK(Near(std::hypot(ring.vel.x, ring.vel.z), 108.0f) && Near(ring.life, 1.9f) && Near(ring.drag, 0.0f) && Near(ring.birth, 5.0f));
}

KT1_CASE("NUKE-BODIES-GROW", "the dome grows over 0.94s and is gone at its life; a scale of 2 doubles the radii") {
	const NukeConfig c = Set();
	NukePlan p;
	PlanNuke(c, "big", {}, p);
	KT1_CHECK(p.ok && p.bodies != nullptr);
	const std::vector<NukeBodyNow> start = BodiesAt(p, 0.0f);
	const NukeBodyNow* dome0 = FindBody(start, "dome");
	KT1_CHECK(dome0 != nullptr && Near(dome0->radius, 120.0f));
	const std::vector<NukeBodyNow> mid = BodiesAt(p, 0.47f);
	const NukeBodyNow* dome = FindBody(mid, "dome");
	KT1_CHECK(dome != nullptr && Near(dome->radius, 795.0f) && Near(dome->alpha, 1.0f));
	const std::vector<NukeBodyNow> rising = BodiesAt(p, 2.35f);
	const NukeBodyNow* stem = FindBody(rising, "stem");
	KT1_CHECK(stem != nullptr && Near(stem->height, 472.5f) && Near(stem->radius, 270.5f));
	KT1_CHECK(FindBody(BodiesAt(p, 2.73f), "dome") == nullptr && FindBody(BodiesAt(p, 4.6f), "cap") == nullptr);
	KT1_CHECK(BodiesAt(p, 9.46f).empty() && !BodiesAt(p, 9.44f).empty());
	const std::vector<NukeBodyNow> topping = BodiesAt(p, 4.7f);
	const NukeBodyNow* cap = FindBody(topping, "cap");
	KT1_CHECK(cap != nullptr && Near(cap->height, 945.0f) && Near(cap->radius, 441.0f));
	const std::vector<NukeBodyNow> early = BodiesAt(p, 0.3f);
	const NukeBodyNow* sphere = FindBody(early, "distortion");
	KT1_CHECK(sphere != nullptr && Near(sphere->radius, 336.0f) && Near(sphere->height, 168.0f) && Near(sphere->alpha, 0.18f));
	NukeConfig twice = Set();
	twice.variants[0].scale = 2.0f;
	NukePlan wide;
	PlanNuke(twice, "big", {}, wide);
	const std::vector<NukeBodyNow> grown = BodiesAt(wide, 0.47f);
	const NukeBodyNow* big = FindBody(grown, "dome");
	KT1_CHECK(big != nullptr && Near(big->radius, 1590.0f));
}

KT1_CASE("NUKE-BODIES-GATE", "water, far, fog, the overview and reduced keep the bodies; a tiered blast past its far tier is nothing") {
	const NukeConfig c = Set();
	NukePlan p;
	NukeState s;
	Planned(c, s, p);
	KT1_CHECK(p.bodies != nullptr);
	s.water = true;
	Planned(c, s, p);
	KT1_CHECK(p.ok && p.bodies == nullptr && BodiesAt(p, 0.5f).empty());
	s = {};
	s.fogged = true;
	Planned(c, s, p);
	KT1_CHECK(p.bodies == nullptr);
	s = {};
	s.reduced = true;
	Planned(c, s, p);
	KT1_CHECK(p.bodies == nullptr);
	s = {};
	s.dist = 9001.0f;
	Planned(c, s, p);
	KT1_CHECK(p.ok && p.bodies == nullptr && p.far);
	s = {};
	s.overview = true;
	Planned(c, s, p);
	KT1_CHECK(p.ok && p.bodies == nullptr);
	s.dist = 7000.0f;
	s.overview = false;
	Planned(c, s, p, "tiered");
	KT1_CHECK(!p.ok && p.bodies == nullptr);
}

KT1_CASE("NUKE-BODIES-ENDS", "the plan ends with its last body, unless a decal outlives it") {
	const NukeConfig c = Set();
	NukePlan p;
	PlanNuke(c, "big", {}, p);
	KT1_CHECK(Near(BodyEnds(p), 9.45f));
	NukeConfig crater = Set();
	crater.decalSets[0].decals[0].life = 157.5f;
	PlanNuke(crater, "big", {}, p);
	KT1_CHECK(Near(BodyEnds(p), 157.5f));
	PlanNuke(c, "none", {}, p);
	KT1_CHECK(Near(BodyEnds(p), 0.0f));
}

namespace {
// the strategic warhead's fireball dome (port 21-037), as fx_nuke.lua gives it: UniformScale 17 x 8 elmos, Lifetime 45, three
// stages of UEFNukeEffect01's script (ticks 0, 40, 90 of 0.1 s)
NukeConfig MeshSet(float scale) {
	NukeConfig c;
	NukeBody dome; dome.name = "dome"; dome.shape = "dome"; dome.t0 = 0.2f; dome.life = 45.0f; dome.r0 = 136.0f; dome.h = -40.0f;
	dome.stages = {0.0f, 0.3f, 0.3f, 2.0f, 0.0f,   4.0f, -0.01f, -0.12f, 24.0f, -4.0f,   9.0f, -0.1f, -0.1f, 4.0f, -4.0f};
	NukeBody plume; plume.name = "plume"; plume.shape = "plume"; plume.life = 26.0f; plume.r0 = 49.832f; plume.k0 = 0.229f;
	plume.stages = {0.0f, 0.223f, 0.223f, 4.28f, 0.0f,   2.4f, 0.086f, 0.086f, 4.28f, 0.0f};
	c.bodySets = {{"mesh", {dome, plume}}};
	NukeVariant v; v.name = "mesh"; v.bodies = "mesh"; v.scale = scale;
	c.variants = {v};
	return c;
}
}

KT1_CASE("NUKE-MESH-STAGES", "the dome swells 0.3 a second to 2.2 x at 4 s, flattens to 2.15 x 1.6 by 9 s, then shrinks to nothing") {
	NukeBody dome = MeshSet(1.0f).bodySets[0].bodies[0];
	NukeMeshScale m = MeshScaleAt(dome, 0.0f);
	KT1_CHECK(Near(m.xz, 1.0f) && Near(m.y, 1.0f) && Near(m.rise, 0.0f));
	m = MeshScaleAt(dome, 2.0f);
	KT1_CHECK(Near(m.xz, 1.6f) && Near(m.y, 1.6f) && Near(m.rise, 4.0f));
	m = MeshScaleAt(dome, 4.0f);
	KT1_CHECK(Near(m.xz, 2.2f) && Near(m.y, 2.2f) && Near(m.rise, 8.0f));
	m = MeshScaleAt(dome, 9.0f);
	KT1_CHECK(Near(m.xz, 2.15f) && Near(m.y, 1.6f) && Near(m.rise, 8.0f + 120.0f - 50.0f));
	m = MeshScaleAt(dome, 20.0f);
	KT1_CHECK(Near(m.xz, 1.05f) && Near(m.y, 0.5f));
	m = MeshScaleAt(dome, 30.0f);
	KT1_CHECK(Near(m.xz, 0.05f) && Near(m.y, 0.0f));
	KT1_CHECK(Near(MeshScaleAt(dome, 40.0f).xz, 0.0f));
}

KT1_CASE("NUKE-MESH-PLAN", "a planned mesh body: absent before its t0, r0 times its stage scale, the plan's scale on top, gone at its life") {
	const NukeConfig c = MeshSet(1.0f);
	NukePlan p;
	PlanNuke(c, "mesh", {}, p);
	KT1_CHECK(p.ok && p.bodies != nullptr);
	KT1_CHECK(FindBody(BodiesAt(p, 0.1f), "dome") == nullptr);
	const std::vector<NukeBodyNow> swollen = BodiesAt(p, 4.2f);
	const NukeBodyNow* dome = FindBody(swollen, "dome");
	KT1_CHECK(dome != nullptr && Near(dome->radius, 299.2f) && Near(dome->vert, 299.2f) && Near(dome->height, -32.0f));
	const std::vector<NukeBodyNow> flat = BodiesAt(p, 9.2f);
	dome = FindBody(flat, "dome");
	KT1_CHECK(dome != nullptr && Near(dome->radius, 292.4f) && Near(dome->vert, 217.6f));
	KT1_CHECK(FindBody(BodiesAt(p, 45.2f), "dome") == nullptr && FindBody(BodiesAt(p, 45.1f), "dome") != nullptr);
	NukePlan wide;
	const NukeConfig twice = MeshSet(2.0f);   // the plan points into its config
	PlanNuke(twice, "mesh", {}, wide);
	const std::vector<NukeBodyNow> big = BodiesAt(wide, 4.2f);
	KT1_CHECK(FindBody(big, "dome") != nullptr && Near(FindBody(big, "dome")->radius, 598.4f));
	KT1_CHECK(Near(BodyEnds(p), 45.2f));
}

KT1_CASE("NUKE-MESH-PLUME", "a plume starts at its set factor 0.229 and steps its rate at 2.4 s") {
	const NukeBody plume = MeshSet(1.0f).bodySets[0].bodies[1];
	KT1_CHECK(Near(MeshScaleAt(plume, 0.0f).xz, 0.229f));
	KT1_CHECK(Near(MeshScaleAt(plume, 2.4f).xz, 0.229f + 0.223f * 2.4f));
	KT1_CHECK(Near(MeshScaleAt(plume, 4.4f).xz, 0.229f + 0.223f * 2.4f + 0.086f * 2.0f));
	KT1_CHECK(Near(MeshScaleAt(plume, 2.4f).rise, 4.28f * 2.4f));
}

KT1_CASE("NUKE-LAUNCH-PARTS", "a launch layer marked from the order plays then and only then; the others wait for the lift-off") {
	std::vector<NukeLayer> layers{Layer("vapour", "smoke", 6), Layer("dust", "smoke", 4), Layer("flame", "glow", 2)};
	NukePlan order, lift;
	PlanLaunch(layers, true, order);
	PlanLaunch(layers, false, lift);
	KT1_CHECK(order.layers.empty() && Ids(lift) == "vapour dust flame ");   // no mark: all as before, at the lift-off
	layers[0].fromOrder = true;
	PlanLaunch(layers, true, order);
	PlanLaunch(layers, false, lift);
	KT1_CHECK(Ids(order) == "vapour " && Ids(lift) == "dust flame ");
	NukeEmitted out;
	KT1_CHECK_EQ(Emitted(order, 7.0f, out).size(), size_t(6));
	KT1_CHECK_EQ(Emitted(lift, 7.0f, out).size(), size_t(6));
}
