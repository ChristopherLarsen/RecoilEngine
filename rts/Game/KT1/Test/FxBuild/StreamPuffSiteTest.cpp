/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild Core tests: the reclaim stream, the fog death puff and the site ghost's rules (LUA-FREE D15).

#include <string>
#include <vector>

#include "Game/KT1/Test/FxBuild/FxBuildTestRig.h"

using namespace FxBuildTest;

namespace {

ReclaimPair Pair(int32_t builder = 4, bool moving = false) { return {builder, {100, 20, 0}, {0, 0, 0}, 20, moving}; }

struct Rig {
	ReclaimConfig c;
	ReclaimState s;
	ReclaimMemory memory;

	Rig() { InitReclaim(s, c); }
	void Step(int32_t version, const std::vector<ReclaimPair>& pairs, float delta) {
		StepReclaim(s, c, version, pairs, delta, memory);
	}
	void Build(int32_t version) { BuildVertices(s, c, version, memory, {1, 0, 0}, {0, 1, 0}); }
};

} // namespace

KT1_CASE("FXR-DUST", "dust: 640 grey motes a second from a disc on the target, 18 corners each, a step at most 0.1 s") {
	Rig rig;
	rig.Step(1, {Pair()}, 1.0f);
	KT1_CHECK_EQ(rig.s.particles.size(), size_t(64));
	KT1_CHECK_EQ(rig.s.stats.parts, 64u);
	KT1_CHECK_EQ(rig.s.stats.emitters, 1u);
	KT1_CHECK_EQ(rig.s.stats.spawned, 64u);
	bool shaped = true;
	for (const ReclaimParticle& p : rig.s.particles) {
		const float dx = p.from.x, dy = p.from.y - 4, dz = p.from.z;
		shaped = shaped && std::sqrt(dx * dx + dy * dy + dz * dz) <= 20 * 0.35f * 1.2f && p.rgb[0] == p.rgb[1] &&
			Near(p.rgb[2], p.rgb[0] * 0.97f) && p.life >= 0.125f && p.life <= 0.1875f && p.size >= 0.21f && p.size <= 0.455f;
	}
	KT1_CHECK(shaped);
	rig.Build(1);
	KT1_CHECK_EQ(rig.s.vertices.size(), size_t(64 * 18));
	KT1_CHECK(Near(rig.s.vertices[0].rgba[3], 0.8f));
	rig.Step(1, {Pair()}, 0.1f);
	KT1_CHECK_EQ(rig.s.particles.size(), size_t(64));          // the first have reached the nozzle
}

KT1_CASE("FXR-DISABLE", "disabling a paused stream drops all old particles and source positions") {
	Rig rig;
	rig.Step(1, {Pair()}, 0.1f);
	rig.Build(1);
	KT1_CHECK(!rig.s.vertices.empty() && !rig.memory.nozzles.empty());
	rig.Step(0, {Pair()}, 0.0f);
	KT1_CHECK(rig.s.vertices.empty() && rig.s.particles.empty() && rig.s.emitters.empty() && rig.memory.nozzles.empty());
	rig.Step(1, {}, 0.0f);
	rig.Build(1);
	KT1_CHECK(rig.s.vertices.empty() && rig.s.particles.empty());
}

KT1_CASE("FXR-DEBRIS", "debris: 70 flakes a second in palette or ember colours, one quad each") {
	Rig rig;
	rig.Step(2, {Pair()}, 0.1f);
	KT1_CHECK_EQ(rig.s.particles.size(), size_t(7));
	bool coloured = true;
	for (const ReclaimParticle& p : rig.s.particles) {
		coloured = coloured && p.rgb[0] >= 0.05f * 0.85f && p.rgb[0] <= 0.62f * 1.15f && p.aspect >= 0.45f &&
			p.aspect <= 1.0f && p.from.y >= -0.3f * 20 - 0.001f;
	}
	KT1_CHECK(coloured);
	rig.Build(2);
	KT1_CHECK_EQ(rig.s.vertices.size(), size_t(7 * 6));
}

