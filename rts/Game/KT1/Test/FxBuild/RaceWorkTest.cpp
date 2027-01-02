/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 FxBuild Core tests: each race's cutting beam and reclaim look (RaceWork.h, owner 2026-12-31, items 9 and 39).

#include <algorithm>
#include <cmath>
#include <vector>

#include "FxBuildTestRig.h"
#include "Game/KT1/Draw/FxBuild/RaceWork.h"

using namespace FxBuildTest;
using Core = KT1::Core::Fx::Faction;

namespace {

constexpr Core RACES[] = {Core::Human, Core::Arachnid, Core::Grey, Core::Hadean};

struct CutRig {
	BeamsConfig c;
	BeamsState s;
	Fx::BuildSample w;
	CutRig() {
		c.cut.on = true;
		for (auto& form : c.forms) form.textured = true;
		InitBeamsState(s, c);
		w.kind = Fx::BuildWork::Build;
		w.source = {0, 10, 0};
		w.target = 20;
		w.targetMid = {60, 10, 0};
		w.targetHeight = 30.0f;
		w.targetRadius = 20.0f;
		w.targetBuild = 0.5f;
	}
	void Step(Core race, float now, bool limiting = false, float dist = 1.0f) {
		const BuilderIn b[] = {{3, &w, race, dist, true}};
		BeamsEnv env;
		env.limiting = limiting;
		StepBeams(s, c, b, env, now);
	}
	void Run(Core race, float seconds) {
		for (float t = 0.0f; t < seconds; t += 0.05f) Step(race, t);
	}
};

WorkView Eye() { return {{0, 300, 300}, {1, 0, 0}, {0, 0.7f, -0.7f}, false, 2.0f}; }

ReclaimPair Wreck(int32_t builder, Core race) {
	ReclaimPair w;
	w.builder = builder;
	w.nozzle = {0, 10, 0};
	w.target = {70, 8, 0};
	w.targetRadius = 20.0f;
	w.faction = race;
	w.height = 16.0f;
	w.left = 0.6f;
	w.feature = 9;
	return w;
}

} // namespace

KT1_CASE("RACEW-CUT", "every race builds with a cutting beam, whoever started the site; a repair keeps its look") {
	for (const Core race : RACES) {
		for (const auto kind : {Fx::BuildWork::Build, Fx::BuildWork::Repair}) {
			CutRig rig;
			rig.w.kind = kind;
			rig.Run(race, 1.0f);
			KT1_CHECK_EQ(rig.s.cuts.size(), 1u);
			KT1_CHECK(At(rig.s.cuts[0].from, 0, 10, 0));
			KT1_CHECK(rig.s.cuts[0].faction == race);
			KT1_CHECK(!rig.s.sparks.empty());
			KT1_CHECK(!rig.s.smokes.empty());
			KT1_CHECK_EQ(rig.s.stats.textured[static_cast<int>(race)], 0u);
			RaceWorkDraw out;
			DrawCuts(rig.s, rig.c, Eye(), out);
			KT1_CHECK_EQ(out.cuts, 1u);
			KT1_CHECK(!out.veil.empty() && !out.light.empty());
		}
		CutRig whole;
		whole.w.kind = Fx::BuildWork::Repair;
		whole.w.targetBuild = 1.0f;
		whole.Run(race, 1.0f);
		KT1_CHECK(whole.s.cuts.empty() && whole.s.smokes.empty());
		KT1_CHECK(whole.s.stats.textured[static_cast<int>(race)] > 0u);
	}
}

KT1_CASE("RACEW-CUT-MOVES", "the beam runs along the part without a jump") {
	for (const Core race : RACES) {
		CutRig rig;
		Fx::Vec3 last{};
		float most = 0.0f, way = 0.0f;
		bool seen = false;
		for (int i = 20; i < 400; ++i) {
			rig.Step(race, static_cast<float>(i) * 0.016f);
			if (rig.s.cuts.empty()) continue;
			const Fx::Vec3 at = rig.s.cuts[0].at;
			const float step = std::hypot(at.x - last.x, at.y - last.y, at.z - last.z);
			if (seen) most = std::max(most, step), way += step;
			last = at;
			seen = true;
		}
		KT1_CHECK(most < 3.0f);
		KT1_CHECK(way > 20.0f);
	}
}

