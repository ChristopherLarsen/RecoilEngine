/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Draw/GroundShade/ShadeRules.h, engine-free (LUA-FREE D08).

#include "../KT1Test.h"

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
		{"", "Reach", "lunar"},
		{"Bare 1", "Bare", ""},
	};
	KT1_CHECK(BiomeOfMap(rows, "M14 Narrows 0.0.1") == "tundra");
	KT1_CHECK(BiomeOfMap(rows, "Cinder Reach 0.0.2") == "meadow");
	KT1_CHECK(BiomeOfMap(rows, "Long Reach") == "lunar");
	KT1_CHECK(BiomeOfMap(rows, "Bare 1") == "default");
	KT1_CHECK(BiomeOfMap(rows, "Elsewhere") == "default");
	KT1_CHECK(BiomeOfMap({}, "Elsewhere") == "default");
}

KT1_CASE("GSHADE-SIGHT", "a death marks for its own side when the point is in sight, and for a full view always") {
	KT1_CHECK(ViewerMarks(1, true, 1, false));
	KT1_CHECK(!ViewerMarks(1, false, 1, false));
	KT1_CHECK(!ViewerMarks(0, true, 1, false));
	KT1_CHECK(ViewerMarks(0, false, 1, true));
}
