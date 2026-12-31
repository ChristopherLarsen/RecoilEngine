/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "Game/KT1/Test/FxBuild/FxBuildTestRig.h"

using namespace FxBuildTest;

KT1_CASE("FXB-SHIP-IN-HULL", "a hit point on a ship stays over its hull at any heading, and still travels") {
	const BeamsConfig c;
	constexpr float HALF_X = 7.647f, HALF_Z = 24.095f;   // t2_nav_dest_y
	for (const float turn : {0.0f, 0.7f, 1.57f}) {
		const float co = std::cos(turn), si = std::sin(turn);
		Fx::BuildSample w{};
		w.targetHull = 1;
		w.targetBuild = 1.0f;
		w.targetMid = {100, 5, 50};
		w.targetRadius = 24.324f;
		w.targetHeight = 12.0f;
		constexpr float PLATES[][2] = {{HALF_X, HALF_Z}, {-HALF_X, 3}, {2, -HALF_Z}};
		for (const auto& p : PLATES) w.targetPieces[w.points++] = {100 + p[0] * co + p[1] * si, 4, 50 - p[0] * si + p[1] * co};
		KT1::FxDraw::Random random;
		random.SeedFrom(1, 2, 3);
		float low = 1e9f, high = -1e9f;
		bool inside = true;
		for (int i = 0; i < 200; ++i) {
			const auto at = WeldPoint(c, w, random);
			const float dx = at.x - 100, dz = at.z - 50;
			const float x = dx * co - dz * si, z = dx * si + dz * co;
			inside &= std::abs(x) <= HALF_X + 1e-3f && std::abs(z) <= HALF_Z + 1e-3f;
			low = std::min(low, z);
			high = std::max(high, z);
		}
		KT1_CHECK(inside && high - low > HALF_Z);
	}
}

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
