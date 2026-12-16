/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/HudRangeFilters/Panel.h"
#include "Game/KT1/Core/Input/Rings.h"

#include <limits>

using namespace KT1::Core::HudRangeFilters;

KT1_CASE("HUD-RANGE-FILTER-PROFILE", "18-039 and 18-060: the renderer receives every condition and defence toggles independently") {
	auto state = Defaults();
	const auto renderer = [&] {
		KT1::Core::Input::Filters filters{" "};
		VisitParts(state, [&](std::string_view part, const auto& values, auto key) {
			for (size_t i = 0; i < values.size(); ++i) {
				if (values[i] == (part == "cond")) continue;
				if (part == "cond") filters.text += "-";
				if (part == "combine") filters.text += "+";
				filters.text += key(i);
				filters.text += " ";
			}
		});
		return filters;
	};
	const auto first = renderer();
	KT1_CHECK(first.When("selected") && first.When("hovered") && first.When("preview") && !first.When("all"));
	KT1_CHECK(first.Shown("defence") && !first.Merged("radar"));
	for (const auto& control: Controls()) {
		if (control.id != "rfc-all" && control.id != "rff-defence") continue;
		Toggle(state, control, [&](Part part, size_t i, bool value) {
			if (part == Part::Condition) state.cond[i] = value;
			else if (part == Part::On) state.on[i] = value;
		});
	}
	const auto next = renderer();
	KT1_CHECK(next.When("all") && !next.Shown("defence") && next.Shown("direct") && next.Shown("radar"));
}

KT1_CASE("HUD-RANGE-FILTER-ORDER", "controls retain section and filter order and toggle exactly their own bits") {
	const auto controls = Controls();
	const char* expected[] = {
		"rfc-selected", "rfc-hovered", "rfc-preview", "rfc-all", "rfs-mil", "rfm-mil", "rff-antiair", "rff-antinaval",
		"rff-defence", "rff-direct", "rff-indirect", "rff-build", "rfs-intel", "rfm-intel", "rff-radar",
		"rff-sonar", "rff-omni", "rff-counter",
	};
	KT1_CHECK(std::equal(controls.begin(), controls.end(), std::begin(expected), std::end(expected),
		[](const auto& c, const char* id) { return c.id == id; }));
	auto state = Defaults();
	const auto toggle = [&](std::size_t index) {
		Toggle(state, controls[index], [&](Part part, std::size_t i, bool value) {
			switch (part) {
				case Part::On: state.on[i] = value; break;
				case Part::Combine: state.combine[i] = value; break;
				case Part::Condition: state.cond[i] = value; break;
				case Part::Section: KT1_CHECK(false); break;
			}
		});
	};
	KT1_CHECK_EQ(Active(state, SECTIONS[0]), 6u);
	toggle(9);
	KT1_CHECK_EQ(Active(state, SECTIONS[0]), 5u);
	toggle(4);
	KT1_CHECK_EQ(Active(state, SECTIONS[0]), 0u);
	KT1_CHECK_EQ(Active(state, SECTIONS[1]), 4u);
	toggle(4);
	toggle(13);
	toggle(1);
	KT1_CHECK_EQ(Active(state, SECTIONS[0]), 6u);
	KT1_CHECK(!state.combine[0] && state.combine[1]);
	KT1_CHECK(state.cond[0] && !state.cond[1] && state.cond[2] && !state.cond[3]);
}

KT1_CASE("HUD-RANGE-FILTER-MARKUP", "disabled, dashed and merged samples use the original exact RML") {
	auto state = Defaults();
	state.on.fill(false);
	state.on[0] = true;
	state.on[6] = true;
	state.combine[1] = true;
	Palette palette{};
	palette[0] = Look{1.0f, false, 1, 3, {0.8f, 1.0f, 0.15f}};
	const auto actual = Paint(state, palette);
	const std::string dash = "<span class=\"rf-dash\" style=\"width:2dp;height:2dp;margin-right:4dp;background-color:#ccff26;\"></span>";
	std::string dashes;
	for (int i = 0; i < 6; ++i) dashes += dash;
	KT1_CHECK(actual.find("class=\"rf-box partial\" id=\"rfs-mil\"") != std::string::npos);
	KT1_CHECK(actual.find("id=\"rfp-antiair\">" + dashes + "</span>") != std::string::npos);
	KT1_CHECK(actual.find("id=\"rfp-direct\"></span>") != std::string::npos);
	KT1_CHECK(actual.find("class=\"rf-combine on\" id=\"rfm-intel\"") != std::string::npos);
	KT1_CHECK(actual.find("id=\"rfp-radar\"><span class=\"rf-dash\" style=\"width:36dp;height:3dp;background-color:#4dccff;\"></span></span>") != std::string::npos);
	KT1_CHECK_EQ(std::string(Role(9)), std::string("stealth_radar"));
}

KT1_CASE("HUD-RANGE-FILTER-TICK", "cadence uses the original threshold and resets without carrying overshoot") {
	const auto a = Tick(0.0f, 0.125f);
	const auto b = Tick(a.first, 0.125f);
	const auto c = Tick(b.first, 0.75f);
	KT1_CHECK(a.first == 0.125f && !a.second);
	KT1_CHECK(b.first == 0.0f && b.second);
	KT1_CHECK(c.first == 0.0f && c.second);
	const auto d = Tick(c.first, std::numeric_limits<float>::quiet_NaN());
	KT1_CHECK(d.first == 0.0f && d.second);
}
