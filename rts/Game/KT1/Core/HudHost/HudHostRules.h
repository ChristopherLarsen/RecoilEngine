/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system HudHost (LUA-FREE U01): the layout rules of the native HUD host. No engine include: tested
// engine-free (Test/HudHost/HudHostTest.cpp).
// Ported from code/LuaUI/hud/layout_default.lua (which layout a match starts in) and code/LuaUI/hud/scale_fit.lua (layout
// C's height budget for the UI scale). The numbers are the Lua's; all DESIGN (2026-11-08 and 2026-11-25).

#ifndef KT1_HUD_HOST_RULES_H
#define KT1_HUD_HOST_RULES_H

#include <algorithm>
#include <string>

namespace KT1::Core::HudHost {

// layout_default.lua: one in-match layout, C (owner 2026-10-28); A and B were removed (owner 2026-11-08)
constexpr const char* DEFAULT_LAYOUT = "c";
constexpr int LAYOUT_MIGRATION = 2;     // the profile's layoutC stamp

inline bool KnownLayout(const std::string& name) { return name == DEFAULT_LAYOUT; }

struct LayoutStart {
	std::string layout;   // always C
	bool migrated;        // a saved layout other than C was there
};

// L.Start(profile): the profile is set to C with the migration stamp; migrated when a different saved layout was there
// (savedLayout empty: the profile had none)
inline LayoutStart StartLayout(const std::string& savedLayout, std::string& profileLayout, int& profileLayoutC) {
	profileLayoutC = LAYOUT_MIGRATION;
	profileLayout = DEFAULT_LAYOUT;
	return {DEFAULT_LAYOUT, !savedLayout.empty() && savedLayout != DEFAULT_LAYOUT};
}

// scale_fit.lua: the left side stacks the economy panel (from the left column's 16 dp) and the build menu (56 dp up, at most
// the five-row menu's 396 dp), 8 dp apart
struct ScaleBudget {
	float minDpHeight = 720;   // DESIGN (2026-11-08): the floor of the budget
	float leftTop = 16;
	float leftGap = 8;
	float buildMax = 396;
	float buildBottom = 56;
};

// M.NeedHeight(ecoDp): the height layout C needs, in dp, for an economy panel ecoDp high (ecoDp < 0: not measured yet)
inline float NeedHeight(const ScaleBudget& b, float ecoDp) {
	if (ecoDp < 0) return b.minDpHeight;
	return std::max(b.minDpHeight, b.leftTop + ecoDp + b.leftGap + b.buildMax + b.buildBottom);
}

// M.Fit(want, vsy, ecoDp): the px per dp layout C may use on a vsy-high window
inline float FitScale(const ScaleBudget& b, float want, float vsy, float ecoDp) {
	return std::min(want, vsy / NeedHeight(b, ecoDp));
}

} // namespace KT1::Core::HudHost

#endif
