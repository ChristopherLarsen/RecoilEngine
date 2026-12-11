/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// What the input panels need of LuaUI and the WG functions still-Lua code calls of them (the "lua" doors, UI/HudHost/Glue.h;
// code/LuaUI/lib/input_glue.lua before): the question's kept function, the alerts' places, the camera's option rows and the
// zoom's readers, saved state, the ring filters as one line.

#include "Game/KT1/Host/HudActions.h"
#include "Game/KT1/UI/HudHost/Glue.h"

#include <cstdio>

namespace KT1::HudGlue {
namespace {

int yes = LUA_NOREF;                               // of the question that is open

void Forget(lua_State* L) {
	luaL_unref(L, LUA_REGISTRYINDEX, yes);
	yes = LUA_NOREF;
}
int LAsk(lua_State* L) {                           // text, the function of a Yes
	lua_settop(L, 2);                              // DESIGN: argument places
	Forget(L);
	yes = luaL_ref(L, LUA_REGISTRYINDEX);
	Send(L, "InputDialog", "ask", 1);
	return 0;
}
int LRun(lua_State* L) {                           // Yes
	const bool run = lua_toboolean(L, 1) != 0;
	lua_rawgeti(L, LUA_REGISTRYINDEX, yes);
	Forget(L);
	if (run && lua_isfunction(L, -1)) lua_call(L, 0, 0);
	return 0;
}

template<int WHAT> int LCommandUnit(lua_State* L) {   // the older names of WG.commandUnit's functions
	static constexpr const char* NAMES[] = {"commandUnit.Select", "commandUnit.Selected", "commandUnit.Order"};
	return CallWg(L, NAMES[WHAT], lua_gettop(L), LUA_MULTRET) ? lua_gettop(L) : 0;
}

int LPlaces(lua_State* L) {                        // the live alerts' places, "x z x z ..."
	constexpr size_t PLACE = 64;                   // DESIGN: the text of one
	lua_settop(L, 0);
	std::string out;
	if (CallWg(L, "hudAlerts.Live", 0, 1) && lua_istable(L, 1)) {
		for (int i = 1; i <= static_cast<int>(lua_objlen(L, 1)); ++i) {
			lua_rawgeti(L, 1, i);
			if (!lua_istable(L, -1)) break;
			lua_getfield(L, -1, "x");
			lua_getfield(L, -2, "z");              // DESIGN: the alert under x
			if (lua_toboolean(L, -1) && lua_toboolean(L, -2)) {   // DESIGN: z, x
				char place[PLACE];
				std::snprintf(place, sizeof(place), "%.1f %.1f", lua_tonumber(L, -2), lua_tonumber(L, -1));   // DESIGN: x, z
				out += (out.empty() ? "" : " ") + std::string(place);
			}
			lua_settop(L, 1);
		}
	}
	Push(L, out);
	return 1;
}

// ---- saved state: one value of a panel ----
int SaveOne(lua_State* L, const char* panel, const char* event, const char* field) {
	lua_settop(L, 0);
	const int n = Send(L, panel, event, 0);
	const int at = lua_gettop(L) - n + 1;
	lua_newtable(L);
	if (n > 0) {
		lua_pushvalue(L, at);
		lua_setfield(L, -2, field);
	}
	return 1;
}
int LoadOne(lua_State* L, const char* panel, const char* event, const char* field) {
	lua_settop(L, 1);
	if (!lua_istable(L, 1)) return 0;
	lua_getfield(L, 1, field);
	if (lua_isnil(L, -1)) {
		lua_pop(L, 1);
		Push(L, "");
	}
	Send(L, panel, event, 1);
	return 0;
}
int LFormationSave(lua_State* L) { return SaveOne(L, "InputFormation", "pick", "pick"); }
int LFormationLoad(lua_State* L) { return LoadOne(L, "InputFormation", "setpick", "pick"); }
int LViewSave(lua_State* L) { return SaveOne(L, "InputView", "saved", "text"); }
int LViewLoad(lua_State* L) { return LoadOne(L, "InputView", "restore", "text"); }

// the filters that are on, "+section" that is combined, "-condition" that is off (Core/Input/Rings.h, Filters)
int LFilters(lua_State* L) {
	lua_settop(L, 0);
	std::string out;
	if (!CallWg(L, "hudRangeFilters.State", 0, 1) || !lua_istable(L, 1)) {
		Push(L, out);
		return 1;
	}
	for (const auto& [part, mark, when]: {std::tuple{"on", "", true}, {"combine", "+", true}, {"cond", "-", false}}) {
		lua_settop(L, 1);
		lua_getfield(L, 1, part);
		if (!lua_istable(L, 2)) continue;          // DESIGN: the part's place
		for (lua_pushnil(L); lua_next(L, 2) != 0; lua_pop(L, 1)) {   // DESIGN: the part's place
			const bool named = lua_type(L, -2) == LUA_TSTRING;       // DESIGN: the key under its value
			const bool on = lua_toboolean(L, -1) != 0;
			if (named && on == when && (on || lua_isboolean(L, -1))) out += std::string(" ") + mark + lua_tostring(L, -2);   // DESIGN: the key
		}
	}
	Push(L, " " + (out.empty() ? out : out.substr(1)) + " ");
	return 1;
}

// ---- the camera ----
struct CameraRow { const char* id; const char* label; std::vector<float> values; bool defaultOn = false; };   // without values: No and Yes
const std::vector<CameraRow>& CameraRows() {
	static const auto* rows = new std::vector<CameraRow>{                              // kept: statics of other files may still read it at exit
		{"cam_wheel", "Wheel zoom step", {0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f}},      // DESIGN: the choices, here and below
		{"cam_pan", "Pan speed", {0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f}},              // DESIGN
		{"cam_rotate", "Rotation speed", {0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 2.0f}},      // DESIGN
		{"cam_invertpan", "Invert middle-drag pan", {}},
		{"cam_edgepan", "Screen edge pans the view", {}, true},
		{"cam_arrowpan", "Arrow keys pan the view", {}, true},
		{"cam_pop", "Zoom pop distance", {0.6f, 0.8f, 1.0f, 1.5f, 2.0f, 3.0f}},        // DESIGN
		{"cam_free", "Free camera: keep turns and tilts (Ctrl+V)", {}},
		{"cam_lock", "Commander lock: selecting the commander follows it", {}},
		{"cam_northup", "Return to north up after a turn", {}},
		{"replay_select", "Replays: drag distance before a selection box", {0.5f, 1.0f, 2.0f, 3.0f, 4.0f, 6.0f}}};   // DESIGN
	return *rows;
}
void PushCameraRow(lua_State* L, const CameraRow& r) {
	constexpr float PERCENT = 100.0f;                // DESIGN: percent
	lua_newtable(L);
	SetText(L, "id", r.id);
	SetText(L, "tab", "Camera");
	SetText(L, "label", r.label);
	lua_newtable(L);
	if (r.values.empty()) {
		for (const bool v: {false, true}) {
			lua_pushboolean(L, v);
			lua_rawseti(L, -2, v ? 2 : 1);         // DESIGN: the list's places
		}
		lua_setfield(L, -2, "values");
		lua_pushboolean(L, r.defaultOn);
		return lua_setfield(L, -2, "default");
	}
	for (size_t i = 0; i < r.values.size(); ++i) {
		lua_pushnumber(L, r.values[i]);
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	lua_setfield(L, -2, "values");
	lua_pushnumber(L, 1.0f);
	lua_setfield(L, -2, "default");
	lua_newtable(L);
	for (size_t i = 0; i < r.values.size(); ++i) {
		Push(L, std::to_string(static_cast<int>(r.values[i] * PERCENT + 0.5f)) + " %");   // DESIGN: to the nearest
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
	lua_setfield(L, -2, "texts");
}
int LLimits(lua_State* L) {                        // { dMin, dMax }
	lua_settop(L, 0);
	lua_newtable(L);
	for (const auto& [field, path]: {std::pair{"dMin", "stratZoom.Near"}, {"dMax", "stratZoom.Far"}}) {
		if (CallWg(L, path, 0, 1)) lua_setfield(L, 1, field);
	}
	return 1;
}
int LLookKey(lua_State* L) {                       // the look key's code
	const auto spec = HudActions::KeyName("cam_look");
	lua_settop(L, 0);
	Push(L, spec.empty() ? "space" : spec.substr(spec.rfind('+') == std::string::npos ? 0 : spec.rfind('+') + 1));
	return CallSpring(L, "GetKeyCode", 1, 1), 1;
}

} // namespace

void Confirm(lua_State* L) {
	Own(L, "hudConfirm");
	for (const auto& [field, fn]: {std::pair<const char*, lua_CFunction>{"Ask", LAsk}, {"Run", LRun}}) {
		lua_pushcfunction(L, fn);
		lua_setfield(L, -2, field);
	}
}
void CommandUnit(lua_State* L) {
	for (const auto& [name, fn]: {std::pair<const char*, lua_CFunction>{"SelectCommandUnit", LCommandUnit<0>}, {"SelectedCommandUnit", LCommandUnit<1>},
		{"OrderCommandUnit", LCommandUnit<2>}}) {   // DESIGN: the functions' places
		lua_pushcfunction(L, fn);
		SetWg(L, name);
	}
}
void MinimapAlerts(lua_State* L) {
	NewTable(L, {{"Places", LPlaces}});
	SetWg(L, "minimapAlerts");
}
void Formation(lua_State* L) { SaveState(L, "hud_formation", LFormationSave, LFormationLoad); }
void View(lua_State* L) {
	NewTable(L, {{"Filters", LFilters}});
	SetWg(L, "inputView");
	SaveState(L, "hud_camera", LViewSave, LViewLoad);
}
void Camera(lua_State* L) {
	lua_newtable(L);
	lua_newtable(L);
	int row = 0;
	for (const auto& r: CameraRows()) {
		PushCameraRow(L, r);
		lua_rawseti(L, -2, ++row);
	}
	lua_setfield(L, -2, "schema");
	SetWg(L, "cameraOptions");
	const int zoom = NewTable(L, {{"Limits", LLimits}});
	lua_pushboolean(L, true);
	lua_setfield(L, zoom, "kardashev");
	SetWg(L, "stratZoom");
	NewTable(L, {{"Key", LLookKey}});
	SetWg(L, "camLook");
}

} // namespace KT1::HudGlue