KT1_CASE("RACEW-DETAIL", "far out, in a crowd and under the guard there are fewer parts, never none") {
	const CrowdLook look;
	KT1_CHECK(Near(WorkDetail(look, 100.0f, 1, false), 1.0f));
	KT1_CHECK(WorkDetail(look, 3000.0f, 1, false) < 0.5f);
	KT1_CHECK(WorkDetail(look, 100.0f, 60, false) < 0.25f);
	KT1_CHECK(WorkDetail(look, 9000.0f, 400, true) >= look.floor && look.floor > 0.0f);
	CutRig rig;
	for (int i = 0; i < 100; ++i) rig.Step(Core::Arachnid, static_cast<float>(i) * 0.05f, true, 9000.0f * 9000.0f);
	KT1_CHECK_EQ(rig.s.cuts.size(), 1u);
	KT1_CHECK(rig.s.stats.showers[static_cast<int>(Core::Arachnid)] > 0u);
}

KT1_CASE("RACEW-SIXTY", "sixty builders at once all keep their beam within the instance and triangle limits") {
	CutRig rig;
	std::vector<BuilderIn> all;
	for (int i = 0; i < 60; ++i) all.push_back({i, &rig.w, RACES[i % 4], 250000.0f, true});
	const BeamsEnv env;
	size_t sparks = 0;
	for (int i = 0; i < 120; ++i) {
		StepBeams(rig.s, rig.c, all, env, static_cast<float>(i) * 0.033f);
		sparks = std::max(sparks, rig.s.sparks.size());
	}
	RaceWorkDraw out;
	DrawCuts(rig.s, rig.c, Eye(), out);
	KT1_CHECK_EQ(out.cuts, 60u);
	KT1_CHECK(sparks < static_cast<size_t>(rig.c.weld.max_sparks));
	KT1_CHECK(static_cast<int>(rig.s.smokes.size()) <= rig.c.cut.smoke_max);
	KT1_CHECK(out.veil.size() + out.light.size() < 8000u);
}

KT1_CASE("RACEW-RECLAIM", "Human and Arachnid dissolve, Grey and Hadean melt, each in its own colour") {
	const RaceReclaim look;
	const CrowdLook crowd;
	for (const Core race : RACES) {
		CutRig rig;
		const ReclaimPair w[] = {Wreck(1, race)};
		RaceWorkDraw out;
		DrawReclaims(rig.s, look, crowd, w, Eye(), out);
		const bool melts = race == Core::Grey || race == Core::Hadean;
		KT1_CHECK_EQ(out.melts, melts ? 1u : 0u);
		KT1_CHECK_EQ(out.dissolves, melts ? 0u : 1u);
		KT1_CHECK(melts == !out.veil.empty());
		const auto motes = std::count_if(rig.s.beams.items.begin(), rig.s.beams.items.end(), [](const auto& i) { return Near(i.params[2], BeamShape::FORM_TEX_SPARK); });
		KT1_CHECK_EQ(static_cast<int>(motes), melts ? 0 : look.motes);
		KT1_CHECK((EatenLayer(look, race, 0.6f) == 0.0f) == melts);
		KT1_CHECK(EatenLayer(look, race, 1.0f) == 0.0f);
	}
	KT1_CHECK(Near(EatenLayer(look, Core::Human, 0.6f), -1.6f));
	KT1_CHECK(Near(EatenLayer(look, Core::Arachnid, 0.6f), -3.6f));
	KT1_CHECK(Near(EatenLayer(look, Core::Human, 0.0f), -1.0f - look.left_min));
}

