/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// WG.hud, WG.hudModal and WG.hudStatus (HudStore.h).

#include "HudStore.h"
#include "HudCoreState.h"
#include "HudDocument.h"
#include "HudProfile.h"

#include "Game/KT1/Core/HudHost/Dialogs.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/UI/Front/FrontLua.h"
#include "Lua/LuaHandle.h"
#include "Rendering/GlobalRendering.h"
#include "Rml/Backends/RmlUi_Backend.h"

#include <algorithm>

namespace KT1::HudCore {
namespace {

namespace H = Core::HudHost;

int LOn(lua_State* L) {                  // event, function
	lua_settop(L, 2);                    // DESIGN: the arguments
	Ref(L, state->hud);
	lua_getfield(L, -1, "listeners");
	lua_pushvalue(L, 1);
	lua_gettable(L, -2);
	if (!lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushvalue(L, 1);
		lua_pushvalue(L, -2);            // DESIGN: the new list
		lua_settable(L, -4);             // DESIGN: the listeners
	}
	const int next = static_cast<int>(lua_objlen(L, -1)) + 1;
	lua_pushvalue(L, 2);                 // DESIGN: the function
	lua_rawseti(L, -2, next);
	return 0;
}
int LEmit(lua_State* L) {                // event, arguments
	const std::string event = luaL_checkstring(L, 1);
	Emit(L, event.c_str(), lua_gettop(L) - 1);
	return 0;
}
int LEl(lua_State* L) {
	lua_settop(L, 1);
	Ref(L, state->hud);
	lua_getfield(L, -1, "doc");
	if (!lua_toboolean(L, -1)) return 1;
	lua_getfield(L, -1, "GetElementById");
	lua_insert(L, -2);                   // DESIGN: the method under the document
	lua_pushvalue(L, 1);
	lua_call(L, 2, 1);                   // DESIGN: the document and the id
	return 1;
}
int LRect(lua_State* L) {
	if (HudKit::Document() == nullptr || Flag(L, "hidden")) return 0;
	const auto rect = HudKit::PanelRect(luaL_checkstring(L, 1));
	if (!rect) return 0;
	for (const float v: {rect->x, rect->y, rect->width, rect->height}) lua_pushnumber(L, v);
	return 4;                            // DESIGN: results
}
// the rectangles the furthest camera view leaves clear, and their signature
void MapClear(lua_State* L) {
	constexpr float EVERY = 0.5f;        // PLACEHOLDER: seconds (panels move rarely: layout, scale, a fold)
	const float now = HudKit::Now();
	if (state->clear != LUA_NOREF && now - state->clearAt < EVERY) return;
	state->clearAt = now;
	const auto view = HudKit::ViewSize();
	const bool shown = HudKit::Document() != nullptr && !Flag(L, "hidden");
	const auto clear = H::CollectPanelClearance(
		[&](const char* id) -> std::optional<H::PanelRect> {
			const auto r = shown ? HudKit::PanelRect(id) : std::nullopt;
			if (!r) return std::nullopt;
			return H::PanelRect{r->x, r->y, r->width, r->height};
		},
		[](float value, char* buffer) { spring_lua_format(value, "%.0f", buffer); }, view.width, view.height, Bulkhead());
	lua_createtable(L, static_cast<int>(clear.count), 0);
	for (size_t i = 0; i < clear.count; ++i) {
		lua_newtable(L);
		for (size_t axis = 0; axis < clear.bounds[i].size(); ++axis) {
			lua_pushnumber(L, clear.bounds[i][axis]);
			lua_rawseti(L, -2, static_cast<int>(axis + 1));
		}
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	if (state->clear != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, state->clear);
	state->clear = luaL_ref(L, LUA_REGISTRYINDEX);
	state->clearSignature = clear.signature;
}
int LMapClear(lua_State* L) {
	MapClear(L);
	Ref(L, state->clear);
	lua_pushstring(L, state->clearSignature.c_str());
	return 2;                            // DESIGN: results
}
int LMapClearSig(lua_State* L) {
	MapClear(L);
	lua_pushstring(L, state->clearSignature.c_str());
	return 1;
}
int LText(lua_State* L) {                // id, markup
	const char* markup = lua_tostring(L, 2);   // DESIGN: argument places
	HudKit::Text(luaL_checkstring(L, 1), markup == nullptr ? "" : markup);
	return 0;
}
int LClass(lua_State* L) {               // an id or an element, the class, on
	enum Place { ELEMENT = 1, CLASS, ON };   // DESIGN: argument places
	lua_settop(L, ON);
	const bool on = lua_toboolean(L, ON) != 0;
	if (lua_type(L, ELEMENT) == LUA_TSTRING) HudKit::Class(lua_tostring(L, ELEMENT), luaL_checkstring(L, CLASS), on);
	else if (lua_toboolean(L, ELEMENT)) {
		lua_getfield(L, ELEMENT, "SetClass");
		lua_pushvalue(L, ELEMENT);
		lua_pushvalue(L, CLASS);
		lua_pushboolean(L, on);
		lua_call(L, ON, 0);
	}
	return 0;
}
int LEsc(lua_State* L) {
	lua_settop(L, 1);
	lua_getglobal(L, "tostring");
	lua_pushvalue(L, 1);
	lua_call(L, 1, 1);
	lua_pushstring(L, Core::HudKit::Esc(lua_tostring(L, -1)).c_str());
	return 1;
}
int LShow(lua_State* L) {                // id, on
	ShowPart(luaL_checkstring(L, 1), lua_toboolean(L, 2) != 0);   // DESIGN: argument places
	return 0;
}
int LVisible(lua_State* L) {
	lua_pushboolean(L, state->visibility.Visible(luaL_checkstring(L, 1)));
	return 1;
}
int LFuel(lua_State* L) {                // 0..1 and low, for an aircraft that has fuel (SPC-012)
	constexpr float LOW = 0.19f;         // DESIGN (2026-11-10): the measured low-fuel fraction where the unit sets none
	const int unit = luaL_checkint(L, 1);
	const auto* def = HudUnits::Of(L, unit);
	const auto cap = def == nullptr ? std::nullopt : def->Number("spc_fuel_capacity");
	if (!cap || *cap <= 0.0f) return 0;
	const float f = std::clamp(HudUnits::Rule(unit, "spc_fuel").value_or(*cap) / *cap, 0.0f, 1.0f);
	lua_pushnumber(L, f);
	lua_pushboolean(L, f < def->Number("spc_fuel_low_fraction").value_or(LOW));
	return 2;                            // DESIGN: results
}
int LGlide(lua_State* L) {               // a camera transition's time: none with reduced motion
	lua_settop(L, 1);
	if (ProfileFlag(L, "reducemotion")) lua_pushnumber(L, 0);
	return 1;
}
int LScale(lua_State* L) {
	lua_pushnumber(L, H::ChosenScale(ScaleInputs(L)));
	return 1;
}
int LEffectiveScale(lua_State* L) {
	lua_pushnumber(L, H::EffectiveScale(state->rules, ScaleInputs(L)));
	return 1;
}
int LNeedHeight(lua_State* L) {
	const float dp = lua_isnumber(L, 1) ? static_cast<float>(lua_tonumber(L, 1)) : ScaleInputs(L).ecoDp;
	lua_pushnumber(L, H::NeedHeight(state->rules.budget, dp));
	return 1;
}
int LDisplayScale(lua_State* L) {
	const float s = DisplayScale(L);
	if (s <= 0.0f) return 0;
	lua_pushnumber(L, s);
	return 1;
}
int LApplyScale(lua_State* L) {
	ApplyScale(L);
	return 0;
}
int LSaveProfile(lua_State* L) {
	SaveProfile(L);
	return 0;
}
int LSetScale(lua_State* L) {            // percent (UI-SPEC L7)
	SetProfile(L, "uiscale", H::ClampUiScale(static_cast<float>(luaL_checknumber(L, 1))));
	SaveProfile(L);
	ApplyScale(L);
	return 0;
}
int LLayout(lua_State* L) {
	Ref(L, state->hud);
	lua_getfield(L, -1, "layout");
	return 1;
}
// attended panels (tutorial): they stay at full opacity while a lesson points at them; none: they are let go
int LAttend(lua_State* L) {              // a list, or the ids themselves
	const int ids = lua_gettop(L);
	if (ids == 0) lua_pushnil(L);
	lua_checkstack(L, LUA_MINSTACK);
	Ref(L, state->hud);
	if (lua_istable(L, 1) && lua_objlen(L, 1) > 0) {
		lua_newtable(L);
		const int count = static_cast<int>(lua_objlen(L, 1));
		for (int i = 1; i <= count; ++i) {
			lua_rawgeti(L, 1, i);
			lua_pushboolean(L, true);
			lua_settable(L, -3);         // DESIGN: the set under the id and true
		}
	} else if (lua_isstring(L, 1)) {
		lua_newtable(L);
		for (int i = 1; i <= ids; ++i) {
			lua_pushvalue(L, i);
			lua_pushboolean(L, true);
			lua_settable(L, -3);         // DESIGN: the set under the id and true
		}
	} else lua_pushnil(L);
	lua_pushvalue(L, -1);
	lua_setfield(L, -3, "attended");     // DESIGN: hud
	Emit(L, "attend", 1);
	return 0;
}
int LAttended(lua_State* L) {
	lua_settop(L, 1);
	Ref(L, state->hud);
	lua_getfield(L, -1, "attended");
	bool yes = lua_istable(L, -1);
	if (yes && !lua_isnil(L, 1)) {
		lua_pushvalue(L, 1);
		lua_gettable(L, -2);
		yes = lua_toboolean(L, -1) != 0;
	}
	lua_pushboolean(L, yes);
	return 1;
}
int LNeedMinimap(lua_State* L) {         // the engine's minimap follows the panel when its layout has settled
	constexpr float SETTLE = 2.0f;       // DESIGN: frames
	// Coalesce drag motion into the pending geometry update. Release always schedules a final measurement.
	if (lua_toboolean(L, 1) && Number(L, "needMinimap", 0.0f) > 0.0f) return 0;
	SetNumber(L, "needMinimap", SETTLE);
	return 0;
}
int LSetHidden(lua_State* L) {
	SetHidden(L, lua_toboolean(L, 1) != 0, std::nullopt);
	return 0;
}
int LSetHideAll(lua_State* L) {
	SetHideAll(L, lua_toboolean(L, 1) != 0);
	return 0;
}
int LSelection(lua_State* L) {
	PushSelection(L);
	return 1;
}

// ---- dialogs: one at a time (UI-SPEC 6.13) over a backdrop that takes every click; Esc closes the top one (INT-90) ----

void CloseTop(lua_State* L) {
	if (state->modal.empty() || state->modalClose == LUA_NOREF) return;
	Ref(L, state->modalClose);
	lua_call(L, 0, 0);
}
int LModalOpen(lua_State* L) {           // the dialog, its close function
	const std::string id = luaL_checkstring(L, 1);
	lua_settop(L, 2);                    // DESIGN: the arguments
	if (Flag(L, "hideAll")) SetHideAll(L, false);   // a dialog needs the HUD back
	H::CloseWhole([old = state->modal] { return !old.empty() && state->modal == old; }, [L] { CloseTop(L); });
	state->modal = id;
	if (state->modalClose != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, state->modalClose);
	state->modalClose = luaL_ref(L, LUA_REGISTRYINDEX);
	// The next key can arrive before Update. Lower the in-game menu now,
	// including a request from the clock waiting for the next step.
	Emit(L, "modalopen", 0);
	HudKit::Class("backdrop", "hidden", false);
	HudKit::Class(id, "hidden", false);
	return 0;
}
int LModalClosed(lua_State* L) {
	const std::string id = luaL_checkstring(L, 1);
	if (state->modal == id) state->modal.clear();
	HudKit::Class(id, "hidden", true);
	if (state->modal.empty()) HudKit::Class("backdrop", "hidden", true);
	return 0;
}
int LModalTop(lua_State* L) {
	if (state->modal.empty()) return 0;
	lua_pushstring(L, state->modal.c_str());
	return 1;
}
int LModalCloseTop(lua_State* L) {
	CloseTop(L);
	return 0;
}
int LStatusText(lua_State* L) {
	lua_pushstring(L, state->status.c_str());
	return 1;
}
int LStatusRefresh(lua_State* L) {
	Status(L);
	return 0;
}

} // namespace

bool BlocksGameMenu(lua_State* L, bool fieldFocused) {
	if (fieldFocused || !state || !state->modal.empty()) return true;
	PushWg(L, {"textFocus"});
	const bool focused = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return focused;
}

void ApplyScale(lua_State* L) {
	constexpr float SETTLE = 2.0f;       // DESIGN: updates until a new layout is measured
	if (globalRendering->viewSizeY <= 0 || globalRendering->viewSizeX <= 0) return;
	if (auto* context = RmlGui::GetContext("hud")) context->SetDensityIndependentPixelRatio(H::DpRatio(state->rules, ScaleInputs(L)));
	SetNumber(L, "needMinimap", SETTLE);
}
void SaveProfile(lua_State* L) {
	if (state->keep) return;             // a newer or unreadable file is never overwritten
	Ref(L, state->hud);
	lua_getfield(L, -1, "profile");
	const auto data = Front::ReadLua(L, -1);
	lua_pop(L, 2);                       // DESIGN: the profile and hud
	if (data.IsTable()) HudProfile::Save(data);
}
void SetHidden(lua_State* L, bool on, std::optional<bool> hideAll) {
	SetFlag(L, "hidden", on);
	state->visibility.SetHidden(on, hideAll, [](const std::string& id, const char* name, bool set) {
		HudKit::Class(id, name, set);
	}, ProfileFlag(L, "minimapHidden"));
	UpdateMinimap(L);
	lua_pushboolean(L, on);
	Emit(L, "hidden", 1);
	Status(L);
}
// KEY-HIDEUI (owner 2026-10-29): every HUD part goes at once, nothing stays; a dialog that opens ends it
void SetHideAll(lua_State* L, bool on) {
	SetFlag(L, "hideAll", on);
	SetHidden(L, on, on);
}

int PushTable(lua_State* L, std::initializer_list<std::pair<const char*, lua_CFunction>> list) {
	lua_newtable(L);
	for (const auto& [name, fn]: list) {
		lua_pushcfunction(L, fn);
		lua_setfield(L, -2, name);
	}
	return lua_gettop(L);
}

int LCore(lua_State* L) {
	enum Place { WG = 1, SPRING };       // DESIGN: argument places
	lua_settop(L, SPRING);
	if (CLuaHandle::GetHandleSynced(L) || !lua_istable(L, WG) || HudMatch::ModOption("hud_off") == "1") return 0;
	state = std::make_unique<State>();
	lua_pushvalue(L, WG);
	state->wg = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_pushvalue(L, SPRING);
	state->spring = luaL_ref(L, LUA_REGISTRYINDEX);
	const int hud = PushTable(L, {{"on", LOn}, {"emit", LEmit}, {"el", LEl}, {"Rect", LRect}, {"MapClear", LMapClear}, {"MapClearSig", LMapClearSig},
		{"text", LText}, {"class", LClass}, {"esc", LEsc}, {"show", LShow}, {"visible", LVisible}, {"Fuel", LFuel}, {"Glide", LGlide}, {"Scale", LScale},
		{"EffectiveScale", LEffectiveScale}, {"NeedHeightC", LNeedHeight}, {"DisplayScale", LDisplayScale}, {"ApplyScale", LApplyScale},
		{"SaveProfile", LSaveProfile}, {"SetScale", LSetScale}, {"Layout", LLayout}, {"Attend", LAttend}, {"Attended", LAttended},
		{"NeedMinimap", LNeedMinimap}, {"SetHidden", LSetHidden}, {"SetHideAll", LSetHideAll}, {"Selection", LSelection}});
	for (const char* field: {"listeners", "profile"}) {
		lua_newtable(L);
		lua_setfield(L, hud, field);
	}
	lua_pushboolean(L, false);
	lua_setfield(L, hud, "hidden");
	lua_pushvalue(L, hud);
	state->hud = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_setfield(L, WG, "hud");
	PushTable(L, {{"Open", LModalOpen}, {"Closed", LModalClosed}, {"Top", LModalTop}, {"CloseTop", LModalCloseTop}});
	lua_setfield(L, WG, "hudModal");
	PushTable(L, {{"Text", LStatusText}, {"Refresh", LStatusRefresh}});
	lua_setfield(L, WG, "hudStatus");
	PushWidget(L);
	return 1;
}

} // namespace KT1::HudCore
