/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The HUD's side of the strategic icons (docs/engine/rules/iconlexicon.md): the stand-in widget that hands the HUD's icon options
// to the icon set, takes the clicks on icons, is WG.iconLex, WG.iconMinimap and WG.vision, and paints the minimap layers (models,
// fog, units) at its layer, so the gadgets' and the lower widgets' minimap drawing stays under them.
// Mod option icon_lex=0 (no icons from the lexicon, the engine's own icons show) holds the icons paused.

#include "IconsWidget.h"
#include "Game/KT1/UI/HudSelect/SameInView.h"
#include "HudCoreState.h"

#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Core/HudMarks/MapLayers.h"
#include "Game/KT1/Core/IconLexicon/IconState.h"
#include "Game/KT1/Draw/FarView/KT1FarView.h"
#include "Game/KT1/Draw/MinimapUnits/MinimapLayer.h"
#include "Game/KT1/Draw/StrategicIcons/IconSet.h"
#include "Game/KT1/Host/HudMatchReads.h"
#include "Game/KT1/Host/InputReads.h"
#include "Game/KT1/KT1Registry.h"
#include "Lua/LuaHandle.h"
#include "Rendering/GlobalRendering.h"
#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"
#include "System/Platform/Misc.h"

#include <algorithm>
#include <cmath>

namespace KT1::IconsWidget {
namespace {

using HudCore::Ref;
namespace IL = Core::IconLexicon;

constexpr int DRAG_PX = 4;                // DESIGN: movement below this is a click
constexpr int DOUBLE_PX = 6;              // DESIGN: the second click within this many pixels of the first
constexpr int COLOURS = 3;                // DESIGN: red, green, blue
constexpr int SELF = 1;                   // DESIGN: a call-in's first argument, the widget
constexpr const char* ALL_ICONS = "KT1AllIcons";   // read by LuaRules/kt1/icon_view.lua and the rule FxDecals; this run only

struct Press { int x, y, unit; };         // unit -1: the engine's pick outside its box
struct LastClick { float t; int x, y, def; };
struct State {
	int wg = LUA_NOREF, spring = LUA_NOREF, kt1 = LUA_NOREF;
	std::optional<Press> press;
	std::optional<LastClick> click;
	bool provides = false, hosts = false, fog = false, models = false, vision = false, paused = false, off = false;
};
std::unique_ptr<State> state;

// the table (or nil) of WG.<a>[.<b>]
void PushWg(lua_State* L, const char* a, const char* b = nullptr) {
	Ref(L, state->wg);
	lua_getfield(L, -1, a);
	lua_remove(L, -2);                    // DESIGN: WG
	if (b == nullptr) return;
	if (lua_istable(L, -1)) lua_getfield(L, -1, b);
	else lua_pushnil(L);
	lua_remove(L, -2);                    // DESIGN: the owner
}
bool Running(const char* rule) {
	const Rule* r = Registry::Get().Find(rule);
	return r != nullptr && r->Enabled();
}
bool Mode(const char* rule, Rule::Mode mode) {
	const Rule* r = Registry::Get().Find(rule);
	return r != nullptr && r->SwitchMode() == mode;
}
// Spring.KT1.<rule>.<call>(flag)
void Tell(lua_State* L, const char* rule, const char* call, std::optional<bool> flag) {
	const int top = lua_gettop(L);
	Ref(L, state->kt1);
	lua_getfield(L, -1, rule);
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, call);
		if (flag) lua_pushboolean(L, *flag);
		lua_call(L, flag ? 1 : 0, 0);
	}
	lua_settop(L, top);
}

// ---- the options ----

struct Hud {                              // hud and hud.profile on the stack while it lives
	lua_State* L;
	int top, hud;
	explicit Hud(lua_State* l): L(l), top(lua_gettop(l)), hud(top + 1) {
		PushWg(L, "hud");
		PushWg(L, "hud", "profile");
	}
	~Hud() { lua_settop(L, top); }
	bool Flag(const char* key, bool profile = true, bool def = false) const {
		const int at = profile ? hud + 1 : hud;
		if (!lua_istable(L, at)) return def;
		lua_getfield(L, at, key);
		const bool v = lua_isnil(L, -1) ? def : lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		return v;
	}
	HudKit::Value Get(const char* key) const {
		HudKit::Value out;
		if (!lua_istable(L, hud + 1)) return out;
		lua_getfield(L, hud + 1, key);
		if (lua_type(L, -1) == LUA_TNUMBER) out = static_cast<float>(lua_tonumber(L, -1));
		else if (lua_type(L, -1) == LUA_TSTRING) out = std::string(lua_tostring(L, -1));
		lua_pop(L, 1);
		return out;
	}
};

