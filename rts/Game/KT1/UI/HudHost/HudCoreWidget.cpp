/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The HUD core's stand-in widget in LuaUI's widget handler (HudStore.h).

#include "HudCoreState.h"
#include "HudDocument.h"
#include "HudProfile.h"
#include "HudStatusPanel.h"

#include "Game/KT1/Draw/StrategicIcons/IconSet.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/UI/Front/FrontLua.h"
#include "Rendering/GlobalRendering.h"
#include "System/Log/ILog.h"

#include <algorithm>
#include <cmath>

namespace KT1::HudCore {
namespace {

namespace H = Core::HudHost;
using HudKit::Panel;

constexpr float ICON_SWITCH = 1036.0f;   // REQ (Reference team for CAM-003 v3, 2026-11-13): elmos, camera to focus, without the icon lexicon
constexpr float ICON_EVERY = 1.0f;       // DESIGN: seconds between two looks at the level-of-detail option
constexpr float ECO_EVERY = 0.5f;        // DESIGN: seconds between two looks at the economy panel's height
constexpr float ECO_STEP = 2.0f;         // DESIGN: dp; a smaller change of the height changes no scale
constexpr float STATUS_EVERY = 0.1f;     // DESIGN: seconds
constexpr const char* LAYOUT = H::DEFAULT_LAYOUT;

// WG.iconSwitch, for the engine's icon fade and the icon lexicon (RND-006 v3 R6a): one switch zoom, no fade band, because with
// the fade start above its vanish the engine draws icons over the models (owner report 2026-10-24)
void IconSwitch(lua_State* L, bool force) {
	float at = Icons::SwitchDistance();
	if (at < 0.0f) at = ICON_SWITCH;
	if (!force && state->iconSwitch == at) return;
	state->iconSwitch = at;
	Ref(L, state->wg);
	lua_pushnumber(L, at);
	lua_setfield(L, -2, "iconSwitch");
	lua_pop(L, 1);
	const auto text = HudKit::Number(at, "%.14g");
	Panel::RunCommand("iconfadestart " + text);
	Panel::RunCommand("iconfadevanish " + text);
}

// ---- actions ----

int LHideUi(lua_State* L) {
	SetHideAll(L, !Flag(L, "hideAll"));
	return 0;
}
int LMinimapKey(lua_State* L) {          // KEY-MINIMAP
	if (Flag(L, "hidden")) return 0;
	PushWg(L, {"hudMinimapWindow", "Toggle"});
	if (lua_isfunction(L, -1)) {         // one state, with its cue
		lua_call(L, 0, 0);
		return 0;
	}
	const bool closed = !ProfileFlag(L, "minimapHidden");
	SetProfile(L, "minimapHidden", closed);
	SaveProfile(L);
	HudKit::Class("minimap", "hidden", closed);
	Panel::RunCommand(closed ? "minimap minimize 1" : "minimap minimize 0");
	return 0;
}

// UI7: the next or the previous layout, as the options row "layout" sets it (HudOptions Apply); not while the interface is hidden
int StepLayout(lua_State* L, int step) {
	if (Flag(L, "hidden")) return 0;
	const auto now = ProfileValue(L, H::PRESET_KEY);
	const auto* name = std::get_if<std::string>(&now);
	const std::string next(H::NextPreset(name == nullptr ? std::string_view() : std::string_view(*name), step));
	const auto scales = H::LayoutPreset(next);
	if (!scales) return 0;
	SetProfile(L, H::PRESET_KEY, next);
	SetProfile(L, "uiscale", H::ClampUiScale(scales->ui));
	SetProfile(L, "iconscale", scales->icon);
	Panel::RunCommand("iconscaleui " + HudKit::Number(scales->icon, "%.2f"));
	SaveProfile(L);
	ApplyScale(L);
	Emit(L, "options", 0);
	LOG("[HUD] layout preset %s", next.c_str());
	return 0;
}
int LNextLayout(lua_State* L) { return StepLayout(L, 1); }
int LPreviousLayout(lua_State* L) { return StepLayout(L, -1); }

// ---- the start ----

int Remove(lua_State* L) {
	lua_getglobal(L, "widgetHandler");
	lua_getfield(L, -1, "RemoveWidget");
	lua_insert(L, -2);                   // DESIGN: the function under its self
	lua_pushvalue(L, 1);
	lua_call(L, 2, 0);                   // DESIGN: the handler and the widget
	return 0;
}
// RmlUi.<method>("hud"), its result on the stack when there is one
bool Rml(lua_State* L, const char* method) {
	lua_getglobal(L, "RmlUi");
	lua_getfield(L, -1, method);
	lua_pushliteral(L, "hud");
	lua_call(L, 1, 1);
	lua_remove(L, -2);                   // DESIGN: RmlUi
	if (lua_toboolean(L, -1)) return true;
	lua_pop(L, 1);
	return false;
}
void Register(lua_State* L, const char* action, lua_CFunction fn) {
	PushWg(L, {"actions", "Register"});
	if (!lua_isfunction(L, -1)) {
		lua_pop(L, 1);
		return;
	}
	lua_pushstring(L, action);
	lua_pushcfunction(L, fn);
	lua_call(L, 2, 0);                   // DESIGN: the action and its function
}
void LoadProfile(lua_State* L) {
	const auto stored = HudProfile::Load();
	state->keep = stored.profile.keep;
	if (!stored.message.empty()) LOG("[HUD] %s", stored.message.c_str());
	Ref(L, state->hud);
	Front::PushLua(L, stored.profile.data);
	lua_setfield(L, -2, "profile");
	lua_pop(L, 1);
	if (const auto look = HudMatch::ModOption(H::TEST_OPTION); !look.empty() && stored.profile.data.At(H::LOOK_KEY).IsNil()) SetProfile(L, H::LOOK_KEY, look);
}
void StartLayout(lua_State* L) {         // one in-match layout (owner 2026-11-08)
	const auto saved = ProfileValue(L, "layout");
	const bool some = !std::holds_alternative<std::monostate>(saved);
	const auto* text = std::get_if<std::string>(&saved);
	const std::string name = text == nullptr ? std::string() : *text;   // Lua compares every non-string unequal to the name
	std::string layout;
	int stamp = 0;
	const auto start = H::StartLayout(some ? std::optional<std::string_view>(name) : std::nullopt, layout, stamp);
	if (H::LayoutPreset(name)) SetProfile(L, H::PRESET_KEY, name);   // migrate before writing layout C
	else if (start.migrated) LOG("[HUD] layout C: a saved layout A or B is now C (one in-match HUD)");
	SetProfile(L, "layoutC", static_cast<float>(stamp));
	SetProfile(L, "layout", layout);
	Ref(L, state->hud);
	lua_pushstring(L, LAYOUT);
	lua_setfield(L, -2, "layout");
	lua_pop(L, 1);
	HudKit::Class("hud", "layout-c", !Bulkhead());
	SaveProfile(L);
	ApplyScale(L);
	lua_pushstring(L, LAYOUT);
	Emit(L, "layout", 1);
}
int LInitialize(lua_State* L) {
	lua_settop(L, 1);
	lua_getglobal(L, "RmlUi");
	if (!lua_toboolean(L, -1)) {
		LOG_L(L_ERROR, "[HUD] RmlUi is not available; HUD disabled");
		return Remove(L);
	}
	LoadProfile(L);
	Ref(L, state->hud);
	const int hud = lua_gettop(L);
	if (Rml(L, "GetContext") || Rml(L, "CreateContext")) lua_setfield(L, hud, "ctx");
	const auto saved = ProfileValue(L, H::LOOK_KEY);
	const auto* word = std::get_if<std::string>(&saved);
	const auto wanted = H::LookOf(word == nullptr ? std::string_view() : std::string_view(*word));
	state->rules = H::RulesOf(wanted);
	ApplyScale(L);                       // before the document, so that it is laid out once
	if (!OpenHudDocument(L, 1, wanted)) {
		LOG_L(L_ERROR, "[HUD] could not load %s", H::DocumentPath(H::Look::Glass));
		return Remove(L);
	}
	if (HudLook() != wanted) {
		LOG_L(L_ERROR, "[HUD] could not load %s: the glass look instead", H::DocumentPath(wanted));
		state->rules = H::RulesOf(HudLook());
		ApplyScale(L);
	}
	lua_getfield(L, hud, "ctx");
	lua_getfield(L, -1, "GetDocument");
	lua_insert(L, -2);                   // DESIGN: the method under the context
	lua_pushliteral(L, "hud");
	lua_call(L, 2, 1);                   // DESIGN: the context and the name
	lua_setfield(L, hud, "doc");
	for (const char* c: {"tooltip 0", "resbar 0", "info 0"}) Panel::RunCommand(c);   // engine HUD parts the HUD replaces
	// strategic icons (UI-SPEC 6.7): constant screen size (INT-70), OPT-ICONSCALE steps (INT-73), hidden with the UI (L5)
	IconSwitch(L, true);
	Panel::RunCommand("iconsasui 1");
	Panel::RunCommand("iconshidewithui 1");
	const auto scale = ProfileValue(L, "iconscale");
	const auto* number = std::get_if<float>(&scale);
	Panel::RunCommand("iconscaleui " + HudKit::Number(number == nullptr ? 1.0f : *number, "%.2f"));   // OPT-ICONSCALE default 1.0, PLACEHOLDER
	StartLayout(L);
	Register(L, "hideui", LHideUi);
	Register(L, "minimap", LMinimapKey);
	Register(L, "layout_next", LNextLayout);
	Register(L, "layout_prev", LPreviousLayout);
	LOG("[HUD] core ready: %s, layout %s, scale %d%%", H::DocumentPath(HudLook()), LAYOUT, static_cast<int>(H::ChosenScale(ScaleInputs(L)) * 100.0f));   // DESIGN: percent
	return 0;
}
int LShutdown(lua_State* L) {
	Ref(L, state->hud);
	lua_pushnil(L);
	lua_setfield(L, -2, "doc");
	CloseHudDocument();
	Ref(L, state->wg);
	for (const char* field: {"hud", "hudStatus"}) {
		lua_pushnil(L);
		lua_setfield(L, -2, field);
	}
	return 0;
}
int LViewResize(lua_State* L) {
	if (globalRendering->viewSizeY <= 0) return 0;
	state->displayRead = false;          // the window may have moved display or mode
	ApplyScale(L);
	return 0;
}

// ---- every update ----

// the economy panel's height: layout C's height budget
bool EcoChanged(lua_State* L) {
	if (Bulkhead()) return false;        // its panels do not share a column
	const float ratio = HudKit::DpRatio();
	auto* eco = HudKit::El("eco");
	if (eco == nullptr || ratio <= 0.0f || eco->GetOffsetHeight() <= 0.0f) return false;
	const float dp = eco->GetOffsetHeight() / ratio, before = Number(L, "ecoDp", -1.0f);
	if (before >= 0.0f && std::fabs(dp - before) <= ECO_STEP) return false;
	SetNumber(L, "ecoDp", dp);
	return true;
}
void SelectionEvent(lua_State* L) {      // INT-07: one event per real change, also for deaths (INT-08)
	const int top = lua_gettop(L);
	PushSelection(L);
	std::vector<int> now;
	for (int i = 1;; ++i) {
		lua_rawgeti(L, top + 1, i);
		if (!lua_isnumber(L, -1)) break;
		now.push_back(static_cast<int>(lua_tonumber(L, -1)));
		lua_pop(L, 1);
	}
	lua_settop(L, top + 1);
	if (now != state->selection) {
		state->selection = now;
		std::sort(now.begin(), now.end());
		if (now != state->sorted) {
			state->sorted = std::move(now);
			Emit(L, "selection", 1);
		}
	}
	lua_settop(L, top);
}
int LUpdate(lua_State* L) {              // the widget, dt
	const float dt = static_cast<float>(lua_tonumber(L, 2));   // DESIGN: dt
	state->iconAt += dt;
	if (state->iconAt >= ICON_EVERY) {
		state->iconAt = 0.0f;
		IconSwitch(L, false);
	}
	bool scale = false;
	state->ecoAt -= dt;
	if (state->ecoAt <= 0.0f) {
		state->ecoAt = ECO_EVERY;
		scale = EcoChanged(L);
	}
	if (scale) ApplyScale(L);
	const float settle = Number(L, "needMinimap", 0.0f);
	if (settle > 0.0f) {                 // the layout lands on the next RmlUi update
		SetNumber(L, "needMinimap", settle - 1.0f);
		if (settle - 1.0f <= 0.0f) UpdateMinimap(L);
	}
	SelectionEvent(L);
	state->statusAt -= dt;
	if (state->statusAt <= 0.0f) Status(L);
	return 0;
}

} // namespace

// the engine's minimap in its frame
void UpdateMinimap(lua_State* L, const std::array<int, 4>* pending) {
	auto* view = HudKit::El("minimap-view");
	if (view == nullptr || !state) return;
	if (Flag(L, "hidden") || ProfileFlag(L, "minimapHidden")) {   // GAP5-01: a closed minimap stays closed through a layout change
		Panel::RunCommand("minimap minimize 1");
		return;
	}
	Panel::RunCommand("minimap minimize 0");
	const auto measured = [&]() -> std::array<int, 4> {
		const auto whole = [](float v) { return static_cast<int>(std::floor(v)); };
		const float left = view->GetAbsoluteLeft(), top = view->GetAbsoluteTop();
		const float width = view->GetOffsetWidth(), height = view->GetOffsetHeight();
		if (!Bulkhead()) return {whole(left), whole(top), whole(width), whole(height)};
		return {whole(left), whole(top), static_cast<int>(std::ceil(left + width)) - whole(left),
			static_cast<int>(std::ceil(top + height)) - whole(top)};
	};
	const auto [x, y, w, h] = pending ? *pending : measured();
	constexpr int LEAST = 8;             // DESIGN: pixels
	if (w <= LEAST || h <= LEAST) return;
	Panel::RunCommand("minimap geometry " + std::to_string(x) + " " + std::to_string(y)
		+ " " + std::to_string(w) + " " + std::to_string(h));
}

// UI-519: the armed order, the free camera, the keyboard build mode
void Status(lua_State* L) {
	state->statusAt = STATUS_EVERY;
	if (HudKit::El("status") == nullptr) return;
	const bool hidden = Flag(L, "hidden");
	bool preview = false;
	if (!hidden) {
		PushWg(L, {"hudBuildKeys", "PreviewShown"});
		if (lua_isfunction(L, -1)) lua_call(L, 0, 1);
		preview = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
	}
	const auto line = UpdateHudStatus(hidden, preview);
	if (!line || (state->statusShown && *line == state->status)) return;
	state->statusShown = true;
	state->status = *line;
	ShowPart("status", !line->empty());
}

void PushWidget(lua_State* L) {
	constexpr int LAYER = -100;          // DESIGN: the widget's layer
	const int widget = PushTable(L, {{"Initialize", LInitialize}, {"Shutdown", LShutdown}, {"ViewResize", LViewResize}, {"Update", LUpdate}});
	lua_pushinteger(L, LAYER);
	lua_setfield(L, widget, "layer");
	for (const auto& [field, text]: {std::pair{"name", "HUD core"}, {"file", "engine/HudCore"}}) {
		lua_pushstring(L, text);
		lua_setfield(L, widget, field);
	}
	lua_pushboolean(L, false);
	lua_setfield(L, widget, "dev");
}

} // namespace KT1::HudCore
