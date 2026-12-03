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
	NukeVariant v;
	v.name = "big";
	v.decals = "soot";
	v.light = "big";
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

} // namespace

KT1_CASE("NUKE-LAYERS", "ground and water, unit hits, reduced, fog and far each keep their layers") {
	const NukeConfig c = Set();
	NukePlan p;
	NukeState s;
	KT1_CHECK_EQ(Planned(c, s, p), std::string("flash shock dust bits "));
	KT1_CHECK(p.ok && p.decals != nullptr && p.light != nullptr && p.pulse);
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
