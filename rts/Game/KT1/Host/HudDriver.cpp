/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "HudDriver.h"

#include "Game/KT1/KT1Registry.h"
#include "HudActions.h"
#include "HudData.h"
#include "HudKit.h"
#include "Lua/LuaHandle.h"
#include "System/FileSystem/FileHandler.h"
#include "lib/lua/include/LuaInclude.h"

#include <algorithm>
#include <cstdlib>

namespace KT1::HudDriver {
namespace {
using HudKit::Door;
using HudKit::Panel;
using HudKit::Value;

constexpr const char* MARK = "kt1_hud_driver";   // in the Lua registry: this LuaUI has links
constexpr int SPARE = 32;                        // DESIGN: Lua stack slots one call needs at most besides its arguments
constexpr int ANSWERS = 4;                       // DESIGN: an answer can raise one more question (a card after its icons)

struct Link {                                    // one panel in one LuaUI
	std::string name;
	HudKit::Entry entry;
	int wg = LUA_NOREF, spring = LUA_NOREF, data = LUA_NOREF, self = LUA_NOREF, step = LUA_NOREF, event = LUA_NOREF, release = LUA_NOREF;
	int onTake = LUA_NOREF, onRelease = LUA_NOREF;
	const Door* stepDoor = nullptr;
	std::vector<const Door*> late;               // waiting for the input layer
	bool active = false, answering = false;