// a colour-vision palette's status colour when one is chosen (hud_access)
bool StatusColour(lua_State* L, const char* kind, float (&out)[COLOURS]) {
	const int top = lua_gettop(L);
	PushWg(L, "hudAccess", "Status");
	bool some = false;
	if (lua_isfunction(L, -1)) {
		lua_pushstring(L, kind);
		lua_call(L, 1, 1);
		some = lua_istable(L, -1);
		for (int i = 0; some && i < COLOURS; ++i) {
			lua_rawgeti(L, -1, i + 1);
			out[i] = static_cast<float>(lua_tonumber(L, -1));
			lua_pop(L, 1);
		}
	}
	lua_settop(L, top);
	return some;
}
void SendOptions(lua_State* L) {          // the engine remakes its set only for a value that differs
	IL::HudOptions o = Icons::Options();
	{
		const Hud hud(L);
		const auto relation = hud.Get("iconRelation");
		const auto* name = std::get_if<std::string>(&relation);
		if (name == nullptr || *name == "off") o.relation = IL::RelationMode::Off;
		else if (*name == "minimap") o.relation = IL::RelationMode::Minimap;
		else if (*name == "everywhere") o.relation = IL::RelationMode::Everywhere;
		const auto scale = hud.Get("iconscale"), ui = hud.Get("uiscale");
		const auto* s = std::get_if<float>(&scale);
		o.iconScale = s == nullptr ? 1.0f : *s;
		const auto* u = std::get_if<float>(&ui);
		Core::HudHost::ScaleInputs in;
		in.vsy = static_cast<float>(globalRendering->viewSizeY);
		if (u != nullptr) in.uiscale = *u;
		o.uiScale = lua_istable(L, hud.hud) ? Core::HudHost::ChosenScale(in) : 1.0f;
		o.hidden = hud.Flag("hidden", false);
		o.iconsHideWithUi = Core::HudHost::HideIconsWithHud(hud.Flag("hideAll", false), hud.Flag("iconsHideWithUI"));
		o.minimapHidden = hud.Flag("minimapHidden");
		o.bars = hud.Flag("bars", true, true);
		o.enemyBars = hud.Flag("enemybars");
		o.iconsOff = hud.Flag("iconsOff");
		o.alwaysIcons = hud.Flag("alwaysIcons");
	}
	o.paletteChosen = StatusColour(L, "healthy", o.healthy);
	if (o.paletteChosen) {
		StatusColour(L, "damaged", o.damaged);
		StatusColour(L, "critical", o.critical);
	}
	Icons::SetOptions(o);
}

// the ground marks hear when every unit is drawn as an icon; a painter that failed draws no icon, so the marks stay
// (owner GAME-DESIGN.md 2026-11-29: a unit drawn as a strategic icon draws none of its ground marks)
void TellIcons(bool on) {
	if (configHandler->GetIntSafe(ALL_ICONS, -1) != (on ? 1 : 0)) configHandler->Set(ALL_ICONS, on ? 1 : 0, true);
}
void TellIconsNow(lua_State* L) {
	const Hud hud(L);
	const bool gone = state->paused || (hud.Flag("hidden", false) && Core::HudHost::HideIconsWithHud(hud.Flag("hideAll", false), hud.Flag("iconsHideWithUI"))) || !Running("Icons");
	TellIcons(!gone && Icons::Failure() == nullptr && (Icons::PastSwitch() || FarView::IsFar()));
}

// ---- the clicks ----

