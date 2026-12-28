/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxBuild: a repair point holds on the target as the target moves.

#include "Game/KT1/Test/FxBuild/FxBuildTestRig.h"

using namespace FxBuildTest;

namespace {

struct RepairScene {
	BeamsConfig config;
	BeamsState state;
	BeamsMemory memory;
	Fx::BuildSample work{};

	RepairScene() {
		config.weld.jitter = 0.0f;
		InitBeamsState(state, config);
		work.kind = Fx::BuildWork::Repair;
		work.target = 50;
		work.targetBuild = 1.0f;
		work.targetRadius = 12;
		work.targetHeight = 20;
		work.points = 1;
	}

	void Draw(float now, float x, float y, float z, float offset) {
		work.targetMid = {x, y + 10, z};
		work.targetBase = y;
		work.targetPieces[0] = {x + offset, y + 7, z + 2};
		const BuilderIn builders[] = {{1, &work, Fx::Faction::Human, 1.0f, true}};   // in view: one out of view draws nothing
		BeamsEnv env;
		env.memory = &memory;
		StepBeams(state, config, builders, env, now);
	}

	bool Hit(float x, float y, float z) const {
		return !state.beams.items.empty() && Near3(state.beams.items.front().endPhase, x, y, z);
	}
};

} // namespace

KT1_CASE("FXB-REPAIR-MOVING", "repair follows the target during a hold, across resampling and after switching allies") {
	for (const auto kind : {Fx::BuildWork::Build, Fx::BuildWork::Repair}) {
		for (const bool slide : {false, true}) {
			RepairScene scene;
			scene.work.kind = kind;
			auto& form = scene.config.forms[0];
			form.textured = true;
			form.hold = 0.5f;
			form.slide = slide;
			form.sparks = 1;
			scene.Draw(0, 100, 0, 0, -7);
			KT1_CHECK(scene.Hit(93, 7, 2));
			scene.Draw(0.25f, 124, 2, 6, -7);
			KT1_CHECK(scene.Hit(117, 9, 8));
			KT1_CHECK_EQ(scene.state.stats.welds, 1u);
			KT1_CHECK(!scene.state.sparks.empty() && At(scene.state.sparks.back().pos, 117, 9, 8));
			// The next piece is on the other side. Slide from the old piece at its new position, or jump.
			scene.Draw(0.5f, 148, 4, 12, 7);
			KT1_CHECK(scene.Hit(slide ? 141 : 155, 11, 14));
			scene.Draw(0.75f, 172, 6, 18, 7);
			KT1_CHECK(scene.Hit(slide ? 172 : 179, 13, 20));
			++scene.work.target;
			scene.Draw(0.8f, 210, 0, 0, -2);
			KT1_CHECK(scene.Hit(208, 7, 2));
		}
	}
}

KT1_CASE("FXB-REPAIR-MOVING-ARC", "the untextured repair core and halo follow without restarting a held zap") {
	RepairScene scene;
	scene.Draw(0, 100, 0, 0, -7);
	scene.Draw(0.04f, 103, 1, -2, -7);
	KT1_CHECK(scene.Hit(96, 8, 0));
	const auto& beams = scene.state.beams.items;
	KT1_CHECK(beams.size() >= 2 && Near3(beams[1].endPhase, 96, 8, 0));
	KT1_CHECK_EQ(scene.state.stats.welds, 1u);
}
