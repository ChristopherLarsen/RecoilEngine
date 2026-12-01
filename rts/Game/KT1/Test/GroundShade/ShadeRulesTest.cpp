/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Draw/GroundShade/ShadeRules.h, engine-free (LUA-FREE D08).

#include "Game/KT1/Core/Registry/GroundShadeDefaults.h"
#include "../KT1Test.h"

#include "Game/KT1/Draw/GroundShade/ShadeLayers.h"
#include "Game/KT1/Draw/GroundShade/ShadeRules.h"

using namespace KT1::GroundShade;

KT1_CASE("GSHADE-ASKED", "the mod option wins over the setting; both are clamped; a word means full") {
	KT1_CHECK_EQ(LevelAsked("", 0), 0);
	KT1_CHECK_EQ(LevelAsked("", 1), 1);
	KT1_CHECK_EQ(LevelAsked("", 7), 2);
	KT1_CHECK_EQ(LevelAsked("", -1), 0);
	KT1_CHECK_EQ(LevelAsked("0", 2), 0);
	KT1_CHECK_EQ(LevelAsked(" 1 ", 0), 1);
	KT1_CHECK_EQ(LevelAsked("1.5", 0), 1);
	KT1_CHECK_EQ(LevelAsked("9", 0), 2);
	KT1_CHECK_EQ(LevelAsked("-3", 2), 0);
	KT1_CHECK_EQ(LevelAsked("on", 0), 2);
	KT1_CHECK_EQ(LevelAsked("2x", 0), 2);
}

KT1_CASE("GSHADE-DEBUG", "the debug overlay: 1 the scorch, any higher number the full level, a word nothing") {
	KT1_CHECK(!DebugOf("").full);
	KT1_CHECK(!DebugOf("0").full);
	KT1_CHECK(DebugOf("1").full && DebugOf("1").scorch);
	KT1_CHECK(DebugOf("2").full && !DebugOf("2").scorch);
	KT1_CHECK(!DebugOf("yes").full);
}

KT1_CASE("GSHADE-MAP", "the first row whose name or title is in the map's name gives the biome") {
	const std::vector<MapRow> rows = {
		{"M14 Narrows 0.0.1", "M14 Narrows", "tundra"},
		{"Cinder Reach 0.0.1", "Cinder Reach", "meadow"},
		{std::nullopt, "Reach", "lunar"},
		{"Bare 1", "Bare", ""},
	};
	KT1_CHECK(BiomeOfMap(rows, "M14 Narrows 0.0.1") == "tundra");
	KT1_CHECK(BiomeOfMap(rows, "Cinder Reach 0.0.2") == "meadow");
	KT1_CHECK(BiomeOfMap(rows, "Long Reach") == "lunar");
	KT1_CHECK(BiomeOfMap(rows, "Bare 1") == "default");
	KT1_CHECK(BiomeOfMap(rows, "Elsewhere") == "default");
	KT1_CHECK(BiomeOfMap({}, "Elsewhere") == "default");
}

KT1_CASE("GSHADE-MAP-CATALOG", "the generated catalogue keeps literal aliases, first-row precedence and the default biome") {
	const auto rows = ParseMapCatalog(R"([
		{"name":"Whiteout Tundra 0.0.1", "title":"Whiteout Tundra", "biome":"tundra", "startSpots":[[1,2]]},
		{"name":"Whiteout Tundra 0.0.2", "title":"Whiteout", "biome":"lunar"},
		{"title":"Hollow [Meadow]", "biome":"meadow"},
		{"title":"Bare", "biome":"dunes"},
		{"title":"No biome"}
	])");
	KT1_CHECK_EQ(rows.size(), 5u);
	KT1_CHECK(BiomeOfMap(rows, "Whiteout Tundra 0.0.1") == "tundra");
	KT1_CHECK(BiomeOfMap(rows, "Whiteout Tundra 0.0.2") == "tundra");
	KT1_CHECK(BiomeOfMap(rows, "Mini Hollow [Meadow] 1.2") == "meadow");
	KT1_CHECK(BiomeOfMap(rows, "Hollow Meadow") == "default");
	KT1_CHECK(BiomeOfMap(rows, "whiteout tundra") == "default");
	KT1_CHECK(BiomeOfMap(rows, "No biome") == "default");

	const ShadeConfig config;
	const float defaultAmp = BiomeOf(config, "default").amp;
	KT1_CHECK(BiomeOf(config, BiomeOfMap(rows, "Whiteout Tundra 0.0.2")).amp != defaultAmp);
	KT1_CHECK_EQ(BiomeOf(config, BiomeOfMap(rows, "Bare")).amp, defaultAmp);
}