KT1_CASE("FXR-STOP", "a moving builder emits nothing; a stopped one's particles fly on to its last nozzle") {
	Rig rig;
	rig.Step(1, {Pair(4, true)}, 0.1f);
	KT1_CHECK_EQ(rig.s.particles.size(), size_t(0));
	rig.Step(1, {Pair()}, 0.05f);
	const size_t flying = rig.s.particles.size();
	KT1_CHECK(flying > 0);
	rig.Step(1, {}, 0.01f);
	KT1_CHECK_EQ(rig.s.particles.size(), flying);
	rig.Build(1);
	KT1_CHECK(!rig.s.vertices.empty());
	rig.Step(1, {}, 0.1f);
	rig.Step(1, {}, 0.1f);
	KT1_CHECK(rig.s.particles.empty() && rig.memory.nozzles.empty());
}

KT1_CASE("FXR-NOZZLES", "reclaim particles follow their own tool, including a stopped tool's last position") {
	Rig rig;
	rig.c.versions[0].rate = 24.0f;
	ReclaimPair a = Pair(), b = Pair();
	a.nozzle.z = -20;
	b.nozzle.z = 20;
	b.slot = 1;
	rig.Step(1, {a, b}, 0.0625f);   // one particle and half a credit per nozzle
	KT1_CHECK_EQ(rig.s.particles.size(), size_t(2));
	if (rig.s.particles.size() != 2) return;
	KT1_CHECK(rig.s.particles[0].slot == 0 && rig.s.particles[1].slot == 1);
	a.nozzle.z = -40;
	rig.Step(1, {a}, 0.0f);
	KT1_CHECK_EQ(rig.s.emitters.size(), size_t(1));
	KT1_CHECK_EQ(rig.memory.nozzles.size(), size_t(2));
	rig.Build(1);
	KT1_CHECK_EQ(rig.s.vertices.size(), size_t(36));
	if (rig.s.vertices.size() != 36) return;
	// The rig's camera axes leave z unchanged on every quad corner.
	for (size_t i = 0; i < 2; ++i) {
		const auto& p = rig.s.particles[i];
		float share = 0;
		const auto at = PlaceParticle(rig.c.versions[0], p, i == 0 ? a.nozzle : b.nozzle, p.t, share);
		KT1_CHECK(Near(rig.s.vertices[18 * i].pos[2], at.z));
	}
	rig.Step(1, {}, 0.1f);
	rig.Step(1, {}, 0.1f);
	KT1_CHECK(rig.s.particles.empty() && rig.memory.nozzles.empty());
}

KT1_CASE("FXR-CAPS", "at most max_total particles and the nearest max_emitters reclaimers; version 0 empties the stream") {
	Rig rig;
	rig.c.max_total = 10;
	rig.c.max_emitters = 1;
	InitReclaim(rig.s, rig.c);
	rig.Step(1, {Pair(4), Pair(5)}, 0.1f);
	KT1_CHECK_EQ(rig.s.particles.size(), size_t(10));
	KT1_CHECK(rig.s.particles[9].builder == 4);
	KT1_CHECK_EQ(rig.s.stats.emitters, 2u);
	rig.Step(0, {Pair(4)}, 0.1f);
	KT1_CHECK(rig.s.particles.empty() && rig.s.emitters.empty());
}

