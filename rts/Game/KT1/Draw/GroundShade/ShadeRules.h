/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 GroundShade: the decisions of LuaUI/Widgets/gfx_ground_shade.lua that are not about the layers themselves: the
// level asked for, the debug overlay, the map's biome and whether the viewer's script would hear of a death. Engine-free.

#ifndef KT1_SHADE_RULES_H
#define KT1_SHADE_RULES_H

#include <cctype>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Game/KT1/Data/Json.h"

namespace KT1::GroundShade {

constexpr int LEVEL_MAX = 2;              // DESIGN: 0 off, 1 low, 2 full

// the script's tonumber: the whole text is one number, spaces around it allowed
inline bool NumberOf(const std::string& text, float& out) {
	const char* begin = text.c_str();
	char* end = nullptr;
	const float value = std::strtof(begin, &end);
	if (end == begin) return false;
	while (std::isspace(static_cast<unsigned char>(*end)) != 0) ++end;
	if (*end != '\0') return false;
	out = value;
	return true;
}

// 0 .. LEVEL_MAX; a fraction drops to the level below (it draws the same picture)
inline int ClampLevel(float level) {
	if (!(level > 0.0f)) return 0;
	return (level >= static_cast<float>(LEVEL_MAX)) ? LEVEL_MAX : static_cast<int>(level);
}

// the mod option when it is given (not a number: full), else the setting's value
inline int LevelAsked(const std::string& modOption, int setting) {
	if (modOption.empty()) return ClampLevel(static_cast<float>(setting));
	float value = 0.0f;
	return NumberOf(modOption, value) ? ClampLevel(value) : LEVEL_MAX;
}

// ground_shade_debug: above 0 the shader runs the full level; exactly 1 draws the scorch texture stronger
struct DebugMode {
	bool full = false;
	bool scorch = false;
};
inline DebugMode DebugOf(const std::string& modOption) {
	float value = 0.0f;
	if (!NumberOf(modOption, value)) return {};
	return {value > 0.0f, value == 1.0f};
}

struct MapRow {
	std::optional<std::string> name, title;
	std::string biome;
};

// Lua's truth test skips false and nil. string.find converts numeric needles;
// an actual empty string still matches.
template<typename LuaRow>
std::optional<std::string> ReadLegacyAlias(const LuaRow& row, const char* key) {
	const auto type = row.GetType(key);
	if (type != LuaRow::STRING && type != LuaRow::NUMBER) return std::nullopt;
	return row.GetString(key, "");
}

// The authored catalogue is ordered. A null entry ends the original Lua ipairs walk.
inline std::vector<MapRow> ParseMapCatalog(std::string_view text) {
	Data::Node catalog;
	std::string error;
	if (!Data::ReadList(text, catalog, error)) return {};
	std::vector<MapRow> rows;
	for (const Data::Node& row : catalog.items) {
		if (row.kind == Data::Node::Kind::Null) break;
		if (row.kind != Data::Node::Kind::Object) return {};
		const auto field = [&row](const char* key) -> std::optional<std::string> {
			const Data::Node* value = row.Find(key);
			return value != nullptr && value->kind == Data::Node::Kind::String ? std::make_optional(value->text) : std::nullopt;
		};
		rows.push_back({field("name"), field("title"), field("biome").value_or("")});
	}
	return rows;
}

// The first literal, case-sensitive name or title match wins, even when its biome is absent.
inline std::string BiomeOfMap(const std::vector<MapRow>& rows, const std::string& mapName) {
	const auto part = [&mapName](const std::optional<std::string>& text) {
		return text && mapName.find(*text) != std::string::npos;
	};
	for (const MapRow& row : rows) {
		if (part(row.name) || part(row.title)) return row.biome.empty() ? std::string("default") : row.biome;
	}
	return "default";
}

// LuaUI hears of a death only of its ally team's units (any with a full view); the widget then wants the point in sight
inline bool ViewerMarks(int unitAllyTeam, bool pointSeen, int viewerAllyTeam, bool fullView) {
	return fullView || (unitAllyTeam == viewerAllyTeam && pointSeen);
}

} // namespace KT1::GroundShade

#endif
