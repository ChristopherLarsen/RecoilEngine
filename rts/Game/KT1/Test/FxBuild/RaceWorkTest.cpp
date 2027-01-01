/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 FxBuild Core tests: each race's cutting beam and reclaim look (RaceWork.h, owner 2026-12-31, items 9 and 39).

#include <algorithm>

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