	Panel* Get() const { return static_cast<Panel*>(Registry::Get().Find(name.c_str())); }
};
std::vector<std::unique_ptr<Link>>& Links() {
	static std::vector<std::unique_ptr<Link>> links;
	return links;
}
Link* Find(const std::string& name) {
	for (const auto& l: Links()) if (l->name == name) return l.get();
	return nullptr;
}
void Ref(lua_State* L, int ref) { lua_rawgeti(L, LUA_REGISTRYINDEX, ref); }
int Keep(lua_State* L, int index) {
	lua_pushvalue(L, index);
	return luaL_ref(L, LUA_REGISTRYINDEX);
}

// the value at a dotted path below the table on the top, which it replaces; nil when a step is missing
void Walk(lua_State* L, const std::string& path, size_t from) {
	while (from != std::string::npos && from < path.size()) {
		const auto dot = path.find('.', from);
		const auto key = path.substr(from, dot == std::string::npos ? dot : dot - from);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_pushnil(L);
			return;
		}
		lua_pushlstring(L, key.data(), key.size());
		lua_gettable(L, -2);
		lua_remove(L, -2);
		from = dot == std::string::npos ? dot : dot + 1;
	}
}
void PushPath(lua_State* L, const Link& l, const std::string& path) {
	const bool spring = path.starts_with("Spring.");
	Ref(L, spring ? l.spring : l.wg);
	Walk(L, path, path.find('.') + 1);
}

int Event(lua_State* L, Link& l, const char* name, int count);

// ---- what a panel asks of other HUD parts (WG.hudNative before) ----
int LSend(lua_State* L) {                        // upvalues: the link's name, the event, an argument or nil
	auto* l = Find(lua_tostring(L, lua_upvalueindex(1)));
	if (l == nullptr) return 0;
	const bool own = lua_type(L, lua_upvalueindex(3)) != LUA_TNIL;   // DESIGN: the third upvalue
	if (own) {
		lua_settop(L, 0);
		lua_pushvalue(L, lua_upvalueindex(3));   // DESIGN: the third upvalue
	}
	Event(L, *l, lua_tostring(L, lua_upvalueindex(2)), lua_gettop(L));
	return 0;
}
int LBlur(lua_State* L) {
	if (auto* e = HudKit::El(lua_tostring(L, lua_upvalueindex(1)))) e->Blur();
	return 0;
}
void PushSend(lua_State* L, const std::string& panel, const std::string& event, const Value& arg = std::monostate{}) {
	lua_pushstring(L, panel.c_str());
	lua_pushstring(L, event.c_str());
	HudKit::PushValue(L, arg);
	lua_pushcclosure(L, LSend, 3);   // DESIGN: upvalues
}
std::string Text(const std::vector<Value>& args, size_t i) {
	const auto* s = i < args.size() ? std::get_if<std::string>(&args[i]) : nullptr;
	return s == nullptr ? std::string() : *s;
}
void Ask(lua_State* L, const std::vector<Value>& args) {   // the panel, the answer's key, the kind, arguments
	enum Place { PANEL, KEY, KIND, FIRST };                // DESIGN: argument places
	auto* l = Find(Text(args, PANEL));
	if (l == nullptr) return;
	const auto kind = Text(args, KIND);
	Ref(L, l->self);
	const int self = lua_gettop(L);
	lua_getfield(L, self, "asks");
	lua_getfield(L, -1, kind.c_str());
	lua_remove(L, -2);   // DESIGN: the asks table
	const bool own = lua_isfunction(L, -1) != 0;
	if (!own) lua_pop(L, 1);
	lua_pushboolean(L, true);
	lua_setfield(L, self, "asked");
	const int base = lua_gettop(L) - (own ? 1 : 0);
	lua_pushstring(L, Text(args, KEY).c_str());
	if (own) lua_insert(L, -2);   // DESIGN: the key under the function
	if (own) {
		for (size_t i = FIRST; i < args.size(); ++i) HudKit::PushValue(L, args[i]);
		lua_call(L, static_cast<int>(args.size()) - FIRST, LUA_MULTRET);
	} else if (kind == "key") lua_pushstring(L, HudActions::KeyName(Text(args, FIRST)).c_str());
	else if (kind == "text") lua_pushstring(L, HudData::T(Text(args, FIRST)).c_str());
	Event(L, *l, "answer", lua_gettop(L) - base);
	lua_settop(L, self - 1);
}
// false: not one of these
bool Shared(lua_State* L, const Link& l, const std::string& path, const std::vector<Value>& args) {
	constexpr std::string_view PREFIX = "WG.hudNative.";
	if (!path.starts_with(PREFIX)) return false;
	const auto what = path.substr(PREFIX.size());
	const int top = lua_gettop(L);
	lua_checkstack(L, SPARE);
	if (what == "Ask") Ask(L, args);
	else if (what == "Send") {                   // panel, event, arguments
		if (auto* to = Find(Text(args, 0))) {
			for (size_t i = 2; i < args.size(); ++i) HudKit::PushValue(L, args[i]);   // DESIGN: after the event
			Event(L, *to, Text(args, 1).c_str(), static_cast<int>(args.size()) - 2);  // DESIGN: after the event
		}
	} else if (what == "TextFocus") {            // a text field has the keyboard (none: nil); Esc leaves it
		Ref(L, l.wg);
		if (args.empty()) lua_pushnil(L);
		else {
			lua_createtable(L, 0, 1);
			lua_pushstring(L, Text(args, 0).c_str());
			lua_pushcclosure(L, LBlur, 1);
			lua_setfield(L, -2, "cancel");
		}
		lua_setfield(L, -2, "textFocus");
	} else {
		const bool confirm = what == "Confirm", modal = what == "OpenModal", keys = what == "SetKeys";
		PushPath(L, l, confirm ? "WG.hudConfirm.Ask" : modal ? "WG.hudModal.Open" : keys ? "WG.actions.SetKeys" : "WG.actions.Capture");
		if (lua_isfunction(L, -1)) {
			int count = 2;                       // DESIGN: an argument and the answer
			const auto place = [&](size_t i) { return Text(args, i); };
			if (confirm) {                       // text, panel, event, argument
				lua_pushstring(L, place(0).c_str());
				PushSend(L, place(1), place(2), args.size() > 3 ? args[3] : Value{});   // DESIGN: argument places
			} else if (modal) {                  // panel, document id, event
				lua_pushstring(L, place(1).c_str());
				PushSend(L, place(0), place(2)); // DESIGN: argument places
			} else if (keys) {                   // action, keys
				lua_pushstring(L, place(0).c_str());
				lua_newtable(L);
				for (size_t i = 1; i < args.size(); ++i) {
					HudKit::PushValue(L, args[i]);
					lua_rawseti(L, -2, static_cast<int>(i));
				}
			} else {                             // panel, event
				PushSend(L, place(0), place(1));
				count = 1;
			}
			lua_call(L, count, 0);
		}
	}
	lua_settop(L, top);
	return true;
}
void RunEffects(lua_State* L, const Link& l, const std::vector<HudKit::Effect>& list) {
	for (const auto& [path, args]: list) {
		if (Shared(L, l, path, args)) continue;
		lua_checkstack(L, static_cast<int>(args.size()) + SPARE);
		PushPath(L, l, path);
		if (!lua_isfunction(L, -1)) {
			lua_pop(L, 1);
			continue;
		}
		for (const auto& a: args) HudKit::PushValue(L, a);
		lua_call(L, static_cast<int>(args.size()), 0);
	}
}

// ---- calls into the panel ----
DoorFunctions doorFunctions = nullptr;           // set once, at the start
// a "lua" or "take" door: the C function, else the one of the Lua data
void DoorFunction(lua_State* L, const Link& l, const Door& d) {
	lua_checkstack(L, SPARE);
	const int top = lua_gettop(L);
	for (const int ref: {l.self, l.wg, l.spring}) Ref(L, ref);
	if (doorFunctions != nullptr && doorFunctions(L, d.name)) return lua_settop(L, top);
	if (l.data != LUA_NOREF) {
		Ref(L, l.data);
		lua_getfield(L, -1, d.name);
		lua_remove(L, -2);   // DESIGN: the data table
		lua_insert(L, top + 1);
		if (lua_isfunction(L, top + 1)) lua_call(L, 3, 0);   // DESIGN: the bridge, WG, Spring
	}
	lua_settop(L, top);
}

// The panel's call is done: its results (true first; nothing: it is off) are above base. Runs the effects, the questions' second
// round and the take; returns how many results stay on the stack, at least a false.
int Finish(lua_State* L, Link& l, int base) {
	if (lua_gettop(L) > base) {
		const bool taken = !l.active;
		l.active = true;
		if (auto* p = l.Get()) RunEffects(L, l, p->TakeEffects());
		Ref(L, l.self);
		const int self = lua_gettop(L);
		for (int i = 0; i < ANSWERS && !l.answering; ++i) {
			lua_getfield(L, self, "asked");
			const bool asked = lua_toboolean(L, -1) != 0;
			lua_pop(L, 1);
			if (!asked) break;
			lua_pushboolean(L, false);
			lua_setfield(L, self, "asked");
			l.answering = true;
			Event(L, l, "answered", 0);
			l.answering = false;
			lua_settop(L, self);
		}
		lua_settop(L, self - 1);
		if (taken) {
			for (const auto& d: l.entry.doors) {
				if (std::string_view(d.kind) == "take") DoorFunction(L, l, d);
			}
			if (l.onTake != LUA_NOREF) {
				Ref(L, l.onTake);
				lua_call(L, 0, 0);
			}
		}
		return lua_gettop(L) - base;
	}
	if (l.active) {
		l.active = false;
		Ref(L, l.release);
		lua_call(L, 0, 0);
		if (l.onRelease != LUA_NOREF) {
			Ref(L, l.onRelease);
			lua_call(L, 0, 0);
		}
	}
	lua_pushboolean(L, false);
	return 1;
}
// the hud table; false (nothing pushed): the HUD is gone
bool PushHud(lua_State* L, const Link& l) {
	Ref(L, l.wg);
	lua_getfield(L, -1, "hud");
	lua_remove(L, -2);   // DESIGN: WG
	if (lua_istable(L, -1)) return true;
	lua_pop(L, 1);
	return false;
}
// one panel function with (hud, head, the count values on the top); they are replaced by the results of Finish
int Run(lua_State* L, Link& l, int fn, const Value& head, int count) {
	const int base = lua_gettop(L) - count;
	lua_checkstack(L, SPARE);
	if (!PushHud(L, l)) {
		lua_settop(L, base);
		return Finish(L, l, base);
	}
	HudKit::PushValue(L, head);
	Ref(L, fn);
	lua_insert(L, base + 1);
	lua_insert(L, base + 2);      // DESIGN: the function, then head under hud
	lua_insert(L, base + 2);      // DESIGN: hud under head
	lua_call(L, count + 2, LUA_MULTRET);   // DESIGN: hud and head
	return Finish(L, l, base);
}
int Event(lua_State* L, Link& l, const char* name, int count) { return Run(L, l, l.event, std::string(name), count); }

// ---- doors ----
// one pass value: a WG path (a function is called, a table is true), "#path" a list's length, "=text" the text
void PushPass(lua_State* L, const Link& l, const char* text) {
	const std::string_view path(text);
	if (path.starts_with('=')) {
		lua_pushlstring(L, path.data() + 1, path.size() - 1);
		return;
	}
	const bool length = path.starts_with('#');
	Ref(L, l.wg);
	Walk(L, std::string(path), length ? 1 : 0);
	if (lua_isfunction(L, -1)) lua_call(L, 0, 1);
	if (length) {
		const auto n = lua_istable(L, -1) ? lua_objlen(L, -1) : 0;
		lua_pop(L, 1);
		lua_pushnumber(L, static_cast<float>(n));
	} else if (lua_istable(L, -1)) {
		lua_pop(L, 1);
		lua_pushboolean(L, true);
	}
}
// the caller's arguments a door takes ("~n": the first n, and an options table gives its coded bits)
int Taken(const Door& d) {
	for (const char* p: d.pass) if (*p == '~') return std::atoi(p + 1);
	return 0;
}
// the door's pass values, then the caller's arguments from `first` to `last` with list tables spread; nils keep their places
int Arguments(lua_State* L, const Link& l, const Door& d, int first, int last) {
	const int base = lua_gettop(L);
	const int most = Taken(d);
	lua_checkstack(L, SPARE);
	for (const char* p: d.pass) if (*p != '~') PushPass(L, l, p);
	if (most > 0) last = std::min(last, first + most - 1);
	for (int i = first; i <= last; ++i) {
		if (!lua_istable(L, i)) {
			lua_checkstack(L, SPARE);
			lua_pushvalue(L, i);
			continue;
		}
		if (most > 0) {
			lua_getfield(L, i, "coded");
			if (lua_toboolean(L, -1)) continue;
			lua_pop(L, 1);
		}
		for (int k = 1;; ++k) {
			lua_checkstack(L, SPARE);
			lua_rawgeti(L, i, k);
			if (lua_isnil(L, -1)) {
				lua_pop(L, 1);
				break;
			}
		}
	}
	return lua_gettop(L) - base;
}
// upvalues: the link's name, the door's place. Results as the panel gave them, nothing while it is off
int Raise(lua_State* L, Link& l, const Door& d, int first) {
	const int count = Arguments(L, l, d, first, lua_gettop(L));
	const int results = Event(L, l, d.event, count);
	return results - 1;                          // without the handled flag
}
Link* Upvalues(lua_State* L, const Door*& d) {
	auto* l = Find(lua_tostring(L, lua_upvalueindex(1)));
	const auto i = static_cast<size_t>(lua_tointeger(L, lua_upvalueindex(2)));
	if (l == nullptr || i >= l->entry.doors.size()) return nullptr;
	d = &l->entry.doors[i];
	return l;
}
template<int FIRST> int LDoor(lua_State* L) {    // FIRST: 1 a plain function, 2 a widget call-in (after the widget)
	const Door* d = nullptr;
	auto* l = Upvalues(L, d);
	return l == nullptr ? 0 : Raise(L, *l, *d, FIRST);
}
int LNothing(lua_State* L) {                     // an action or a HUD event: no arguments, no results
	lua_settop(L, 0);
	LDoor<1>(L);
	return 0;
}
int LIntercept(lua_State* L) {
	const int results = LDoor<1>(L);
	const int first = lua_gettop(L) - results + 1;
	lua_pushboolean(L, results > 0 && lua_isboolean(L, first) && lua_toboolean(L, first));
	return 1;
}
void PushDoor(lua_State* L, const Link& l, const Door& d, lua_CFunction fn) {
	lua_pushstring(L, l.name.c_str());
	lua_pushinteger(L, &d - l.entry.doors.data());
	lua_pushcclosure(L, fn, 2);   // DESIGN: upvalues
}
void SetApi(lua_State* L, const Link& l, const Door& d) {   // WG.<owner>.<field>
	const std::string path = d.name;
	const auto dot = path.rfind('.');
	const auto owner = path.substr(0, dot), field = path.substr(dot + 1);
	Ref(L, l.wg);
	lua_getfield(L, -1, owner.c_str());
	if (!lua_toboolean(L, -1)) {
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushvalue(L, -1);
		lua_setfield(L, -3, owner.c_str());   // DESIGN: WG under the table and its copy
	}
	PushDoor(L, l, d, LDoor<1>);
	lua_setfield(L, -2, field.c_str());
	lua_pop(L, 2);   // DESIGN: the owner and WG
}
void CallWith(lua_State* L, const Link& l, const char* path, const Door& d, lua_CFunction fn) {   // path(name, the door)
	PushPath(L, l, path);
	lua_pushstring(L, d.name);
	PushDoor(L, l, d, fn);
	lua_call(L, 2, 0);   // DESIGN: the name and the function
}
void Late(lua_State* L, Link& l) {
	if (l.late.empty()) return;
	Ref(L, l.wg);
	lua_getfield(L, -1, "actions");
	const bool there = lua_istable(L, -1);
	lua_pop(L, 2);   // DESIGN: actions and WG
	if (!there) return;
	for (const auto* d: l.late) {
		if (std::string_view(d->kind) == "action") CallWith(L, l, "WG.actions.Register", *d, LNothing);
		else CallWith(L, l, "WG.actions.Intercept", *d, LIntercept);
	}
	l.late.clear();
}

// ---- the stand-in widget ----
Link* Self(lua_State* L) { return Find(lua_tostring(L, lua_upvalueindex(1))); }
int LInitialize(lua_State* L) {
	auto* l = Self(L);
	if (l == nullptr) return 0;
	if (!PushHud(L, *l)) {
		lua_getglobal(L, "widgetHandler");
		lua_getfield(L, -1, "RemoveWidget");
		lua_insert(L, -2);   // DESIGN: the function under its self
		lua_pushvalue(L, 1);
		lua_call(L, 2, 0);   // DESIGN: the handler and the widget
		return 0;
	}
	for (const auto& d: l->entry.doors) {
		const std::string_view kind(d.kind);
		lua_settop(L, 1);
		if (kind == "api") SetApi(L, *l, d);
		else if (kind == "action" || kind == "intercept") l->late.push_back(&d);
		else if (kind == "on") CallWith(L, *l, "WG.hud.on", d, LNothing);
		else if (kind == "start") Event(L, *l, d.event, Arguments(L, *l, d, 1, 0));
		else if (kind == "lua") DoorFunction(L, *l, d);
	}
	lua_settop(L, 1);
	Late(L, *l);
	return 0;
}
int LUpdate(lua_State* L) {                      // the widget, dt
	auto* l = Self(L);
	if (l == nullptr) return 0;
	lua_settop(L, 2);   // DESIGN: the widget and dt
	Late(L, *l);
	const float dt = static_cast<float>(lua_tonumber(L, 2));   // DESIGN: dt
	const int count = l->stepDoor == nullptr ? 0 : Arguments(L, *l, *l->stepDoor, 1, 0);
	Run(L, *l, l->step, dt, count);
	return 0;
}
int LShutdown(lua_State* L) {
	const Door* d = nullptr;
	auto* l = Upvalues(L, d);
	if (l == nullptr) return 0;
	if (*d->name != '\0') Panel::RunCommand(d->name);
	else Raise(L, *l, *d, 2);   // DESIGN: after the widget
	return 0;
}

// ---- the bridge table of a panel ----
int LBridgeStep(lua_State* L) {                  // dt, arguments
	auto* l = Self(L);
	if (l == nullptr) return 0;
	const float dt = static_cast<float>(lua_tonumber(L, 1));
	if (lua_gettop(L) > 0) lua_remove(L, 1);
	return Run(L, *l, l->step, dt, lua_gettop(L));
}
int LBridgeEvent(lua_State* L) {                 // event, arguments
	auto* l = Self(L);
	if (l == nullptr) return 0;
	const std::string name = luaL_checkstring(L, 1);
	lua_remove(L, 1);
	return Event(L, *l, name.c_str(), lua_gettop(L));
}
int LBridgeActive(lua_State* L) {
	const auto* l = Self(L);
	lua_pushboolean(L, l != nullptr && l->active);
	return 1;
}
void SetNamed(lua_State* L, const Link& l, const char* field, lua_CFunction fn) {
	lua_pushstring(L, l.name.c_str());
	lua_pushcclosure(L, fn, 1);
	lua_setfield(L, -2, field);
}
void Begin(lua_State* L) {                       // a new LuaUI starts without links
	lua_getfield(L, LUA_REGISTRYINDEX, MARK);
	const bool known = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (known) return;
	Links().clear();
	lua_pushboolean(L, true);
	lua_setfield(L, LUA_REGISTRYINDEX, MARK);
}
Link& Make(lua_State* L, const std::string& name, Panel& panel, int wg, int spring) {
	std::erase_if(Links(), [&](const auto& l) { return l->name == name; });
	auto& l = *Links().emplace_back(std::make_unique<Link>());
	l.name = name;
	l.entry = panel.ItsDoors();
	for (const auto& d: l.entry.doors) if (std::string_view(d.kind) == "step") l.stepDoor = &d;
	l.wg = Keep(L, wg);
	l.spring = Keep(L, spring);
	lua_newtable(L);
	panel.PushLua(L);
	for (const auto& [field, ref]: {std::pair{"Step", &l.step}, {"Event", &l.event}, {"Release", &l.release}}) {
		lua_getfield(L, -1, field);
		*ref = luaL_ref(L, LUA_REGISTRYINDEX);
	}
	lua_pop(L, 1);
	lua_newtable(L);
	SetNamed(L, l, "Step", LBridgeStep);
	SetNamed(L, l, "Event", LBridgeEvent);
	SetNamed(L, l, "Active", LBridgeActive);
	lua_newtable(L);
	lua_setfield(L, -2, "asks");
	// WG.hudNative.panels, for the checks
	lua_pushvalue(L, wg);
	for (const char* field: {"hudNative", "panels"}) {
		lua_getfield(L, -1, field);
		if (!lua_istable(L, -1)) {
			lua_pop(L, 1);
			lua_newtable(L);
			lua_pushvalue(L, -1);
			lua_setfield(L, -3, field);   // DESIGN: the owner under the table and its copy
		}
		lua_remove(L, -2);   // DESIGN: the owner
	}
	lua_pushvalue(L, -2);    // DESIGN: the bridge under the panels
	lua_setfield(L, -2, name.c_str());
	lua_pop(L, 1);
	l.self = luaL_ref(L, LUA_REGISTRYINDEX);
	return l;
}
void PushWidget(lua_State* L, const Link& l) {
	lua_newtable(L);
	for (const auto& [field, text]: {std::pair<const char*, std::string>{"name", "native " + l.name}, {"file", "engine/HudDriver"}}) {
		lua_pushstring(L, text.c_str());
		lua_setfield(L, -2, field);
	}
	lua_pushinteger(L, l.entry.layer);
	lua_setfield(L, -2, "layer");
	lua_pushboolean(L, false);
	lua_setfield(L, -2, "dev");
	SetNamed(L, l, "Initialize", LInitialize);
	SetNamed(L, l, "Update", LUpdate);
	for (const auto& d: l.entry.doors) {
		const std::string_view kind(d.kind);
		if (kind != "callin" && kind != "shutdown") continue;
		PushDoor(L, l, d, kind == "callin" ? static_cast<lua_CFunction>(LDoor<2>) : LShutdown);   // DESIGN: a callin takes its arguments from 2, after the widget
		lua_setfield(L, -2, kind == "callin" ? d.name : "Shutdown");
	}
}
bool Listed(lua_State* L, int only, const std::string& base) {   // main.lua's luaui_only set, or nil
	if (!lua_istable(L, only)) return true;
	lua_getfield(L, only, base.c_str());
	const bool in = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return in;
}

} // namespace

