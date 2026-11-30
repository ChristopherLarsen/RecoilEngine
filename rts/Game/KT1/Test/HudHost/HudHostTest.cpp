/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/HudHost/HudHostRules.h, engine-free. Cases as tools/test/cases/ui_scale_fit.lua and
// tools/ui/hudstyle/test_layout_default.py give them for the Lua.

#include "../KT1Test.h"

#include "Game/KT1/Core/HudHost/HudHostRules.h"

using namespace KT1::Core::HudHost;

KT1_CASE("HUDHOST-LAYOUT-START", "a match always starts in C; a saved A or B is migrated, none or C is not") {
	std::string layout; int stamp = 0;
	LayoutStart s = StartLayout("", layout, stamp);
	KT1_CHECK(s.layout == "c" && !s.migrated && layout == "c" && stamp == 2);
	s = StartLayout("c", layout, stamp);
	KT1_CHECK(!s.migrated);
	s = StartLayout("a", layout, stamp);
	KT1_CHECK(s.migrated && layout == "c");
	KT1_CHECK(KnownLayout("c") && !KnownLayout("b"));
}

KT1_CASE("HUDHOST-NEED-HEIGHT", "the floor until the economy panel is measured, then the stack") {
	const ScaleBudget b;
	KT1_CHECK_EQ(NeedHeight(b, -1), 720.0f);
	KT1_CHECK_EQ(NeedHeight(b, 100), 720.0f);         // 16 + 100 + 8 + 396 + 56 = 576 < 720
	KT1_CHECK_EQ(NeedHeight(b, 327), 803.0f);         // the status-card economy panel (2026-11-13)
}

KT1_CASE("HUDHOST-FIT-SCALE", "the wanted scale held to what the window height allows") {
	const ScaleBudget b;
	KT1_CHECK_EQ(FitScale(b, 1.0f, 1080, 327), 1.0f);
	KT1_CHECK_EQ(FitScale(b, 1.5f, 1080, 327), 1080.0f / 803.0f);   // 150 % at 1920 x 1080 (L11004, L11059)
	KT1_CHECK_EQ(FitScale(b, 2.0f, 1440, -1), 2.0f);
}