KT1_CASE("RACEW-THIRTY", "thirty reclaimers all show, with room left in the instance list, and a moving one shows nothing") {
	const RaceReclaim look;
	const CrowdLook crowd;
	for (const bool limiting : {false, true}) {
		CutRig rig;
		std::vector<ReclaimPair> all;
		for (int i = 0; i < 30; ++i) all.push_back(Wreck(i, RACES[i % 4]));
		WorkView eye = Eye();
		eye.limiting = limiting;
		RaceWorkDraw out;
		DrawReclaims(rig.s, look, crowd, all, eye, out);
		KT1_CHECK_EQ(out.melts + out.dissolves, 30u);
		KT1_CHECK(static_cast<int>(rig.s.beams.items.size()) < BeamShape::RECLAIM_ROOM);
		KT1_CHECK(out.veil.size() + out.light.size() < 14000u);
	}
	CutRig rig;
	ReclaimPair w[] = {Wreck(1, Core::Grey)};
	w[0].moving = true;
	RaceWorkDraw out;
	DrawReclaims(rig.s, look, crowd, w, Eye(), out);
	KT1_CHECK(out.veil.empty() && rig.s.beams.items.empty());
}

namespace {

// a round tower of 32 elmos, 12 wide each way
Rim Tower() {
	Rim rim;
	rim.top = 32.0f, rim.halfX = rim.halfZ = 12.0f;
	rim.reach.assign(static_cast<size_t>(Rim::HIGH) * Rim::ROUND, 12.0f);
	return rim;
}

struct NeedleRig : CutRig {
	Rim rim = Tower();
	bool rises = false;
	BuilderIn In(Core race) {
		BuilderIn b{3, &w, race, 1.0f, true};
		b.skin.origin = {60, 0, 0};
		b.skin.x = {1, 0, 0}, b.skin.y = {0, 1, 0}, b.skin.z = {0, 0, 1};
		b.skin.rim = &rim;
		b.rises = rises;
		return b;
	}
	void Step(Core race, float now) {
		const BuilderIn b[] = {In(race)};
		StepBeams(s, c, b, {}, now);
	}
};

} // namespace

KT1_CASE("RACEW-NEEDLE", "builders of every race draw the hot needle; one whose setting is off, or a model without a shape, keeps the cutting beam") {
	for (const Core race : RACES) {
		for (const bool has : {true, false}) {
		NeedleRig rig;
		rig.c.cut.needle[static_cast<int>(race)] = has;
		for (float t = 0.0f; t < 2.0f; t += 0.05f) rig.Step(race, t);
		KT1_CHECK_EQ(rig.s.cuts.size(), 1u);
		KT1_CHECK(rig.s.cuts[0].needle == has);
		KT1_CHECK_EQ(rig.s.seams.size(), has ? 1u : 0u);
		KT1_CHECK(!rig.s.sparks.empty());
		RaceWorkDraw out;
		DrawCuts(rig.s, rig.c, Eye(), out);
		KT1_CHECK_EQ(out.cuts, 1u);
		KT1_CHECK(!out.light.empty());
		}
		CutRig plain;
		plain.Run(race, 1.0f);
		KT1_CHECK(!plain.s.cuts[0].needle);
	}
}

KT1_CASE("RACEW-END-FLOOR", "a floor a little over the beam's end hides neither the end nor half of its glow, and both stay where they were on the screen") {
	const WorkView v = Eye();
	for (const bool needle : {false, true}) {
		CutRig rig;
		const Fx::Vec3 from{60, 30, 0}, at{60, 5, 0};
		rig.s.cuts.push_back({from, at, 3, Core::Human, true, needle});
		RaceWorkDraw out;
		DrawCuts(rig.s, rig.c, v, out);
		const float contact = needle ? rig.c.cut.needle_contact : rig.c.cut.contact;
		float lowest = 1e9f, widest = 0.0f;
		for (const auto* list : {&out.veil, &out.light}) {
			for (const ReclaimVertex& p : *list) {
				lowest = std::min(lowest, p.pos[1]);
				const float k = (v.eye.y - at.y) / (v.eye.y - p.pos[1]);   // where the eye sees it on the level of the end
				if (p.pos[1] < at.y + 2.1f) widest = std::max(widest, std::abs(v.eye.x + (p.pos[0] - v.eye.x) * k - at.x));
			}
		}
		KT1_CHECK(lowest > at.y + 1.7f);
		KT1_CHECK(widest > 0.9f * contact && widest < 1.3f * contact);
	}
}

