/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system HudHost (LUA-FREE U01): the layout rules of the native HUD host. No engine include: tested
// engine-free (Test/HudHost/HudHostTest.cpp).
// Ported from code/LuaUI/hud/layout_default.lua (which layout a match starts in) and code/LuaUI/hud/scale_fit.lua (layout
// C's height budget for the UI scale). The numbers are the Lua's; all DESIGN (2026-11-08 and 2026-11-25).

#ifndef KT1_HUD_HOST_RULES_H
#define KT1_HUD_HOST_RULES_H

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>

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
// An absent field and a present empty string have different migration behavior.
inline LayoutStart StartLayout(std::optional<std::string_view> savedLayout, std::string& profileLayout, int& profileLayoutC) {
	const bool migrated = savedLayout.has_value() && *savedLayout != DEFAULT_LAYOUT;
	profileLayoutC = LAYOUT_MIGRATION;
	profileLayout = DEFAULT_LAYOUT;
	return {DEFAULT_LAYOUT, migrated};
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

// hud_core.lua hud.Scale / hud.EffectiveScale / hud.ApplyScale: the UI scale the player chose (profile uiscale, percent;
// none: 125 % below 900 px high, else 100 %), held so the panels fit
struct ScaleInputs {
	float vsx = 1920, vsy = 1080;   // view size, px
	float uiscale = 0;                // profile percent, 0: none saved
	float displayScale = 0;         // Windows scale of a windowed display (WG.display, Q10); 0: not reported
	float ecoDp = -1;               // the economy panel's measured height, dp (< 0: not yet)
	bool layoutC = true;
};

struct ScaleRules {
	float minDpWidth = 1280;   // the panels need about this many dp across
	float dpiFloor = 0.75f;    // Q82: in a window dp is at least this times the display scale
	float cFloor = 0.75f;      // layout C: 12 px per 16 px at least (D-spec 0)
	ScaleBudget budget;
};

// The legacy panel arrangement ("c") is distinct from the player's pair of scale settings.
inline constexpr const char* PRESET_KEY = "layoutPreset";
inline const char* OptionKey(const char* id) { return std::string_view(id) == "layout" ? PRESET_KEY : id; }
// owner 2026-12-31: the adjacency lines' switch goes away later, so the options show it in red
inline std::string RowColour(std::string_view id) { return id == "adjacencylines" ? " style=\"color: #ff7a6b;\"" : ""; }   // DESIGN: the red
struct LayoutScales { float ui, icon; };
inline std::optional<LayoutScales> LayoutPreset(std::string_view name) {
	if (name == "classic") return LayoutScales{100.0f, 1.0f};
	if (name == "compact") return LayoutScales{75.0f, 1.0f};
	if (name == "large") return LayoutScales{150.0f, 1.5f};
	return std::nullopt;
}

// PARITY (UI7): the layout keys step through the layouts and wrap (lua.nx2 lua/keymap/defaultKeyMap.lua:18-19, switch_layout_up
// and _down); ours are the presets, in the options row's order. No preset chosen: from the classic one.
inline std::string_view NextPreset(std::string_view now, int step) {
	constexpr std::string_view ORDER[] = {"classic", "compact", "large"};
	constexpr int COUNT = static_cast<int>(std::size(ORDER));
	int at = 0;
	for (int i = 0; i < COUNT; ++i) if (ORDER[i] == now) at = i;
	return ORDER[((at + step) % COUNT + COUNT) % COUNT];
}

// A horizontal scroll can carry an explicit zero vertical amount. A missing amount
// remains a direction-only call, which the map treats as one notch.
constexpr bool EmptyWheel(bool numeric, float amount) { return numeric && amount == 0.0f; }

// UI28: the original has no card over a wreck or a prop (faf-re sim/CCommandLuaFunctionRegistrations.cpp
// GetRolloverInfo: units only). Ours is an extra, the option wreckcard, off unless the profile says true.
inline bool HoverDescribes(std::string_view kind, bool wreckCard) { return wreckCard || kind != "feature"; }

// OPT-UISCALE range (UI-SPEC L7)
inline float ClampUiScale(float pct) { return std::clamp(pct, 50.0f, 200.0f); }

inline float ChosenScale(const ScaleInputs& in) {
	const float pct = in.uiscale > 0 ? ClampUiScale(in.uiscale) : (in.vsy < 900 ? 125 : 100);
	return pct / 100.0f;
}

// hud.EffectiveScale(): the scale used, relative to vsy / 1080
inline float EffectiveScale(const ScaleRules& r, const ScaleInputs& in) {
	if (in.vsy <= 0 || in.vsx <= 0) return ChosenScale(in);
	float base = in.vsy / 1080.0f;
	if (in.layoutC) base = std::max(base, r.cFloor);
	float want = base * ChosenScale(in);
	if (in.displayScale > 0) want = std::max(want, r.dpiFloor * in.displayScale);
	float fit = in.vsx / r.minDpWidth;
	if (in.layoutC) fit = std::min(fit, in.vsy / NeedHeight(r.budget, in.ecoDp));
	return std::min(want, fit) / (in.vsy / 1080.0f);
}

// hud.ApplyScale(): the RmlUi context's dp_ratio
inline float DpRatio(const ScaleRules& r, const ScaleInputs& in) { return (in.vsy / 1080.0f) * EffectiveScale(r, in); }

} // namespace KT1::Core::HudHost

#endif
