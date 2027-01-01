/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include <algorithm>
#include <cmath>
#include <string_view>

#include "Game/KT1/Test/FxBuild/FxBuildTestRig.h"

using namespace FxBuildTest;

KT1_CASE("FXB-COMMANDER-FORM", "the active commanders use their own weld forms and Arachnid startup delay") {
	using Fx::Faction;
	struct Row { std::string_view name; Faction expected; };
	constexpr Row rows[] = {
		{"hum_cmd_01", Faction::Human}, {"ara_cmd_01", Faction::Arachnid},
		{"y_cmd_01", Faction::Grey}, {"z_cmd_01", Faction::Hadean}, {"y_cmd", Faction::Human}
	};
	for (const auto& row : rows) {
		Fx::UnitDefFx d;
		d.flags = Fx::UnitDefFlag::Command;
		std::copy(row.name.begin(), row.name.end(), d.name);
		for (const auto kind : {Fx::BuildWork::Build, Fx::BuildWork::Repair}) {
			BeamsConfig c;
			BeamsState s;
			for (auto& form : c.forms) form.textured = true;
			InitBeamsState(s, c);
			Fx::BuildSample w;
			w.kind = kind;
			w.source = {4, 5, 6};
			w.target = 20;
			w.targetMid = {40, 8, 12};
			w.targetHeight = 16.0f;
			w.targetRadius = 6.0f;
			w.targetBuild = kind == Fx::BuildWork::Build ? 0.4f : 1.0f;
			const BuilderIn b[] = {{3, &w, BeamFaction(d, w), 1.0f, true}};
			KT1_CHECK(b[0].faction == row.expected);
			const BeamsEnv env;
			StepBeams(s, c, b, env, 0.0f);
			if (row.expected == Faction::Arachnid) {
				KT1_CHECK(s.beams.items.empty());
				StepBeams(s, c, b, env, 0.21f);
			}
			KT1_CHECK_EQ(s.stats.textured[static_cast<int>(row.expected)], 1u);
			if (s.beams.items.empty()) continue;
			const auto& beam = s.beams.items.front();
			KT1_CHECK(Near3(beam.startW, 4, 5, 6));
			KT1_CHECK(Near(beam.params[1], static_cast<float>(row.expected)));
			w.targetIsFeature = 1;
			KT1_CHECK(BeamFaction(d, w) == d.faction);
		}
		Fx::BuildSample w;
		w.kind = Fx::BuildWork::Reclaim;
		KT1_CHECK(BeamFaction(d, w) == row.expected);
		w.kind = Fx::BuildWork::Build;
		d.faction = Faction::Grey;
		KT1_CHECK(BeamFaction(d, w) == Faction::Grey);
		d.faction = Faction::Human;
		d.flags = 0;
		KT1_CHECK(BeamFaction(d, w) == Faction::Human);
	}
}

KT1_CASE("FXB-COMMANDER-CAPTURE", "capture is immediate violet with each commander's stream form and width") {
	struct Row { std::string_view name; float form, width; };
	constexpr Row rows[] = {
		{"hum_cmd_01", 1, 3.74f}, {"ara_cmd_01", 3, 4.18f}, {"y_cmd_01", 2, 2.20f}, {"z_cmd_01", 4, 3.30f},
		{"y_cmd", 1, 3.74f}, {"y_cmd_01_extra", 1, 3.74f}, {"crs_cmd_nogr", 1, 3.74f}
	};
	for (const auto& row : rows) {
		Fx::UnitDefFx d;
		d.flags = Fx::UnitDefFlag::Command;
		std::copy(row.name.begin(), row.name.end(), d.name);
		Fx::BuildSample w;
		w.kind = Fx::BuildWork::Capture;
		w.target = 20;
		w.source = {4, 5, 6};
		w.targetMid = {40, 8, 12};
		const BuilderIn b[] = {{3, &w, BeamFaction(d, w), 1.0f, true}};
		BeamsConfig c;
		BeamsState s;
		InitBeamsState(s, c);
		StepBeams(s, c, b, false, 0.0f);
		KT1_CHECK_EQ(s.beams.items.size(), size_t(1));
		if (s.beams.items.empty()) continue;
		const auto& beam = s.beams.items.front();
		KT1_CHECK(Near3(beam.color, 0.85f, 0.55f, 1.0f));
		KT1_CHECK(Near(beam.startW[3], row.width) && Near(beam.params[2], row.form));
		KT1_CHECK(Near(beam.params[0], 1) && Near(beam.params[1], 0));
		w.targetIsFeature = 1;
		KT1_CHECK(BeamFaction(d, w) == Fx::Faction::Human);
		w.targetIsFeature = 0;
		d.faction = Fx::Faction::Hadean;
		KT1_CHECK(BeamFaction(d, w) == Fx::Faction::Hadean);
		d.faction = Fx::Faction::Human;
		d.flags = 0;
		KT1_CHECK(BeamFaction(d, w) == Fx::Faction::Human);
	}
}

KT1_CASE("FXB-HADEAN-FRONT", "a Hadean beam that strays past the air factory's base lands on its sloped front") {
	BeamsConfig c;
	auto& form = c.forms[static_cast<int>(Fx::Faction::Hadean)];
	form.textured = true;
	form.start_s = 0.0f;
	form.slide = false;
	form.hold = 0.2f;
	for (const bool on : {true, false}) {
		BeamsState s;
		InitBeamsState(s, c);
		Fx::BuildSample w{};
		w.kind = Fx::BuildWork::Build;
		w.source = {40, 6, 60};
		w.target = 50;
		w.targetBuild = 0.08f;
		w.targetMid = {100, 10, 200};
		w.targetRadius = 26.273f;
		w.targetHeight = 20.0f;
		w.points = 1;
		w.targetPieces[0] = {118.71f, 0, 214.92f};   // the model turned a quarter
		BuilderIn b{29307, &w, Fx::Faction::Hadean, 1.0f, true};
		b.hadeanFront = {{100, 0, 200}, {0, 0, -1}, {0, 1, 0}, {1, 0, 0}, on};
		const BuilderIn builders[] = {b};
		int moved = 0, kept = 0;
		for (int i = 0; i < 64; ++i) {
			StepBeams(s, c, builders, false, static_cast<float>(i));
			KT1_CHECK(!s.beams.items.empty());
			if (s.beams.items.empty()) return;
			KT1::FxDraw::Random random;
			random.SeedFrom(29307, 50, static_cast<uint32_t>(i * 1000));
			auto raw = WeldPoint(c, w, random);
			raw.y = std::max(raw.y, 0.0f);
			const auto& at = s.beams.items.front().endPhase;
			const float x = 200.0f - at[2], y = at[1], z = at[0] - 100.0f;
			const bool out = 200.0f - raw.z < -14.92f || raw.x - 100.0f > 18.71f - (std::clamp(raw.y, 0.29f, 4.19f) - 0.19f) * 2.28f / 4.10f;
			if (on && out) {
				++moved;
				KT1_CHECK(x >= -13.21f && x <= -9.75f && y >= 0.28f && y <= 4.2f);
				KT1_CHECK(std::abs(z - (18.71f - (y - 0.19f) * 2.28f / 4.10f)) < 0.01f);
			} else {
				++kept;
				KT1_CHECK(Near3(at, raw.x, raw.y, raw.z));
			}
		}
		KT1_CHECK(kept > 0 && (moved > 0) == on);
	}
}