bool Mine(int unit) { return HudUnits::TeamOf(unit) == gu->myTeam; }
// MO11: with the key held a queued order's marker goes before the icon under it, such as a ferry route's own beacon
// (PARITY:faf-re UiRuntimeTypes.cpp:21189-21196: a command node under the cursor makes the left button drag it, before any unit)
bool MarkerGrabbed(lua_State* L, int x, int y) {
	const int top = lua_gettop(L);
	PushWg(L, "hudQueueEdit", "Grabs");
	bool grabbed = false;
	if (lua_isfunction(L, -1)) {
		lua_pushinteger(L, x);
		lua_pushinteger(L, y);
		lua_call(L, 2, 1);                // DESIGN: x and y; one answer
		grabbed = lua_toboolean(L, -1) != 0;
	}
	lua_settop(L, top);
	return grabbed;
}
bool OnPress(lua_State* L, int x, int y, int button) {
	if (!state->provides || state->paused || button != 1) return false;
	if (Input::AboveMinimap(static_cast<float>(x), static_cast<float>(y))) return false;   // 18-050: the map owns the whole gesture
	const auto rects = Icons::Rects();
	if (rects.empty() || HudUnits::ActiveId().value_or(0) != 0) return false;
	const int unit = Icons::HitAt(x, y);
	if (unit < 0) {                       // an icon unit the engine would pick outside its box is taken too (owner item 4, UI-424 v2)
		const auto picked = HudUnits::UnitAt(x + globalRendering->viewPosX, globalRendering->viewSizeY - 1 - y - globalRendering->viewPosY);
		if (!picked || std::none_of(rects.begin(), rects.end(), [&](const auto& r) { return r.unit == *picked; })) return false;
	}
	if (MarkerGrabbed(L, x, y)) return false;
	state->press = Press{x, y, unit};
	return true;
}
void Drag(lua_State* L, const Press& p, int x, int y, bool shift) {   // the player's units whose box centre lies in the rectangle
	const auto [x0, x1] = std::minmax({x, p.x});
	const auto [y0, y1] = std::minmax({y, p.y});
	std::vector<int> pick;
	for (const auto& r: Icons::Rects())
		if (r.x >= static_cast<float>(x0) && r.x <= static_cast<float>(x1) && r.y >= static_cast<float>(y0) && r.y <= static_cast<float>(y1) && Mine(r.unit)) pick.push_back(r.unit);
	HudUnits::Select(L, pick, shift);
}
std::vector<int> Selection(lua_State* L) {   // Spring.GetSelectedUnits, as the widgets have it
	std::vector<int> out;
	const int top = lua_gettop(L);
	Ref(L, state->spring);
	lua_getfield(L, -1, "GetSelectedUnits");
	lua_call(L, 0, 1);
	for (int i = 1; lua_istable(L, -1); ++i) {
		lua_rawgeti(L, -1, i);
		if (!lua_isnumber(L, -1)) break;
		out.push_back(static_cast<int>(lua_tonumber(L, -1)));
		lua_pop(L, 1);
	}
	lua_settop(L, top);
	return out;
}
// a click on a box selects its unit (Shift adds or removes); a double click expands to the same on-screen units as a model click
void Click(lua_State* L, const Press& p, int x, int y, bool shift) {
	const float now = HudKit::Now(), gap = Platform::DoubleClickSeconds();
	const int def = HudUnits::Seen(p.unit).def;
	auto& last = state->click;
	if (last && IL::IsDoubleClick(now - last->t, static_cast<float>(x - last->x), static_cast<float>(y - last->y), def != 0 && last->def == def, gap, DOUBLE_PX)) {
		last.reset();
		if (!Mine(p.unit)) return;
		auto same = HudUnits::SameInView(L, gu->myTeam, p.unit);
		if (shift) std::erase(same, p.unit);   // the first click already toggled this unit
		HudUnits::Select(L, same, shift);
		return;
	}
	last = LastClick{now, x, y, def};
	if (!shift || !HudUnits::Selected(p.unit)) return HudUnits::Select(L, {p.unit}, shift);
	auto keep = Selection(L);
	std::erase(keep, p.unit);
	HudUnits::Select(L, keep);
}
bool OnRelease(lua_State* L, int x, int y) {
	if (!state->press) return false;
	const Press p = *state->press;
	state->press.reset();
	const bool shift = HudUnits::Keys().shift;
	if (std::abs(x - p.x) > DRAG_PX || std::abs(y - p.y) > DRAG_PX) Drag(L, p, x, y, shift);
	else if (p.unit >= 0) Click(L, p, x, y, shift);
	else {
		state->click.reset();
		if (!shift) HudUnits::Select(L, {});
	}
	return true;
}

// ---- WG.iconLex, WG.iconMinimap, WG.vision ----