KT1_CASE("FXR-PATH", "a particle starts where it spawned and ends in the nozzle, turning in the vortex") {
	const ReclaimConfig c;
	ReclaimParticle p;
	p.from = {0, 0, 0};
	p.life = 2;
	p.side = 1;
	float share = 0;
	for (const int version : {0, 1}) {
		const Fx::Vec3 start = PlaceParticle(c.versions[version], p, {100, 20, 0}, 0, share);
		KT1_CHECK(At(start, 0, 0, 0) && Near(share, 0));
		const Fx::Vec3 end = PlaceParticle(c.versions[version], p, {100, 20, 0}, 2, share);
		KT1_CHECK(At(end, 100, 20, 0, 0.01f) && Near(share, 1));
	}
	const Fx::Vec3 turned = PlaceParticle(c.versions[2], p, {100, 0, 0}, 0, share);
	KT1_CHECK(Near(std::hypot(turned.y, turned.z), 8.0f, 0.01f));
}

KT1_CASE("FXR-VORTEX-LINES", "only the vortex draws a faint line along each stream, brighter at the nozzle") {
	const ReclaimConfig c;
	const std::vector<ReclaimPair> pairs = {Pair(4), Pair(5)};
	std::vector<ReclaimVertex> lines;
	VortexLines(c, 1, pairs, lines);
	KT1_CHECK(lines.empty());
	VortexLines(c, 3, pairs, lines);
	KT1_CHECK_EQ(lines.size(), size_t(4));
	KT1_CHECK(Near(lines[0].pos[1], 4) && Near(lines[0].rgba[3], 0.05f));
	KT1_CHECK(Near3(lines[1].pos, 100, 20, 0) && Near(lines[1].rgba[3], 0.35f));
}

KT1_CASE("FXR-VORTEX-MOVING", "a moving builder has no ribbon even when another stream keeps the draw pass live") {
	Rig rig;
	rig.c.max_emitters = 2;
	std::vector<ReclaimPair> pairs = {Pair(4, true), Pair(5), Pair(6)};
	pairs[0].nozzle.x = 80.0f;
	pairs[2].nozzle.x = 120.0f;
	std::vector<ReclaimVertex> lines;
	rig.Step(3, pairs, 0.05f);
	KT1_CHECK(!rig.s.particles.empty());
	for (const auto& p : rig.s.particles) KT1_CHECK_EQ(p.builder, 5);
	VortexLines(rig.c, 3, pairs, lines);
	KT1_CHECK_EQ(lines.size(), size_t(2));
	if (lines.size() == 2) KT1_CHECK(Near3(lines[1].pos, 100, 20, 0));
	// No promotion of the third pair. The second's in-flight particles can outlive its line.
	pairs[1].moving = true;
	rig.Step(3, pairs, 0.0f);
	KT1_CHECK(!rig.s.particles.empty());
	VortexLines(rig.c, 3, pairs, lines);
	KT1_CHECK(lines.empty());
	pairs[0].moving = false;
	VortexLines(rig.c, 3, pairs, lines);
	KT1_CHECK_EQ(lines.size(), size_t(2));
	if (lines.size() == 2) KT1_CHECK(Near3(lines[1].pos, 80, 20, 0));
	VortexLines(rig.c, 2, pairs, lines);
	KT1_CHECK(lines.empty());
	VortexLines(rig.c, 3, {}, lines);
	KT1_CHECK(lines.empty());
}

KT1_CASE("FXF-PUFF", "a puff shows only for a death the viewer could not see, over what is left of the unit") {
	const FogPuffConfig c;
	FogPuffState s;
	Fx::FogDeath e;
	e.pos = {10, 5, 20};
	e.radius = 20;
	e.height = 30;
	KT1_CHECK(!OnFogDeath(s, c, e, true, false, false, 0, 1));
	KT1_CHECK(!OnFogDeath(s, c, e, false, true, false, 0, 1));
	KT1_CHECK(!OnFogDeath(s, c, e, false, false, true, 0, 1));
	KT1_CHECK(OnFogDeath(s, c, e, false, false, false, 8, 1));
	KT1_CHECK_EQ(s.puffs.size(), size_t(1));
	KT1_CHECK(At(s.puffs[0].pos, 10, 8 + 30 + 2, 20) && Near(s.puffs[0].radius, 40));
	std::vector<ReclaimVertex> out;
	PuffTriangles(s.puffs[0], c, out);
	KT1_CHECK_EQ(out.size(), size_t(20 * 9));
	KT1_CHECK(Near3(out[0].pos, 10, 40, 20) && Near3(out[0].rgba, 0.3f, 0.3f, 0.3f));
	KT1_CHECK(Near(out[4].rgba[0], 0.0f) && Near(out[4].pos[0], 10 + 40));
	ExpirePuffs(s, c, 1.25f);
	KT1_CHECK_EQ(s.puffs.size(), size_t(1));
	ExpirePuffs(s, c, 1.35f);
	KT1_CHECK_EQ(s.puffs.size(), size_t(0));
}

