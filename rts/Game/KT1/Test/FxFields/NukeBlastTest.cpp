/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 StrategicFx large blast player, engine-free, on a made-up set: the cases of the removed Lua (fx_nuke.lua). Run:
// python -I tools/engine/core_tests.py --tree rc-<yours> --only NUKE-

#include "../KT1Test.h"

#include "Game/KT1/Draw/FxCommon/FxParticles.h"
#include "Game/KT1/Draw/FxFields/NukeBlast.h"
#include "Game/KT1/Draw/FxFields/Strategic.h"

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

// flash (kept in fog), shock (a shock ring), dust (ground only), spray (water only), bits (extra), hits (units only)
NukeConfig Set() {
	NukeConfig c;
	c.layers = {Layer("flash", "flash", 1), Layer("shock", "smoke", 10), Layer("dust", "smoke", 10), Layer("spray", "smoke", 4),
		Layer("bits", "spark", 8), Layer("hits", "spark", 3)};
	c.layers[0].fog = true;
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

KT1_CASE("NUKE-LAUNCHER-RING", "the launcher ring clears a rising bank without changing its height on level ground") {
	const KT1::Core::Fx::Vec3 base{2750.0f, 42.0f, 1500.0f};
	const GroundAt slope{nullptr, [](void*, float x, float z) {
		return 42.0f + 0.04f * (x - 2750.0f) - 0.06f * (z - 1500.0f);
	}};
	const float grade = LauncherRingGrade(base, slope);
	KT1_CHECK(Near(grade, 0.07071f));
	// The NE arc at 6.5s after death, 2.2s into the first of the five-second rings.
	for (float endRadius: {228.0f, 308.0f}) {
		const float radius = 9.0f + (endRadius - 9.0f) * 2.2f / 5.0f;
		const float rise = grade * radius;
		KT1_CHECK(rise > 3.0f);
		KT1_CHECK(3.0f + 2.2f * LauncherRingSpeed(grade, 3.0f, endRadius, 5.0f) > rise);
	}
	const GroundAt flat{nullptr, [](void*, float, float) { return 42.0f; }};
	const GroundAt cliff{nullptr, [](void*, float, float) { return 142.0f; }};
	KT1_CHECK(LauncherRingGrade(base, flat) == 0.0f);
	KT1_CHECK(Near(LauncherRingGrade(base, cliff), 0.1f));
	KT1_CHECK(LauncherRingSpeed(0.009f, 3.0f, 308.0f, 5.0f) == 0.0f);
	KT1_CHECK(LauncherRingSpeed(grade, 3.0f, 308.0f, 0.0f) == 0.0f);
}

KT1_CASE("NUKE-LAYERS", "ground and water, unit hits, reduced and fog each keep their layers") {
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
	PlanNuke(c, "none", {}, p);
	KT1_CHECK(!p.ok);
}

KT1_CASE("NUKE-CUTOFFS", "each layer is asked for its own cut-off at every birth, not once at the hit; without one it is thrown from any height") {
	// PARITY: faf-re CEfxEmitter.cpp:91-99 (cut-off 0 or less: never; the boundary itself still emits), :550-560, :610-640, :1139 (each tick)
	NukeConfig c = Set();
	c.layers[1].cutoff = 1200.0f;                      // "shock", with births over 8 s
	c.layers[1].t0 = 0.0f;
	c.layers[1].dur = 8.0f;
	c.layers[1].life = {true, 1.0f, 1.0f};
	c.layers[4].cutoff = -8.0f;
	NukePlan p;
	KT1_CHECK_EQ(Planned(c, {}, p), std::string("flash shock dust bits "));   // no layer is left out by where the camera is at the hit
	KT1::FxDraw::ParticlePool pool;
	KT1::FxDraw::ParticlePoolConfig config;
	config.max = 4096;
	const auto alive = [&](float from, float to, int& cut, int& kept) {
		cut = kept = 0;
		for (int i = 0; i < pool.used; ++i) {
			const auto& s = pool.slots[i];
			if (s.color[3] != 0.5f || s.posBirth[3] <= from || s.posBirth[3] > to) continue;   // the marked layer only
			(s.velLife[3] > 0.0f ? kept : cut)++;
		}
	};
	const auto play = [&](float depthFirst, float depthLater) {
		KT1::FxDraw::InitPool(pool, config);
		KT1::FxDraw::BirthGate gate;
		EmitNuke(p, {0.0f, 0.0f, 0.0f}, 5.0f, 7.0f, [&](const NukeLayer& l, ParticleAdd a) {
			a.color.a = &l == &c.layers[1] ? 0.5f : 0.25f;
			gate.Add(pool, a, {0.0f, 0.0f, 0.0f}, l.cutoff, 5.0f + l.t0 + l.dur);
		});
		for (float t = 5.0f; t <= 16.0f; t += 0.25f)
			gate.Run(t, [&](const KT1::FxDraw::Vec3&, float cutoff) { return (t <= 9.0f ? depthFirst : depthLater) <= cutoff; });
		KT1_CHECK_EQ(gate.Waiting(), size_t(0));
	};
	int cut = 0, kept = 0;
	play(1201.0f, 1200.0f);                            // zoomed in after the hit, seen from 9.25 s on
	alive(0.0f, 6.85f, cut, kept);
	KT1_CHECK(cut > 0 && kept == 0);                   // more than 24 ticks before: never thrown
	alive(6.85f, 20.0f, cut, kept);                    // the last 24 ticks are made up for, the rest follows
	KT1_CHECK(cut == 0 && kept > 0);
	play(1200.0f, 1201.0f);                            // zoomed out: what is out lives on, no more comes
	alive(0.0f, 9.0f, cut, kept);
	KT1_CHECK(cut == 0 && kept > 0);
	alive(9.0f, 20.0f, cut, kept);
	KT1_CHECK(cut > 0 && kept == 0);
	int dead = 0;
	for (int i = 0; i < pool.used; ++i) dead += pool.slots[i].color[3] == 0.25f && pool.slots[i].velLife[3] <= 0.0f;
	KT1_CHECK_EQ(dead, 0);                             // no cut-off: from any height
}

KT1_CASE("NUKE-GATE-SLOT", "a slot that a later particle has taken is not cleared for the earlier one") {
	KT1::FxDraw::ParticlePool pool;
	KT1::FxDraw::ParticlePoolConfig config;
	config.max = 2;
	KT1::FxDraw::InitPool(pool, config);
	KT1::FxDraw::BirthGate gate;
	ParticleAdd a;
	a.birth = 1.0f;
	a.life = 1.0f;
	gate.Add(pool, a, {}, 10.0f, 1.0f);
	a.birth = 2.0f;                                    // the first has ended: its slot is free
	for (int i = 0; i < 2; ++i) KT1::FxDraw::AddParticle(pool, a);
	gate.Run(2.0f, [](const KT1::FxDraw::Vec3&, float) { return false; });
	KT1_CHECK(pool.slots[0].velLife[3] == 1.0f && pool.slots[1].velLife[3] == 1.0f);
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

KT1_CASE("NUKE-EFFECT", "a blast's own effect plays where it is seen, from any height: not in fog or reduced") {
	NukeConfig c = Set();
	NukePlan p;
	Planned(c, {}, p);
	KT1_CHECK(p.ok && p.effect == nullptr);            // none named: as before
	c.variants[0].effect = "flares";
	Planned(c, {}, p);
	KT1_CHECK(p.effect != nullptr && *p.effect == "flares");
	NukeState s;
	s.water = true;
	Planned(c, s, p);
	KT1_CHECK(p.effect != nullptr);
	s = {};
	s.reduced = true;
	Planned(c, s, p);
	KT1_CHECK(p.ok && p.effect == nullptr);
	s = {};
	Planned(c, s, p);
	KT1_CHECK(p.effect != nullptr);
}

KT1_CASE("NUKE-HIDDEN", "a blast whose emitters ask to be seen leaves its marks where nobody sees it, without its layers and effect") {
	NukeConfig c = Set();
	c.variants[0].effect = "flares";
	NukePlan p;
	NukeState s;
	s.hidden = true;
	KT1_CHECK_EQ(Planned(c, s, p), std::string());
	KT1_CHECK(p.ok && p.effect == nullptr && p.decals != nullptr);
	s.hidden = false;
	KT1_CHECK(!Planned(c, s, p).empty() && p.effect != nullptr && p.decals != nullptr);
}

KT1_CASE("NUKE-UNSEEN", "another side sees a mark once it has vision of any part of the mark's square") {
	int asked = 0;
	const auto none = [&](float, float) { ++asked; return false; };
	KT1_CHECK(!SeeMark(1000.0f, 2000.0f, 300.0f, none) && asked > 1 && asked <= (MARK_POINTS + 1) * (MARK_POINTS + 1));
	const auto east = [](float x, float) { return x >= 1290.0f; };          // the rim only, not the centre
	KT1_CHECK(SeeMark(1000.0f, 2000.0f, 300.0f, east));
	KT1_CHECK(!SeeMark(1000.0f, 2000.0f, 200.0f, east));
	const auto corner = [](float x, float z) { return x <= 701.0f && z <= 1701.0f; };
	KT1_CHECK(SeeMark(1000.0f, 2000.0f, 300.0f, corner));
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

KT1_CASE("NUKE-BODIES-GATE", "water and reduced keep the bodies; a height does not. Own side: in the playable area; another: while it sees their place") {
	const NukeConfig c = Set();
	NukePlan p;
	NukeState s;
	Planned(c, s, p);
	KT1_CHECK(p.bodies != nullptr);
	s.water = true;
	Planned(c, s, p);
	KT1_CHECK(p.ok && p.bodies == nullptr && BodiesAt(p, 0.5f).empty());
	KT1_CHECK(BodyShown(true, true, false) && !BodyShown(true, false, true));
	KT1_CHECK(BodyShown(false, false, true) && !BodyShown(false, true, false));
	KT1_CHECK(BodyShown(false, false, false, true) && BodyShown(true, false, false, true));   // a nuclear blast: everyone, in fog too
	s = {};
	s.reduced = true;
	Planned(c, s, p);
	KT1_CHECK(p.bodies == nullptr);
	s = {};
	Planned(c, s, p);
	KT1_CHECK(p.ok && p.bodies != nullptr);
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

// PARITY: effects/Entities/UEFNukeEffectController01/UEFNukeEffectController01_script.lua:50-52 lays its crater and burn with no look at
// water; engine/Sim.lua:211-224: 50 and 60 map units over the full width, a cut-off of 1200, for good (life 0)
KT1_CASE("NUKE-MARKS", "a set's own marks take the place of its discs when the ground decals take them, in water too") {
	NukeConfig c = Set();
	c.decalSets[0].marks = {{0.5f, 400.0f, 0.0f, 9600.0f, true}, {0.5f, 480.0f, 0.0f, 9600.0f, false}};
	NukePlan p;
	PlanNuke(c, "big", {}, p);
	KT1_CHECK(p.marks == nullptr && p.decals != nullptr);     // no ground decals: the discs stand in
	NukeState s;
	s.marks = true;
	for (const bool water : {false, true}) {
		s.water = water;
		PlanNuke(c, "big", s, p);
		KT1_CHECK(p.decals == nullptr && p.marks != nullptr && p.marks->size() == 2);
		KT1_CHECK(BodyEnds(p) > 0.5f);                        // the blast is kept until they are laid
	}
	s.decals = false;
	PlanNuke(c, "big", s, p);
	KT1_CHECK(p.decals == nullptr && p.marks == nullptr);
	s.decals = true;
	PlanNuke(Set(), "big", {}, p);
	KT1_CHECK(p.marks == nullptr && p.decals != nullptr);     // a set without marks keeps its discs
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

// PARITY: SIFExperimentalStrategicDeath01_script.lua:53-61 (0.3 of its scale a second for 170 ticks, then 0.01) and effects/mesh.fx
// NukeQuantum (whole for 150 ticks, gone 40 later; its texture moves by 0.006 a tick)
KT1_CASE("NUKE-SHELL", "a shell grows by its stages, keeps its whole colour until its own fade, and its texture moves") {
	NukeConfig c;
	NukeBody shell;
	shell.name = "shell";
	shell.shape = "shell";
	shell.life = 19.0f;
	shell.r0 = 10.0f;
	shell.color[3] = 0.5f;
	shell.stages = {0.0f, 0.3f, 0.3f, 0.0f, 0.0f, 17.0f, 0.01f, 0.01f, 0.0f, 0.0f};
	shell.texture = "shell.png";
	shell.scroll = 0.06f;
	shell.fadeAt = 15.0f;
	shell.fadeS = 4.0f;
	c.bodySets.push_back({"lch_dz", {shell}});
	NukeVariant v;
	v.name = v.bodies = "lch_dz";
	c.variants.push_back(v);
	NukePlan p;
	PlanNuke(c, "lch_dz", {}, p);
	KT1_CHECK(p.ok && Near(BodyEnds(p), 19.0f));
	const auto at = [&](float age) {
		const std::vector<NukeBodyNow> now = BodiesAt(p, age);
		return now.empty() ? NukeBodyNow{} : now[0];
	};
	KT1_CHECK(Near(at(0.0f).radius, 10.0f) && Near(at(0.0f).alpha, 0.5f) && Near(at(0.0f).shift, 0.0f));
	KT1_CHECK(Near(at(10.0f).radius, 40.0f) && Near(at(10.0f).vert, 40.0f) && Near(at(10.0f).shift, 0.6f));
	KT1_CHECK(Near(at(15.0f).alpha, 0.5f) && Near(at(17.0f).alpha, 0.25f) && Near(at(17.0f).radius, 61.0f));
	KT1_CHECK(Near(at(18.0f).radius, 61.1f) && Near(at(18.0f).shift, 0.08f));
	KT1_CHECK(BodiesAt(p, 19.0f).empty());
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
