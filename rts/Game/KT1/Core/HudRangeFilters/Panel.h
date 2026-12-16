/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// U04: the range filters panel's client-only state transformations and markup.
#ifndef KT1_CORE_HUD_RANGE_FILTERS_PANEL_H
#define KT1_CORE_HUD_RANGE_FILTERS_PANEL_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>

namespace KT1::Core::HudRangeFilters {

struct Row {
	const char* key;
	const char* name;
};

inline constexpr Row CONDITIONS[] = {
	{"selected", "Selected units"}, {"hovered", "Hovered unit"}, {"preview", "Structure being placed"}, {"all", "All my units"},
};
inline constexpr Row FILTERS[] = {
	{"antiair", "Anti-air"}, {"antinaval", "Anti-naval"}, {"defence", "Countermeasures"},
	{"direct", "Direct fire"}, {"indirect", "Indirect fire"}, {"build", "Build reach"},
	{"radar", "Radar"}, {"sonar", "Sonar"}, {"omni", "Deep sensor"}, {"counter", "Counter-intel"},
};

struct Section {
	Row row;
	std::size_t first;
	std::size_t last;
	std::array<float, 3> colour;
};

// DESIGN: the sections, order and merged samples are from LuaUI/lib/range_filters.lua.
inline constexpr Section SECTIONS[] = {
	{{"mil", "Military"}, 0, 6, {1.0f, 0.45f, 0.25f}},
	{{"intel", "Intel"}, 6, 10, {0.3f, 0.8f, 1.0f}},
};

struct State {
	std::array<bool, std::size(FILTERS)> on;
	std::array<bool, std::size(SECTIONS)> combine;
	std::array<bool, std::size(CONDITIONS)> cond;
};

inline State Defaults() {
	State state{};
	state.on.fill(true);
	state.cond.fill(true);
	state.cond.back() = false;           // 20-050: every unit's rings only when asked for
	return state;
}

// The panel and the ring renderer restore the same profile. Missing conditions mean "on" to the renderer,
// so even the opt-in "all" key must be present with its default.
template<class Settings, class Visit>
void VisitParts(Settings& state, Visit visit) {
	visit("on", state.on, [](std::size_t i) { return FILTERS[i].key; });
	visit("combine", state.combine, [](std::size_t i) { return SECTIONS[i].row.key; });
	visit("cond", state.cond, [](std::size_t i) { return CONDITIONS[i].key; });
}

enum class Part { On, Combine, Condition, Section };

struct Control {
	std::string id;
	Part part;
	std::size_t index;
};

inline auto Controls() {
	std::array<Control, std::size(CONDITIONS) + std::size(SECTIONS) * 2 + std::size(FILTERS)> controls;
	std::size_t next = 0;
	for (std::size_t i = 0; i < std::size(CONDITIONS); ++i)
		controls[next++] = {std::string("rfc-") + CONDITIONS[i].key, Part::Condition, i};
	for (std::size_t i = 0; i < std::size(SECTIONS); ++i) {
		const auto& section = SECTIONS[i];
		controls[next++] = {std::string("rfs-") + section.row.key, Part::Section, i};
		controls[next++] = {std::string("rfm-") + section.row.key, Part::Combine, i};
		for (std::size_t f = section.first; f < section.last; ++f)
			controls[next++] = {std::string("rff-") + FILTERS[f].key, Part::On, f};
	}
	return controls;
}

inline std::size_t Active(const State& state, const Section& section) {
	return std::count(state.on.begin() + section.first, state.on.begin() + section.last, true);
}

template<class Change>
void Toggle(const State& state, const Control& control, Change change) {
	const auto i = control.index;
	switch (control.part) {
		case Part::On: change(Part::On, i, !state.on[i]); return;
		case Part::Combine: change(Part::Combine, i, !state.combine[i]); return;
		case Part::Condition: change(Part::Condition, i, !state.cond[i]); return;
		case Part::Section:
			const auto& section = SECTIONS[i];
			const bool enable = Active(state, section) == 0;
			for (std::size_t f = section.first; f < section.last; ++f)
				change(Part::On, f, enable);
	}
}

struct Look {
	float width;
	bool solid;
	int on;
	int period;
	std::array<float, 3> colour;
};
using Palette = std::array<Look, std::size(FILTERS)>;

inline const char* Role(std::size_t i) {
	return i == std::size(FILTERS) - 1 ? "stealth_radar" : FILTERS[i].key;
}

inline std::string Hex(const std::array<float, 3>& colour) {
	constexpr char digits[] = "0123456789abcdef";
	std::string result = "#";
	for (const float channel: colour) {
		// Lua numbers and each arithmetic operation in SampleRml are single precision.
		const float scaled = channel * 255.0f;
		const int rounded = static_cast<int>(std::floor(scaled + 0.5f));
		result.push_back(digits[rounded / 16]);
		result.push_back(digits[rounded % 16]);
	}
	return result;
}

inline void AddSample(std::string& out, const Look& look) {
	// DESIGN: LuaUI/lib/range_filters.lua uses a 36 dp sample, two dp per width factor/segment.
	constexpr int total = 36;
	const float scaled = look.width * 2.0f;
	const auto height = std::to_string(std::max(1, static_cast<int>(std::floor(scaled + 0.5f))));
	const auto colour = Hex(look.colour);
	const auto dash = [&](int width, const std::string& margin) {
		out += "<span class=\"rf-dash\" style=\"width:" + std::to_string(width) + "dp;height:" + height
			+ "dp;" + margin + "background-color:" + colour + ";\"></span>";
	};
	if (look.solid) {
		dash(total, "");
		return;
	}
	const int on = look.on * 2;
	const int period = look.period * 2;
	const auto margin = "margin-right:" + std::to_string(period - on) + "dp;";
	for (int used = 0; used + on <= total; used += period)
		dash(on, margin);
}

inline std::string Paint(const State& state, const Palette& palette) {
	std::string out;
	for (std::size_t i = 0; i < std::size(CONDITIONS); ++i) {
		const auto& row = CONDITIONS[i];
		out += "<div class=\"rf-row\"><span class=\"rf-box" + std::string(state.cond[i] ? " on" : "")
			+ "\" id=\"rfc-" + row.key + "\"></span><span class=\"rf-name\">" + row.name + "</span></div>";
	}
	for (std::size_t i = 0; i < std::size(SECTIONS); ++i) {
		const auto& section = SECTIONS[i];
		const auto active = Active(state, section);
		const char* flag = active == 0 ? "" : active == section.last - section.first ? " on" : " partial";
		out += "<div class=\"rf-row rf-head\"><span class=\"rf-box" + std::string(flag)
			+ "\" id=\"rfs-" + section.row.key + "\"></span><span class=\"rf-name\">" + section.row.name
			+ "</span><span class=\"rf-combine" + (state.combine[i] ? " on" : "") + "\" id=\"rfm-"
			+ section.row.key + "\">Combine</span></div>";
		for (std::size_t f = section.first; f < section.last; ++f) {
			const auto& row = FILTERS[f];
			out += "<div class=\"rf-row rf-child\"><span class=\"rf-box" + std::string(state.on[f] ? " on" : "")
				+ "\" id=\"rff-" + row.key + "\"></span><span class=\"rf-name\">" + row.name
				+ "</span><span class=\"rf-sample\" id=\"rfp-" + row.key + "\">";
			if (state.on[f]) {
				// DESIGN: the merged width and solid dash come from the original RF.MERGED.
				AddSample(out, state.combine[i] ? Look{1.6f, true, 0, 0, section.colour} : palette[f]);
			}
			out += "</span></div>";
		}
	}
	return out;
}

inline std::pair<float, bool> Tick(float elapsed, float dt) {
	elapsed += dt;
	// Original HUD range-filter update rate. The old widget discards overshoot.
	if (elapsed < 0.25f) return {elapsed, false};
	return {0.0f, true};
}

} // namespace KT1::Core::HudRangeFilters

#endif