KT1_CASE("FXS-STYLE", "construction fallback fades into the finished material, placement stays green and a quarter turn swaps sides") {
	const SiteGhostConfig c;
	const SiteStyle start = ActiveSiteStyle(c, 0), done = ActiveSiteStyle(c, 2);
	KT1_CHECK(start.state == SiteState::Active && Near(start.model, 0.225f) && Near(done.model, 0.0f));
	KT1_CHECK(Near(GhostAlpha(c, 0.5f), 0.1125f) && Near3(start.rgb, 0.32f, 0.57f, 0.72f));
	const auto preview = ActiveStyle(c, false);
	KT1_CHECK(Near3(preview.rgb, c.tint_valid[0], c.tint_valid[1], c.tint_valid[2]) && Near(preview.model, 0.6f));
	float width = 0, depth = 0;
	Footprint(c, 4, 6, 1, width, depth);
	KT1_CHECK(Near(width, 48) && Near(depth, 32));
	KT1_CHECK(ActiveStyle(c, true).state == SiteState::Refused);
	KT1_CHECK(Near(QueuedStyle(c, true, true).width, 2) && QueuedStyle(c, false, false).state == SiteState::QueuedInvalid);
}

KT1_CASE("FXS-QUEUE", "queued sites start after the way and the work before them, written as minutes and seconds") {
	const std::vector<QueuedWork> queue = {{100, 0, 50}, {100, 0, 10}};
	std::vector<float> out;
	StartTimes(0, 0, 10, 5, queue, out);
	KT1_CHECK(out.size() == 2 && Near(out[0], 10) && Near(out[1], 20));
	KT1_CHECK(StartLabel(0.4f) == std::string("now"));
	KT1_CHECK(StartLabel(65.0f) == std::string("1:05"));
}

KT1_CASE("FXS-REACH", "linked structures are outlined first, reach counts the footprint, shared circle parts are left out") {
	SiteGhostConfig c;
	c.neighbour_max = 2;
	const std::vector<SiteAt> sites = {{1, 0, 0, 0, 0, false}};
	const std::vector<Structure> structures = {{9, 10, 0, false}, {8, 2000, 0, true}, {7, 100, 0, false}, {6, 500, 0, false}};
	std::vector<int32_t> out;
	Neighbours(c, sites, structures, out);
	KT1_CHECK((out == std::vector<int32_t>{8, 9}));
	KT1_CHECK(InReachOfAny(0, 0, 16, 16, {}));
	const std::vector<Reach> builders = {{100, 0, 95}};
	KT1_CHECK(InReachOfAny(0, 0, 16, 16, builders) && !InReachOfAny(-20, 0, 16, 16, builders));
	std::vector<Segment> arcs;
	const std::vector<Reach> twice = {{0, 0, 50}, {0, 0, 50}};
	ReachArcs(c, twice, arcs);
	KT1_CHECK_EQ(arcs.size(), size_t(64));
	const std::vector<Reach> overlap = {{0, 0, 50}, {50, 0, 50}};
	ReachArcs(c, overlap, arcs);
	KT1_CHECK(arcs.size() > 64 && arcs.size() < 128);
}
