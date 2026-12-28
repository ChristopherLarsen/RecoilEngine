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
			const BuilderIn b[] = {{3, &w, WeldFaction(d, w), 1.0f, true}};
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
			KT1_CHECK(WeldFaction(d, w) == d.faction);
		}
		Fx::BuildSample w;
		for (const auto kind : {Fx::BuildWork::Capture, Fx::BuildWork::Reclaim}) {
			w.kind = kind;
			KT1_CHECK(WeldFaction(d, w) == d.faction);
		}
		w.kind = Fx::BuildWork::Build;
		d.faction = Faction::Grey;
		KT1_CHECK(WeldFaction(d, w) == Faction::Grey);
		d.faction = Faction::Human;
		d.flags = 0;
		KT1_CHECK(WeldFaction(d, w) == Faction::Human);
	}
}
