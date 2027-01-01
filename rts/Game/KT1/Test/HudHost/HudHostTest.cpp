/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/HudHost/HudHostRules.h, engine-free. Cases as tools/test/cases/ui_scale_fit.lua and
// tools/ui/hudstyle/test_layout_default.py give them for the Lua.

#include <limits>

#include "../KT1Test.h"

#include "Game/KT1/Core/HudHost/HudHostRules.h"
#include "Game/KT1/Core/HudHost/HudLook.h"
#include "Game/KT1/Core/HudHost/PanelVisibility.h"
#include "Game/KT1/Core/HudHost/Status.h"

using namespace KT1::Core::HudHost;

KT1_CASE("HUDHOST-LOOK-ASK", "the look question: only a player's own start asks, and only until it was closed once") {
	KT1_CHECK(AskLook("1", false) && !AskLook("1", true) && !AskLook("", false) && !AskLook("0", false));
}

KT1_CASE("HUDHOST-WHEEL-ZERO", "ignore only explicit zero vertical scroll, preserving direction-only calls and trackpad steps") {
	KT1_CHECK(EmptyWheel(true, 0.0f));
	KT1_CHECK(EmptyWheel(true, -0.0f));
	KT1_CHECK(!EmptyWheel(false, 0.0f));
	for (const float step: {std::numeric_limits<float>::min(), 0.00001f, 0.125f, 1.0f, 3.0f}) {
		KT1_CHECK(!EmptyWheel(true, step));
		KT1_CHECK(!EmptyWheel(true, -step));
	}
}

KT1_CASE("HUDHOST-HOVER-WRECK", "ui-scan PAN-079: a wreck or prop is described only with the option on; units and contacts always") {
	KT1_CHECK(!HoverDescribes("feature", false) && HoverDescribes("feature", true));
	for (const bool on: {false, true}) KT1_CHECK(HoverDescribes("unit", on) && HoverDescribes("contact", on));
}

KT1_CASE("HUDHOST-LAYOUT-START", "a match always starts in C; a saved A or B is migrated, none or C is not") {
	std::string layout; int stamp = 0;
	LayoutStart s = StartLayout(std::nullopt, layout, stamp);
	KT1_CHECK(s.layout == "c" && !s.migrated && layout == "c" && stamp == 2);
	s = StartLayout("", layout, stamp);
	KT1_CHECK(s.migrated);
	s = StartLayout(std::string_view("c\0old", 5), layout, stamp);
	KT1_CHECK(s.migrated);
	s = StartLayout("c", layout, stamp);
	KT1_CHECK(!s.migrated);
	s = StartLayout("a", layout, stamp);
	KT1_CHECK(s.migrated && layout == "c");
	KT1_CHECK(KnownLayout("c") && !KnownLayout("b"));
}

KT1_CASE("HUDHOST-LAYOUT-PRESET", "scale presets do not collide with the panel arrangement") {
	KT1_CHECK(std::string(OptionKey("layout")) == "layoutPreset" && std::string(OptionKey("uiscale")) == "uiscale");
	const auto small = LayoutPreset("compact"), large = LayoutPreset("large"), normal = LayoutPreset("classic");
	KT1_CHECK(small && small->ui == 75 && small->icon == 1.0f);
	KT1_CHECK(large && large->ui == 150 && large->icon == 1.2f);
	KT1_CHECK(normal && normal->ui == 100 && normal->icon == 1.0f);
	KT1_CHECK(!LayoutPreset("c") && !LayoutPreset("a"));
}