KT1_CASE("GSHADE-MAP-CATALOG-INVALID", "bad input and a missing catalogue produce the default rather than a partial match") {
	KT1_CHECK(ParseMapCatalog("").empty());
	KT1_CHECK(ParseMapCatalog(R"({"title":"Whiteout Tundra","biome":"tundra"})").empty());
	KT1_CHECK(ParseMapCatalog(R"([{"title":"Whiteout Tundra","biome":"tundra"},])").empty());
	KT1_CHECK(ParseMapCatalog(R"([{"title":"Whiteout Tundra","biome":"tundra"}] [] )").empty());
	KT1_CHECK(ParseMapCatalog(R"([{"title":"Whiteout Tundra","biome":"tundra","biome":"lunar"}])").empty());
	KT1_CHECK(ParseMapCatalog(R"([{"title":"Whiteout Tundra","biome":"tundra","metadata":{"x":1,"x":2}}])").empty());
	KT1_CHECK(ParseMapCatalog(R"([{"title":"Whiteout Tundra","biome":"tundra","metadata":[1e999]}])").empty());
	const auto rows = ParseMapCatalog(R"([null,{"title":"Whiteout Tundra","biome":"tundra"}])");
	KT1_CHECK(BiomeOfMap(rows, "Whiteout Tundra") == "default");
	const auto falseAlias = ParseMapCatalog(R"([{"name":false,"title":false,"biome":"lunar"},{"title":"Whiteout","biome":"tundra"}])");
	KT1_CHECK(BiomeOfMap(falseAlias, "Whiteout Tundra") == "tundra");
	KT1_CHECK(BiomeOfMap(falseAlias, "Any map") == "default");
	const auto emptyAlias = ParseMapCatalog(R"([{"title":"","biome":"tundra"}])");
	KT1_CHECK(BiomeOfMap(emptyAlias, "Any map") == "tundra");
}

KT1_CASE("GSHADE-LEGACY-ALIAS", "legacy Lua false does not shadow a later map row, and a true empty string still matches") {
	struct Row {
		enum Type { NIL, BOOLEAN, STRING, NUMBER };
		Type type;
		std::string text;
		Type GetType(const char*) const { return type; }
		std::string GetString(const char*, const char*) const { return text; }
	};
	const std::vector<MapRow> rows{
		{ReadLegacyAlias(Row{Row::BOOLEAN, ""}, "name"), ReadLegacyAlias(Row{Row::NIL, ""}, "title"), "lunar"},
		{ReadLegacyAlias(Row{Row::STRING, "Whiteout"}, "name"), std::nullopt, "tundra"},
	};
	KT1_CHECK(BiomeOfMap(rows, "Whiteout Tundra") == "tundra");
	KT1_CHECK(BiomeOfMap(rows, "Any other map") == "default");
	auto empty = ReadLegacyAlias(Row{Row::STRING, ""}, "title");
	KT1_CHECK(empty.has_value() && empty->empty());
	KT1_CHECK(ReadLegacyAlias(Row{Row::NUMBER, "42"}, "title") == "42");
}

KT1_CASE("GSHADE-SIGHT", "a death marks for its own side when the point is in sight, and for a full view always") {
	KT1_CHECK(ViewerMarks(1, true, 1, false));
	KT1_CHECK(!ViewerMarks(1, false, 1, false));
	KT1_CHECK(!ViewerMarks(0, true, 1, false));
	KT1_CHECK(ViewerMarks(0, false, 1, true));
}

KT1_CASE("GSHADE-DEFAULT-PREVIEW", "only the named primary preview opts its two owners into defaults; explicit switches still roll back") {
	namespace Archive = KT1::Core::Registry;
	using Archive::SwitchMode;
	KT1_CHECK(Archive::GroundShadeDefaultPreview(Archive::GROUND_SHADE_DEFAULT_GAME));
	KT1_CHECK(!Archive::GroundShadeDefaultPreview("Kardashev Type One 0.2.0"));
	KT1_CHECK(!Archive::GroundShadeDefaultPreview("Kardashev Type One 0.2.1-d08"));
	KT1_CHECK(Archive::PreviewEffectsDefault("groundshade"));
	KT1_CHECK(Archive::PreviewEffectsDefault("fxevents"));
	KT1_CHECK(!Archive::PreviewEffectsDefault("fxlights"));
	KT1_CHECK(Archive::GroundShadePreviewMode(SwitchMode::On, SwitchMode::On) == SwitchMode::On);
	KT1_CHECK(Archive::GroundShadePreviewMode(SwitchMode::Off, SwitchMode::On) == SwitchMode::Off);
	KT1_CHECK(Archive::GroundShadePreviewMode(SwitchMode::On, SwitchMode::Off) == SwitchMode::Off);
	KT1_CHECK(Archive::GroundShadePreviewMode(SwitchMode::On, SwitchMode::Check) == SwitchMode::Off);
}

KT1_CASE("GSHADE-PREVIEW-SAVE-SEAL", "bind the preview save to its own engine and primary game/map, with older archive identity unchanged") {
	namespace Archive = KT1::Core::Registry;
	const char* seal = Archive::GroundShadePreviewSaveSeal(Archive::GROUND_SHADE_DEFAULT_GAME);
	KT1_CHECK(seal != nullptr && std::string_view(seal) == Archive::GROUND_SHADE_DEFAULT_SAVE_SEAL);
	KT1_CHECK(Archive::HasGroundShadePreviewSaveSeal("engine kt1-d08-defaults-v1:game:map")); // distinguish old preview seals from legacy saves
	const std::string version = std::string("engine") + seal + Archive::GROUND_SHADE_FULL_STATE_LAYOUT + "game:map";
	KT1_CHECK(version == "engine kt1-d08-defaults-v1:full:game:map");
	KT1_CHECK(Archive::GroundShadePreviewSaveSeal("Kardashev Type One 0.2.0") == nullptr);
}
