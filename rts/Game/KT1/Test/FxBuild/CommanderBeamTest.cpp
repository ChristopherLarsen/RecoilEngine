/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include <algorithm>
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
		KT1_CHECK(BeamFaction(d, w) == d.faction);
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
