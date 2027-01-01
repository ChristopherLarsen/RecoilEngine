/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Where an army's income and spending come from, for the box that opens over the resources. What a unit pays for its upkeep is
// known by unit; work, shots and abilities ask without saying what for, so they are one line: what was granted less the upkeep
// above it. The lines always add up to the figures on the panel. No engine include.

#ifndef KT1_CORE_HUDECONOMY_SOURCES_H
#define KT1_CORE_HUDECONOMY_SOURCES_H

#include "Panel.h"
#include "../Economy/EconomyTypes.h"
#include "Game/KT1/Core/HudKit/Amount.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <string_view>
#include <vector>

namespace KT1::Core::HudEconomy {

enum class Kind { Extractor, Generator, Converter, Sensor, Other };
inline constexpr std::size_t KINDS = 5;

// sensor: it carries a shield, a sensor or a counter field. command: a command unit; it and its deputies produce by themselves, and
// what they pay is for more than their shield
inline Kind KindOf(std::string_view code, bool converter, bool sensor, bool command) {
	const auto has = [code](std::string_view part) { return code.find(part) != std::string_view::npos; };
	if (converter) return Kind::Converter;
	if (command || code.starts_with("T3-LAND-DEPUTY-")) return Kind::Other;
	if (has("-MEX-")) return Kind::Extractor;
	if (has("-PGEN-") || has("-HYDRO-")) return Kind::Generator;
	return sensor ? Kind::Sensor : Kind::Other;
}

struct Sources {
	std::array<Economy::Amounts, KINDS> made{}, upkeep{};   // per second
	int convertersOn = 0, convertersOff = 0;
	float convertersNeed = 0;            // Power for all of them

	void Add(Kind kind, const Economy::UnitRates& rates) {
		const auto add = [](Economy::Amounts& to, const Economy::Amounts& v) { to.m += v.m; to.e += v.e; };
		add(made[static_cast<std::size_t>(kind)], rates.made);
		add(upkeep[static_cast<std::size_t>(kind)], rates.upkeep);
		if (kind != Kind::Converter) return;
		++(rates.running ? convertersOn : convertersOff);
		convertersNeed += rates.powerDemand;
	}
};

struct Line {
	const char* text;                    // hud.eco.<text>
	float amount;                        // spending below 0
};

inline std::vector<Line> Lines(const Sources& from, bool material, const Resource& face) {
	constexpr std::array<const char*, KINDS> NAMES{"extractors", "generators", "converters", "sensors", "others"};
	const auto of = [material](const Economy::Amounts& a) { return material ? a.m : a.e; };
	const auto shows = [](float v) { return !HudKit::NoAmount(v); };
	const bool converters = from.convertersOn + from.convertersOff > 0;   // their line stays when all are off
	std::vector<Line> out;
	for (std::size_t i = 0; i < KINDS; ++i) if (const float v = of(from.made[i]); shows(v) || (material && converters && static_cast<Kind>(i) == Kind::Converter)) out.push_back({NAMES[i], v});
	if (shows(face.reclaim)) out.push_back({"reclaim", face.reclaim});
	const float granted = face.granted.value_or(0.0f);
	float rest = granted;
	for (const Kind kind: {Kind::Extractor, Kind::Generator, Kind::Converter, Kind::Sensor}) {
		const auto i = static_cast<std::size_t>(kind);
		if (const float v = of(from.upkeep[i]); shows(v) || (!material && converters && kind == Kind::Converter)) {
			out.push_back({NAMES[i], -v});
			rest -= v;
		}
	}
	out.push_back({"building", -std::max(0.0f, rest)});
	if (face.store && Empty(*face.store, material)) if (const float missing = face.request.value_or(0.0f) - granted; missing > 0.0f && shows(missing)) out.push_back({"missing", -missing});
	return out;
}

} // namespace KT1::Core::HudEconomy

#endif
