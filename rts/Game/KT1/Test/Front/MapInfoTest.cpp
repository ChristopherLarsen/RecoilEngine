/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "../KT1Test.h"
#include "Game/KT1/Core/Front/MapInfo.h"

using namespace KT1::Core::Front;

namespace {
std::string Key(const std::string& key, const std::string&) { return "<" + key + ">"; }
const InfoLine* Find(const std::vector<InfoLine>& lines, const std::string& label) {
	for (const auto& line: lines) if (line.label == label) return &line;
	return nullptr;
}
}

KT1_CASE("FRONT-MAPINFO", "UI7: the F12 window lists the map with its size and description, then the known match options with the chosen value's help, and no other option") {
	Map map;
	map.title = "Seton's Clutch";
	map.sizeLabel = "20 km";
	map.description = "An island.";
	const auto rows = SkirmishOptions(false);
	const auto lines = MapInfoLines(&map, "setons_1.0", {{"m0_secret", "1"}, {"restrict_units", "air_t1,land_t2"}}, false, Key);

	KT1_CHECK(lines.size() == rows.size() + 3);
	KT1_CHECK(lines[0].label == "Seton's Clutch" && lines[0].value == "20 km" && lines[0].detail == "An island.");
	KT1_CHECK(lines.back().value == "land t2");
	KT1_CHECK(Find(lines, "m0 secret") == nullptr && Find(lines, "<skirmish.restr.banned>") != nullptr);

	// every option has a line, and a chosen value's help wins over the option's
	for (const auto& row: rows) {
		for (const auto& choice: row.choices) {
			if (choice.help.empty() || row.literal) continue;
			const auto chosen = MapInfoLines(nullptr, "x", {{row.key, choice.value.Text()}}, false, Key);
			const auto* line = Find(chosen, "<" + row.label + ">");
			KT1_CHECK(line != nullptr && line->detail == "<" + choice.help + ">");
		}
	}
	KT1_CHECK(MapInfoLines(nullptr, "x", {}, false, Key)[0].label == "x");
}