KT1_CASE("HUDHOST-LAYOUT-KEYS", "UI7: the layout keys step through every preset and wrap, both ways") {
	KT1_CHECK(NextPreset("classic", 1) == "compact" && NextPreset("compact", 1) == "large" && NextPreset("large", 1) == "classic");
	KT1_CHECK(NextPreset("classic", -1) == "large" && NextPreset("large", -1) == "compact" && NextPreset("compact", -1) == "classic");
	KT1_CHECK(NextPreset("", 1) == "compact" && LayoutPreset(NextPreset("", -1)));   // none chosen: from the classic one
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

KT1_CASE("HUDHOST-CHOSEN-SCALE", "no saved scale: 125 % below 900 px high, else 100 %; the option range 50 to 200") {
	ScaleInputs in; in.vsy = 1080;
	KT1_CHECK_EQ(ChosenScale(in), 1.0f);
	in.vsy = 768;
	KT1_CHECK_EQ(ChosenScale(in), 1.25f);
	in.uiscale = 150;
	KT1_CHECK_EQ(ChosenScale(in), 1.5f);
	in.uiscale = 300;
	KT1_CHECK_EQ(ChosenScale(in), 2.0f);
	in.vsy = 0;
	KT1_CHECK_EQ(EffectiveScale(ScaleRules{}, in), 2.0f);
	KT1_CHECK(ClampUiScale(20) == 50 && ClampUiScale(300) == 200 && ClampUiScale(110) == 110);
}

KT1_CASE("HUDHOST-DP-RATIO", "dp ratio at 1080p 100 %, 150 % held by the height budget, the 720p floor and the DPI floor") {
	const ScaleRules r;
	ScaleInputs in; in.ecoDp = 327;
	KT1_CHECK_EQ(DpRatio(r, in), 1.0f);
	in.uiscale = 150;
	KT1_CHECK_EQ(DpRatio(r, in), 1080.0f / 803.0f);              // held: 1.345 not 1.5
	ScaleInputs s; s.vsx = 1280; s.vsy = 720; s.ecoDp = -1;
	KT1_CHECK_EQ(DpRatio(r, s), 0.75f * 1.25f > 1.0f ? 1.0f : 0.9375f);   // 720p: floor 0.75 x 125 %, fit 1280/1280 = 1
	ScaleInputs w; w.vsx = 1920; w.vsy = 1080; w.displayScale = 1.5f; w.ecoDp = 100;
	KT1_CHECK_EQ(DpRatio(r, w), 1.125f);                         // 0.75 x 1.5 > 1.0
}

KT1_CASE("HUDHOST-FRACTIONAL-SCALE", "a saved fractional scale is preserved through the context dp ratio") {
	constexpr float pct = 112.75f;
	ScaleInputs in;
	in.uiscale = ClampUiScale(pct);
	KT1_CHECK_EQ(in.uiscale, pct);
	KT1_CHECK_EQ(ChosenScale(in), pct / 100.0f);
	KT1_CHECK_EQ(DpRatio(ScaleRules{}, in), pct / 100.0f);
}

KT1_CASE("HUDHOST-STATUS", "status reports the engine's modes in HUD order") {
	using KT1::Core::HudHost::Status;
	const auto parts = Status(false, 17, "move & patrol", "free", true);
	KT1_CHECK_EQ(parts.order, std::string("Order: Move & patrol · right click cancels"));
	KT1_CHECK_EQ(parts.Line(), std::string("Order: Move & patrol · right click cancels   Free camera   Build keys: press again for the next item"));
	KT1_CHECK_EQ(Status(false, -4, "", "ov", false).order, std::string("Order · right click cancels"));   // plan item 14: never a raw command id
	KT1_CHECK_EQ(Status(false, -4, "T1 power generator", "ov", false).order, std::string("Order: T1 power generator · right click cancels"));   // L20230
	KT1_CHECK_EQ(Status(false, 0, "", "rot", false).Line(), std::string("Free camera"));
	KT1_CHECK_EQ(Status(false, 0, "", "fps", false).Line(), std::string("Free camera"));
	KT1_CHECK(Status(false, 0, "ignored", "kardashev", false).Line().empty());
	KT1_CHECK(Status(true, 17, "move", "free", true).Line().empty());
	KT1_CHECK_EQ(Status(false, 0, "", "kardashev", false, false, true).Line(), std::string("Observing"));
	KT1_CHECK_EQ(Status(false, 0, "", "free", false, true, true).Line(), std::string("Replay   Free camera"));
	KT1_CHECK_EQ(Status(false, 0, "", "kardashev", false, true, false).Line(), std::string("Replay"));
	KT1_CHECK(Status(true, 0, "", "free", false, true, true).Line().empty());
}

KT1_CASE("HUDHOST-VISIBILITY-WISHES", "hidden updates retain panel wishes, including those with no current element") {
	PanelVisibility state;
	KT1_CHECK(!state.Visible("absent"));
	KT1_CHECK(!state.SetWanted("absent", true));
	std::map<std::string, bool> classes;
	auto setClass = [&](const std::string& id, const char*, bool value) { classes[id] = value; };

	state.SetHidden(true, std::nullopt, setClass);
	KT1_CHECK(classes.at("absent") && !state.Visible("absent"));
	KT1_CHECK(state.SetWanted("tracking", true) && !state.Visible("tracking"));
	KT1_CHECK(state.SetWanted("absent", false));
	KT1_CHECK_EQ(state.Wants().size(), size_t(2));
	state.SetHidden(false, std::nullopt, setClass);
	KT1_CHECK(classes.at("absent") && !classes.at("tracking") && state.Visible("tracking"));
}

KT1_CASE("HUDHOST-RESTORE-MAP", "18-034/044: F11 hides strategic icons and restores a closed map as closed") {
	PanelVisibility state;
	std::map<std::string, bool> classes;
	auto apply = [&](const std::string& id, const char*, bool value) { classes[id] = value; };
	state.SetHidden(true, true, apply, false);
	KT1_CHECK(classes.at("minimap") && HideIconsWithHud(true, false));
	state.SetHidden(false, false, apply, true);
	KT1_CHECK(classes.at("minimap") && !classes.at("eco"));
	state.SetHidden(false, false, apply, false);
	KT1_CHECK(!classes.at("minimap") && !HideIconsWithHud(false, false) && HideIconsWithHud(false, true));
}

KT1_CASE("HUDHOST-VISIBILITY-HIDE-ALL", "the root class is distinct and frame panels override wishes last") {
	PanelVisibility state;
	state.SetWanted("minimap", false);
	state.SetWanted("eco", false);
	std::map<std::string, bool> classes;
	auto setClass = [&](const std::string& id, const char* name, bool value) { classes[id + "/" + name] = value; };

	state.SetHidden(true, true, setClass);
	KT1_CHECK(classes.at("hud/hide-all") && classes.at("eco/hidden") && classes.at("minimap/hidden"));
	state.SetHidden(false, std::nullopt, setClass);
	KT1_CHECK(classes.at("hud/hide-all") && !classes.at("eco/hidden") && !classes.at("minimap/hidden"));
	KT1_CHECK(!state.Visible("eco") && !state.Visible("minimap"));
	state.SetHidden(false, false, setClass);
	KT1_CHECK(!classes.at("hud/hide-all"));
}