KT1_CASE("RACEW-NEEDLE-EDGE", "its end runs on the model's outline at the height being built, or where a rising one leaves the fire, without a jump") {
	for (const bool rises : {false, true}) {
		NeedleRig rig;
		rig.rises = rises;
		Fx::Vec3 last{};
		for (int i = 0; i < 400; ++i) {
			rig.w.targetBuild = static_cast<float>(i) / 400.0f;
			const float now = static_cast<float>(i) * 0.02f;
			const Fx::Vec3 at = NeedlePoint(rig.c, rig.In(Core::Hadean), now);
			KT1_CHECK(Near(std::hypot(at.x - 60.0f, at.z), 12.0f, 0.01f));
			KT1_CHECK(Near(at.y, rises ? 0.5f : std::clamp(32.0f * rig.w.targetBuild, 0.64f, 31.36f), 0.01f));
			if (i > 0) KT1_CHECK(std::hypot(at.x - last.x, at.y - last.y, at.z - last.z) < 1.0f);
			last = at;
			KT1_CHECK(at.x < 60.0f + 6.0f);                          // the builder stands at x 0: on its side of the tower
		}
	}
}

KT1_CASE("RACEW-NEEDLE-SEAM", "the seam cools away after the work, and a new target starts a new one") {
	NeedleRig rig;
	for (float t = 0.0f; t < 4.0f; t += 0.05f) rig.Step(Core::Hadean, t);
	KT1_CHECK(rig.s.seams[0].points.size() > 20 && rig.s.seams[0].points.size() <= 46);
	rig.w.target = 21;
	rig.Step(Core::Hadean, 4.05f);
	KT1_CHECK_EQ(rig.s.seams[0].points.size(), 1u);
	StepBeams(rig.s, rig.c, {}, {}, 5.0f);
	KT1_CHECK_EQ(rig.s.seams.size(), 1u);
	StepBeams(rig.s, rig.c, {}, {}, 5.7f);
	KT1_CHECK(rig.s.seams.empty());
}

KT1_CASE("RACEW-EMBERS", "sparks stay by their pool, follow from the time alone and never pass their limit") {
	BeamsConfig c;
	BeamsState a, b;
	InitBeamsState(a, c);
	InitBeamsState(b, c);
	std::vector<EmberSite> sites;
	for (int i = 0; i < 50; ++i) sites.push_back({i, {static_cast<float>(i) * 100.0f, 5, 0}, 20, 30, 18, 300});
	WorkView view = Eye();
	view.now = 12.34f;
	DrawEmbers(a, c, sites, view);
	DrawEmbers(b, c, sites, view);
	KT1_CHECK(!a.beams.items.empty() && a.beams.items.size() <= static_cast<size_t>(c.site.ember_max));
	KT1_CHECK_EQ(a.beams.items.size(), b.beams.items.size());
	BeamsState one;
	InitBeamsState(one, c);
	DrawEmbers(one, c, std::span<const EmberSite>(sites.data(), 1), view);
	KT1_CHECK(!one.beams.items.empty());
	for (const auto& e : one.beams.items)
		KT1_CHECK(std::fabs(e.startW[0]) < 26.0f && std::fabs(e.startW[2]) < 36.0f && e.startW[1] >= 5.0f && e.startW[1] < 18.0f);
}