int Coordinate(lua_State* L, int i) { return static_cast<int>(lua_tonumber(L, i)); }
int LPress(lua_State* L) {                // x, y
	lua_pushboolean(L, OnPress(L, Coordinate(L, 1), Coordinate(L, 2), 1));   // DESIGN: the arguments' places
	return 1;
}
int LRelease(lua_State* L) {
	lua_pushboolean(L, OnRelease(L, Coordinate(L, 1), Coordinate(L, 2)));   // DESIGN: the arguments' places
	return 1;
}
int LPause(lua_State* L) {
	state->paused = lua_toboolean(L, 1) != 0;
	Icons::SetPaused(state->paused);
	return 0;
}
int LEngineIconType(lua_State* L) {       // UnitDefs[id].iconType reads the transparent one while the engine draws
	const int def = luaL_checkint(L, 1);
	if (const auto* type = Icons::EngineIconType(def); type != nullptr) {
		lua_pushlstring(L, type->data(), type->size());
		return 1;
	}
	lua_getglobal(L, "UnitDefs");
	lua_rawgeti(L, -1, def);
	if (lua_istable(L, -1)) lua_getfield(L, -1, "iconType");
	return 1;
}
int LStats(lua_State* L) {
	lua_newtable(L);
	const int out = lua_gettop(L);
	Ref(L, state->kt1);
	lua_getfield(L, -1, "MinimapUnits");
	lua_getfield(L, -1, "Count");
	lua_call(L, 0, 1);
	lua_setfield(L, out, "drawn");
	lua_pushliteral(L, "engine");
	lua_setfield(L, out, "path");
	lua_settop(L, out);
	return 1;
}
int LShown(lua_State* L) {
	lua_pushboolean(L, MinimapUnits::Shown());
	return 1;
}
int LSetShown(lua_State* L) {
	MinimapUnits::SetShown(lua_toboolean(L, 1) != 0);
	return 0;
}
// the engine's own calls (Spring.KT1.<rule>) copied into the table on the top
void Copy(lua_State* L, const char* rule, std::initializer_list<const char*> names) {
	const int to = lua_gettop(L);
	Ref(L, state->kt1);
	lua_getfield(L, -1, rule);
	for (const char* name: names) {
		lua_getfield(L, -1, name);
		lua_setfield(L, to, name);
	}
	lua_settop(L, to);
}
void SetWg(lua_State* L, const char* name) {   // WG[name] = the table on the top
	Ref(L, state->wg);
	lua_insert(L, -2);                    // DESIGN: WG under the table
	lua_setfield(L, -2, name);
	lua_pop(L, 1);
}
void Provide(lua_State* L) {
	constexpr int VERSION = 3;            // DESIGN: the provider's version, which the HUD asks (IconsBridge.cpp)
	HudCore::PushTable(L, {{"EngineIconType", LEngineIconType}, {"Pause", LPause}, {"Press", LPress}, {"Release", LRelease}});
	Copy(L, "Icons", {"Ok", "HudRml", "UnitHudRml", "Scale", "Rects", "HitAt", "Hovered", "Kind", "KindCount", "FlickerTest"});
	lua_pushinteger(L, VERSION);
	lua_setfield(L, -2, "Version");
	SetWg(L, "iconLex");
	HudCore::PushTable(L, {{"SetEnabled", LSetShown}, {"Enabled", LShown}, {"Stats", LStats}});
	SetWg(L, "iconMinimap");
	state->provides = true;
}
constexpr float OUT_SEEN = 0.675f;        // PARITY: the vision rule's drawn level outside sight (Draw/VisionOverlay)
int LLevels(lua_State* L) {
	lua_newtable(L);
	for (const char* key: {"out_seen", "out_never"}) {
		lua_pushnumber(L, OUT_SEEN);
		lua_setfield(L, -2, key);
	}
	return 1;
}
int LProbe(lua_State* L) {
	lua_pushliteral(L, "engine");
	return 1;
}
int LNothing(lua_State*) { return 0; }
void ProvideVision(lua_State* L) {        // for the HUD, the dev checks and gfx_draw_zoom_gates: the engine's answers
	HudCore::PushTable(L, {{"Levels", LLevels}, {"Probe", LProbe}, {"SetDebug", LNothing}});
	Copy(L, "VisionFog", {"Engine", "Level", "SetEnabled", "SetGhosts", "SetDrawRadius", "GhostCount"});
	lua_pushnumber(L, OUT_SEEN);
	lua_setfield(L, -2, "Fog");
	lua_pushnumber(L, 0.0f);
	lua_setfield(L, -2, "EdgeElmos");
	lua_pushliteral(L, "picture");
	lua_setfield(L, -2, "MinimapStyle");
	SetWg(L, "vision");
	state->vision = true;
}

// ---- the call-ins ----

