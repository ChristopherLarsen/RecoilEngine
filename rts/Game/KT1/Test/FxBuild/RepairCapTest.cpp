/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include <algorithm>
#include <cmath>

#include "Game/KT1/Test/FxBuild/FxBuildTestRig.h"

using namespace FxBuildTest;

namespace {

constexpr Fx::Vec3 AXIS{100, 10, 30};

// The sampled base corner and spinning disk of the T1 generator, translated off the origin.
Fx::BuildSample Generator() {
	Fx::BuildSample w;
	w.target = 50;
	w.targetMid = {100, 13, 30.4f};  // hit_mid differs from the model axis
	w.targetBase = 10;
	w.targetRadius = 5.911f;
	w.targetHeight = 4.010f;
	w.points = 2;
	w.targetPieces[0] = {96.04f, 10.118f, 33.96f};
	w.targetPieces[1] = {100.388f, 13.732f, 30};
	return w;
}

} // namespace

KT1_CASE("FXB-ARACHNID-REPAIR-CAP", "completed welds move within the cap and still reflect at the base") {
	BeamsConfig c;
	auto& form = c.forms[static_cast<int>(Fx::Faction::Arachnid)];
	form.textured = true;
	form.start_s = 0.0f;
	form.slide = false;
	form.hold = 0.2f;
	for (const auto kind : {Fx::BuildWork::Build, Fx::BuildWork::Repair}) {
		BeamsState s;
		InitBeamsState(s, c);
		auto w = Generator();
		w.kind = kind;
		const BuilderIn builders[] = {{6983, &w, Fx::Faction::Arachnid, 1.0f, true, &AXIS}};
		bool left = false, right = false, front = false, back = false, base = false;
		for (int i = 0; i < 64; ++i) {
			w.targetPieces[1] = (i % 2 == 0) ? Fx::Vec3{100.388f, 13.732f, 30} : Fx::Vec3{100, 13.732f, 29.612f};
			StepBeams(s, c, builders, false, static_cast<float>(i));
			KT1_CHECK(!s.beams.items.empty());
			if (s.beams.items.empty()) return;
			const auto& end = s.beams.items.front().endPhase;
			KT1::FxDraw::Random plain, inset;
			plain.SeedFrom(6983, 50, static_cast<uint32_t>(i * 1000));
			inset = plain;
			const auto raw = WeldPoint(c, w, plain);
			const auto point = WeldPoint(c, w, inset, true, &AXIS);
			KT1_CHECK_EQ(plain.Unit(), inset.Unit());
			if (raw.y < 12.0f) {
				base = true;
				KT1_CHECK(Near3(end, 96.04f + std::abs(raw.x - 96.04f), std::max(w.targetBase, raw.y),
					33.96f - std::abs(raw.z - 33.96f)));
				continue;
			}
			KT1_CHECK(Near3(end, point.x, 13.732f, point.z));
			const float x = end[0] - 100, z = end[2] - 30;
			KT1_CHECK(std::abs(x) <= 0.195f && std::abs(z) <= 0.195f);
			left |= x < -0.05f;
			right |= x > 0.05f;
			front |= z > 0.05f;
			back |= z < -0.05f;
		}
		KT1_CHECK(left && right && front && back && base);
	}
}

KT1_CASE("FXB-ARACHNID-CAP-SCOPE", "unfinished, both-high and wide pieces keep their original central scatter") {
	const BeamsConfig c;
	const auto unchanged = [&](const Fx::BuildSample& w, const Fx::Vec3* origin) {
		KT1::FxDraw::Random plain, inset;
		bool checked = false;
		for (int i = 0; i < 64; ++i) {
			const auto a = WeldPoint(c, w, plain);
			const auto b = WeldPoint(c, w, inset, true, origin);
			if (a.y < w.targetBase + 0.5f * w.targetHeight) continue;  // lower corner still reflects
			checked = true;
			KT1_CHECK(a == b);
		}
		KT1_CHECK(checked);
		KT1_CHECK_EQ(plain.Unit(), inset.Unit());
	};
	auto w = Generator();
	unchanged(w, nullptr);
	w.targetBuild = 0.95f;
	unchanged(w, &AXIS);
	w.targetBuild = 1.0f;
	w.points = 3;
	w.targetPieces[2] = w.targetPieces[1];
	unchanged(w, &AXIS);
	w = Generator();
	const Fx::Vec3 zero{};
	w.targetBase = 0;
	w.targetRadius = 9.273f;  // T1 storage, both vertices high
	w.targetHeight = 15;
	w.targetMid = {0, 7.5f, 0};
	w.targetPieces[0] = {0.770f, 14.986f, 0.790f};
	w.targetPieces[1] = {2.073f, 14.624f, 0};
	unchanged(w, &zero);
	w.targetRadius = 16.727f;  // T3 shield, wider cap
	w.targetHeight = 8.032f;
	w.targetMid = {0, 4.016f, 0};
	w.targetPieces[0] = {-10.09f, 0, 12.12f};
	w.targetPieces[1] = {0, 7.449f, 3.778f};
	unchanged(w, &zero);
}

KT1_CASE("FXB-REPAIR-CAP-FACTION", "the same target keeps the original repair points for other builders") {
	BeamsConfig c;
	auto w = Generator();
	w.kind = Fx::BuildWork::Repair;
	for (int i = 0; i < static_cast<int>(Fx::Faction::Count); ++i) {
		if (i == static_cast<int>(Fx::Faction::Arachnid)) continue;
		c.forms[i].textured = true;
		c.forms[i].start_s = 0.0f;
		c.forms[i].slide = false;
		c.forms[i].hold = 0.2f;
		BeamsState s;
		InitBeamsState(s, c);
		const BuilderIn builders[] = {{6983, &w, static_cast<Fx::Faction>(i), 1.0f, true, &AXIS}};
		for (int j = 0; j < 16; ++j) {
			StepBeams(s, c, builders, false, static_cast<float>(j));
			KT1_CHECK(!s.beams.items.empty());
			if (s.beams.items.empty()) return;
			KT1::FxDraw::Random plain;
			plain.SeedFrom(6983, 50, static_cast<uint32_t>(j * 1000));
			const auto raw = WeldPoint(c, w, plain);
			KT1_CHECK(Near3(s.beams.items.front().endPhase, raw.x, std::max(w.targetBase, raw.y), raw.z));
		}
	}
}
