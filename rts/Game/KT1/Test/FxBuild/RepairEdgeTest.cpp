/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "Game/KT1/Test/FxBuild/FxBuildTestRig.h"

using namespace FxBuildTest;

KT1_CASE("FXB-ARACHNID-REPAIR-EDGE", "a completed repair reflects only outward edge scatter for either work label") {
	BeamsConfig c;
	auto& form = c.forms[static_cast<int>(Fx::Faction::Arachnid)];
	form.textured = true;
	form.start_s = 0.0f;
	form.slide = false;
	form.hold = 0.2f;
	for (const auto kind : {Fx::BuildWork::Build, Fx::BuildWork::Repair}) {
		BeamsState s;
		InitBeamsState(s, c);
		Fx::BuildSample w{};
		w.kind = kind;
		w.target = 50;
		w.targetBuild = 1.0f;
		w.targetMid = {100, 2, 0};
		w.targetRadius = 5.91f;
		w.targetHeight = 4.01f;
		w.points = 1;
		w.targetPieces[0] = {96.04f, 2, 0};  // left edge in X, central in Z
		const BuilderIn builders[] = {{6983, &w, Fx::Faction::Arachnid, 1.0f, true}};
		bool outward = false, inward = false, left = false, right = false;
		for (int i = 0; i < 32; ++i) {
			StepBeams(s, c, builders, false, static_cast<float>(i));
			KT1_CHECK(!s.beams.items.empty());
			if (s.beams.items.empty()) return;
			KT1::FxDraw::Random random;
			random.SeedFrom(6983, 50, static_cast<uint32_t>(i * 1000));
			const auto raw = WeldPoint(c, w, random);
			const float edge = w.targetPieces[0].x;
			KT1_CHECK(Near3(s.beams.items.front().endPhase, edge + std::abs(raw.x - edge), raw.y, raw.z));
			outward |= raw.x < edge;
			inward |= raw.x > edge;
			left |= raw.z < 0;
			right |= raw.z > 0;
		}
		KT1_CHECK(outward && inward && left && right);
	}
}