// the fog and the models on the minimap: hosted whatever the icon rules do (their draws do nothing while switched off)
void HostLayers(lua_State* L) {
	if (Mode("VisionFog", Rule::Mode::On)) {
		state->fog = true;
		Tell(L, "VisionFog", "SetHosted", true);
		PushWg(L, "vision");
		const bool some = lua_toboolean(L, -1) != 0;
		lua_pop(L, 1);
		if (!some) ProvideVision(L);
	}
	if (Mode("MinimapModels", Rule::Mode::On)) {
		state->models = true;
		Tell(L, "MinimapModels", "SetHosted", true);
	}
}
int LInitialize(lua_State* L) {
	lua_settop(L, SELF);
	HostLayers(L);
	for (const char* name: {"Icons", "MinimapUnits"}) {
		if (Registry::Get().Find(name) != nullptr && !Mode(name, Rule::Mode::Off)) continue;
		LOG("[icons] engine rule %s is off or missing: no strategic icons from the lexicon", name);
		lua_getglobal(L, "widgetHandler");
		lua_getfield(L, -1, "RemoveWidget");
		lua_insert(L, -2);                // DESIGN: the function under its self
		lua_pushvalue(L, SELF);
		lua_call(L, 2, 0);                // DESIGN: the handler and the widget
		return 0;
	}
	state->off = HudMatch::ModOption("icon_lex") == "0";
	if (state->off) {
		Icons::SetPaused(true);
		MinimapUnits::SetShown(false);
		return 0;
	}
	Provide(L);
	MinimapUnits::SetShown(true);         // a reloaded LuaUI starts shown
	state->hosts = true;
	Tell(L, "MinimapUnits", "SetHosted", true);
	SendOptions(L);
	return 0;
}
int LDrawInMiniMap(lua_State* L) {
	if (state->models) Tell(L, "MinimapModels", "Draw", Hud(L).Flag("mmhidemodels", true, true));   // unset: hidden, as the original (ui-scan PNG-049)
	if (state->fog) Tell(L, "VisionFog", "DrawMinimap", std::nullopt);
	if (state->hosts) Tell(L, "MinimapUnits", "Draw", std::nullopt);
	return 0;
}
int LShutdown(lua_State* L) {
	if (std::exchange(state->fog, false)) Tell(L, "VisionFog", "SetHosted", false);
	if (std::exchange(state->models, false)) Tell(L, "MinimapModels", "SetHosted", false);
	const bool icons = std::exchange(state->hosts, false) || state->off;
	if (icons && !state->off) Tell(L, "MinimapUnits", "SetHosted", false);
	if (icons) TellIcons(false);
	const auto drop = [&](const char* name) {
		lua_pushnil(L);
		SetWg(L, name);
	};
	if (std::exchange(state->vision, false)) drop("vision");
	if (std::exchange(state->provides, false)) {
		drop("iconLex");
		drop("iconMinimap");
	}
	return 0;
}
int LUpdate(lua_State* L) {
	if (state->off) {                     // again each frame: the engine's set may start after this widget
		Icons::SetPaused(true);
		return 0;
	}
	TellIconsNow(L);
	SendOptions(L);
	return 0;
}
int LMousePress(lua_State* L) {           // the widget, x, y, button
	enum { X = 2, Y, BUTTON };            // DESIGN: argument places
	lua_pushboolean(L, OnPress(L, Coordinate(L, X), Coordinate(L, Y), Coordinate(L, BUTTON)));
	return 1;
}
int LMouseRelease(lua_State* L) {
	enum { X = 2, Y };                    // DESIGN: argument places
	lua_pushboolean(L, OnRelease(L, Coordinate(L, X), Coordinate(L, Y)));
	return 1;
}

} // namespace

int LMake(lua_State* L) {
	enum Place { WG = 1, SPRING };        // DESIGN: argument places
	constexpr int LAYER = Core::HudMarks::MAP_UNITS_LAYER;
	lua_settop(L, SPRING);
	if (CLuaHandle::GetHandleSynced(L) || !lua_istable(L, WG) || !lua_istable(L, SPRING)) return 0;
	state = std::make_unique<State>();
	lua_pushvalue(L, WG);
	state->wg = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_getfield(L, SPRING, "KT1");
	state->kt1 = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_pushvalue(L, SPRING);
	state->spring = luaL_ref(L, LUA_REGISTRYINDEX);
	const int widget = HudCore::PushTable(L, {{"Initialize", LInitialize}, {"Shutdown", LShutdown}, {"Update", LUpdate},
		{"DrawInMiniMap", LDrawInMiniMap}, {"MousePress", LMousePress}, {"MouseMove", LNothing}, {"MouseRelease", LMouseRelease}});
	lua_pushinteger(L, LAYER);
	lua_setfield(L, widget, "layer");
	for (const auto& [field, text]: {std::pair{"name", "KT1 icons"}, {"file", "engine/Icons"}}) {
		lua_pushstring(L, text);
		lua_setfield(L, widget, field);
	}
	lua_pushboolean(L, false);
	lua_setfield(L, widget, "dev");
	return 1;
}

} // namespace KT1::IconsWidget