void SetDoorFunctions(DoorFunctions run) { doorFunctions = run; }
int Send(lua_State* L, const char* panel, const char* event, int count) {
	if (auto* l = Find(panel)) return Event(L, *l, event, count);
	lua_pop(L, count);
	return 0;
}

int LWidgets(lua_State* L) {
	enum Place { WG = 1, SPRING, DATA, ONLY };   // DESIGN: argument places
	lua_settop(L, ONLY);
	lua_newtable(L);
	if (CLuaHandle::GetHandleSynced(L) || !lua_istable(L, WG)) return 1;
	Begin(L);
	std::vector<std::pair<int, std::string>> order;
	for (const auto& rule: Registry::Get().All()) {
		const auto* panel = dynamic_cast<const Panel*>(rule.get());
		if (panel == nullptr || panel->ItsDoors().doors.empty()) continue;
		const auto base = panel->WidgetFile();
		if (CFileHandler::FileExists("LuaUI/Widgets/" + base + ".lua", SPRING_VFS_ZIP) || !Listed(L, ONLY, base)) continue;
		order.emplace_back(panel->ItsDoors().layer, rule->Info().name);
	}
	std::sort(order.begin(), order.end());
	int row = 0;
	for (const auto& [layer, name]: order) {
		auto& l = Make(L, name, *static_cast<Panel*>(Registry::Get().Find(name.c_str())), WG, SPRING);
		if (lua_istable(L, DATA)) l.data = Keep(L, DATA);
		PushWidget(L, l);
		lua_rawseti(L, -2, ++row);
	}
	return 1;
}

int LBind(lua_State* L) {
	enum Place { WG = 1, SPRING, NAME, RELEASE, TAKE };   // DESIGN: argument places
	lua_settop(L, TAKE);
	if (CLuaHandle::GetHandleSynced(L) || !lua_istable(L, WG)) return 0;
	Begin(L);
	const std::string name = luaL_checkstring(L, NAME);
	auto* panel = dynamic_cast<Panel*>(Registry::Get().Find(name.c_str()));
	if (panel == nullptr) return 0;
	auto& l = Make(L, name, *panel, WG, SPRING);
	if (lua_isfunction(L, RELEASE)) l.onRelease = Keep(L, RELEASE);
	if (lua_isfunction(L, TAKE)) l.onTake = Keep(L, TAKE);
	Ref(L, l.self);
	return 1;
}

} // namespace KT1::HudDriver
