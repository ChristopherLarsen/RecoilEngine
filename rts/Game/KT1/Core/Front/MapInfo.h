/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end: what the F12 window lists. No engine include.

#ifndef KT1_CORE_FRONT_MAP_INFO_H
#define KT1_CORE_FRONT_MAP_INFO_H

#include "Catalog.h"
#include "Launch.h"
#include "Options.h"
#include "Game/KT1/Core/MatchOptions/UnitPresets.h"

#include <algorithm>
#include <functional>

namespace KT1::Core::Front {

// label and value are the row; detail is what the lower pane says when the row is chosen
struct InfoLine {
	std::string label, value, detail;
};

// a string key, with one argument where the text has a place for it
using InfoText = std::function<std::string(const std::string&, const std::string&)>;

// PARITY (UI7): a skirmish's F12 window lists the map (name, size, description on choosing it) and the match options the setup
// screen knows, each with the chosen value and that value's help; other options are not listed (lua.nx2
// lua/ui/game/objectiveDetail.lua:599-647, Refresh and ExtractStrings).
inline std::vector<InfoLine> MapInfoLines(const Map* map, const std::string& mapName, const std::map<std::string, std::string>& options,
	bool development, const InfoText& text) {
	std::vector<InfoLine> out;
	if (map == nullptr) out.push_back({ShortName(mapName), "", ""});
	else out.push_back({map->title.empty() ? ShortName(mapName) : map->title, map->sizeLabel, map->description});
	for (const auto& row: SkirmishOptions(development)) {
		auto shown = MatchValue(row, options);
		std::string help = row.help;
		for (const auto& choice: row.choices) {
			if (choice.value.Text() != shown) continue;
			if (!choice.text.empty()) shown = text(choice.text, shown);
			if (!choice.help.empty()) help = choice.help;
			break;
		}
		if (row.key == "restrictions" && shown == "none") shown = text("skirmish.preset.none", "");
		out.push_back({row.literal ? row.label : text(row.label, ""), shown, row.literal || help.empty() ? help : text(help, "")});
	}
	// DESIGN: the units a custom restriction bans, which the original's window does not list
	for (const auto& [raw, value]: options) {
		const std::string key = raw.starts_with("kt1_") || raw.starts_with("opt_") ? raw.substr(4) : raw;
		if (!key.starts_with("restrict_")) continue;
		for (auto item: Split(value, ',')) {
			if (item.empty()) continue;
			if (key == "restrict_presets") {
				for (const auto& preset: MatchOptions::UNIT_PRESETS) {
					if (item != preset.key) continue;
					item = text("skirmish.restr.p." + item, "");
					break;
				}
			} else std::replace(item.begin(), item.end(), '_', ' ');
			out.push_back({text("skirmish.restr.banned", ""), item, ""});
		}
	}
	return out;
}

} // namespace KT1::Core::Front

#endif
