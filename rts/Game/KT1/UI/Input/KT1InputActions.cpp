/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The input layer (code/LuaUI/Widgets/ui_input.lua, config/actions.lua; rule HudInput before in UI/HudInput): the action table, the
// key map in force, what a key press does, and WG.actions for the Lua that is left. The map itself is Host/HudActions.

#include "InputActions.h"

#include "Game/KT1/Core/Input/ActionList.h"
#include "Game/KT1/Core/Input/CatExpr.h"
#include "Game/KT1/Host/HudActions.h"
#include "Game/KT1/Host/HudData.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Game/KT1/UI/HudHost/HudCoreState.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "System/Log/ILog.h"

#include <algorithm>
#include <memory>
#include <set>

namespace KT1::InputActions {

const char* const NAME = "HudInput";

namespace {

namespace A = Core::HudActions;
using HudCore::Ref;

struct State {
	int wg = LUA_NOREF, handlers = LUA_NOREF, intercepts = LUA_NOREF, capture = LUA_NOREF;
	std::set<std::string> reported;                      // twin conflicts already logged
	std::string taken;                                   // what took the last press, for the checks
	bool ready = false;
};
std::unique_ptr<State> state;

bool On() {
	const Rule* r = Registry::Get().Find(NAME);
	return r != nullptr && r->Enabled();
}
std::string Text(lua_State* L, int index) { return lua_isstring(L, index) ? lua_tostring(L, index) : std::string(); }
A::Specs Listed(lua_State* L, int table) {
	A::Specs out;
	if (!lua_istable(L, table)) return out;
	for (int i = 1;; ++i) {
		lua_rawgeti(L, table, i);
		const bool some = lua_isstring(L, -1) != 0;
		if (some) out.push_back(lua_tostring(L, -1));
		lua_pop(L, 1);
		if (!some) return out;
	}
}
void PushList(lua_State* L, const A::Specs& list) {
	lua_createtable(L, static_cast<int>(list.size()), 0);
	for (size_t i = 0; i < list.size(); ++i) {
		lua_pushstring(L, list[i].c_str());
		lua_rawseti(L, -2, static_cast<int>(i + 1));
	}
}
void Field(lua_State* L, const char* field, const std::string& text) {
	lua_pushstring(L, text.c_str());
	lua_setfield(L, -2, field);
}
void PushAction(lua_State* L, const A::Action& a) {
	lua_newtable(L);
	Field(L, "id", a.id);
	Field(L, "cat", a.cat);
	Field(L, "desc", a.desc);
	if (!a.engine.empty()) Field(L, "engine", a.engine);
	PushList(L, a.keys);
	lua_setfield(L, -2, "keys");
}
// WG.<owner>.<field> as a function on the top; false (nothing pushed): none
bool PushFunction(lua_State* L, const char* owner, const char* field) {
	const int top = lua_gettop(L);
	Ref(L, state->wg);
	lua_getfield(L, -1, owner);
	if (lua_istable(L, -1)) {
		lua_getfield(L, -1, field);
		if (lua_isfunction(L, -1)) {
			lua_replace(L, top + 1);
			lua_settop(L, top + 1);
			return true;
		}
	}
	lua_settop(L, top);
	return false;
}

// ---- the table ----
std::string TextOf(const Data::Node& node, const char* field) {
	const auto* n = node.Find(field);
	return n == nullptr ? std::string() : n->text;
}
A::Specs KeysOf(const Data::Node* list) {
	A::Specs out;
	if (list != nullptr) for (const auto& k: list->items) out.push_back(k.text);
	return out;
}
std::vector<A::Action> Actions() {
	Core::Input::ActionParts parts;
	if (const auto* root = HudData::Table("gamedata/input_actions")) {
		if (const auto* list = root->Find("action"))
			for (const auto& a: list->items) parts.table.push_back({TextOf(a, "id"), TextOf(a, "cat"), TextOf(a, "engine"), TextOf(a, "desc"), KeysOf(a.Find("keys"))});
		if (const auto* keys = root->Find("special_keys"))
			for (size_t i = 0; i < keys->keys.size(); ++i) parts.specialKeys[keys->keys[i]] = KeysOf(&keys->items[i]);
		if (const auto* dropped = root->Find("unbound_keys"))
			for (size_t i = 0; i < dropped->keys.size(); ++i) parts.unboundKeys[dropped->keys[i]] = KeysOf(&dropped->items[i]);
	} else LOG_L(L_ERROR, "[keys] the build has no action table");
	if (const auto* root = HudData::Table("design/ui/build_groups"))
		if (const auto* groups = root->Find("groups"))
			for (const auto& g: groups->items) parts.groups.push_back({TextOf(g, "id"), TextOf(g, "key"), TextOf(g, "label"), TextOf(g, "action")});
	std::vector<std::string> upgrades;
	if (const auto* values = HudData::Table("gamedata/cmd_values"))
		if (const auto* table = values->Find("upgrades")) upgrades = table->keys;
	std::sort(upgrades.begin(), upgrades.end());
	parts.specials = Core::Input::SpecialOrders(upgrades, HudData::Plain);
	const auto select = [&](const std::string& id, const std::string& desc) {
		if (std::none_of(parts.table.begin(), parts.table.end(), [&](const auto& a) { return a.id == id; }))
			parts.table.push_back({id, "Selection", "", desc, {}});
	};
	Core::Input::IncludePanelActions(parts);
	select("split_tech", "Split all units by tech level");
	select("split_perpendicular", "Split perpendicular to the pointer");
	select("split_grid", "Split by grid, closest to the pointer first");
	for (const int n: {1, 2, 4, 8, 16})   // PARITY:keyactions.lua:484-501 (OR5d)
		select("split_groups_" + std::to_string(n), "Split off the " + std::to_string(n) + (n == 1 ? " unit" : " units") + " nearest the pointer");
	for (const auto* domain: {"land", "air", "naval"})
		select(std::string("nearestfac_") + domain, std::string("Nearest ") + domain + " factory");
	const auto pair = [&](const std::string& id, const std::string& desc) {
		select("pick_" + id, "Select all " + desc);
		select("pickview_" + id, "Select " + desc + " on screen");
	};
	pair("surface_bombers", "surface bombers");
	pair("mobile_factories", "mobile factories");
	pair("station_drones", "station drones");
	pair("t2_stations", "tier 2 drone stations");
	for (size_t i = 1; i <= Core::Input::CATEGORY_SLOTS; ++i) {
		const auto n = std::to_string(i);
		select("catselect_" + n, "Custom category " + n);
	}
	return Core::Input::ActionList(parts);
}
A::KeyMap& Map() {                                        // another match starts with a new map
	auto& map = HudActions::Map();
	if (map.actions.empty()) map.actions = Actions();
	return map;
}

// ---- the map in force ----
void Build(lua_State* L) {
	auto& map = Map();
	map.GiveWay("minimap");                               // owner 2026-12-31: F9 is new, after players bound their own keys
	map.GiveWay("fight");                                 // owner 2027-01-01: A is attack-move; whoever has put another action on A keeps it
	for (const auto& command: map.Build()) HudKit::Panel::RunCommand(command);
	for (const auto& t: map.TwinConflicts()) {
		if (!state->reported.insert(t.spec + "/" + t.twinOf + "/" + t.owner).second) continue;
		const auto desc = [&](const std::string& id) {
			const auto* a = map.Find(id);
			return a == nullptr || a->desc.empty() ? id : a->desc;
		};
		LOG("[keys] %s stays with %s; the queued %s has no key", t.spec.c_str(), desc(t.owner).c_str(), desc(t.twinOf).c_str());
	}
	if (!PushFunction(L, "hud", "emit")) return;
	lua_pushliteral(L, "keys");
	lua_call(L, 1, 0);
}
void Changed(lua_State* L) {
	if (!state->ready || !On()) return;
	HudActions::Save();
	Build(L);
}
void Ready(lua_State* L) {
	Map();
	HudActions::SetLive(true);
	const auto file = HudActions::Load();
	Map().GiveWay();
	if (file == A::FileState::NEWER) LOG("[Input] Your settings were saved by a newer version of the game. They were left as they are, and defaults are used for this session.");
	if (file == A::FileState::INVALID) LOG("[Input] Your settings file could not be read. It was left as it is, and defaults are used for this session.");
	if (file == A::FileState::MIGRATED) LOG("[Input] Your settings from an earlier version were brought up to date.");
	Build(L);
	std::string list;
	for (const auto& d: Map().Duplicates()) {
		list += (list.empty() ? "" : "; ") + d.spec + " (";
		for (size_t i = 0; i < d.ids.size(); ++i) list += (i == 0 ? "" : ", ") + d.ids[i];
		list += ")";
	}
	if (!list.empty()) LOG("[keys] combinations bound to more than one action: %s", list.c_str());   // UI-GAP-018 R4
}

// ---- a key press ----
bool PushHandler(lua_State* L, const std::string& id) {   // the Lua handler on the top; false: none
	Ref(L, state->handlers);
	lua_getfield(L, -1, id.c_str());
	lua_remove(L, -2);                                    // DESIGN: the handlers
	if (lua_isfunction(L, -1)) return true;
	lua_pop(L, 1);
	return false;
}
void NoCapture(lua_State* L) {
	luaL_unref(L, LUA_REGISTRYINDEX, state->capture);
	state->capture = LUA_NOREF;
}
void SetCapture(lua_State* L, int index) {                // a function, or none
	NoCapture(L);
	if (!lua_isfunction(L, index)) return;
	lua_pushvalue(L, index);
	state->capture = luaL_ref(L, LUA_REGISTRYINDEX);
}
void Captured(lua_State* L, const std::string& spec) {    // empty: cancelled
	if (state->capture == LUA_NOREF) return;
	Ref(L, state->capture);
	NoCapture(L);
	if (spec.empty()) lua_pushnil(L);
	else lua_pushstring(L, spec.c_str());
	lua_call(L, 1, 0);
}
bool Focus(lua_State* L) {                                // UIA-090: a text field has the keyboard, no key reaches an action
	const int top = lua_gettop(L);
	Ref(L, state->wg);
	lua_getfield(L, -1, "textFocus");
	const bool focus = lua_toboolean(L, -1) != 0;
	lua_settop(L, top);
	return focus;
}
std::string Modal(lua_State* L) {
	if (!PushFunction(L, "hudModal", "Top")) return {};
	lua_call(L, 0, 1);
	const auto open = Text(L, -1);
	lua_pop(L, 1);
	return open;
}
struct Pressed { int key = 0, scan = 0; A::Mods mods; bool repeat = false; };
bool Press(lua_State* L, const Pressed& p, bool editEscape) {
	auto& taken = state->taken;
	if (state->capture != LUA_NOREF) {
		taken = "capture";
		if (!A::ModKey(p.key, p.scan)) Captured(L, p.key == A::ESCAPE ? std::string() : A::Spec(p.key, p.mods, p.scan));
		return true;
	}
	const auto actions = Map().Pressed(p.key, p.mods, p.scan);
	const bool focused = Focus(L);
	const auto route = A::Route(p.key, focused, Modal(L), actions, editEscape);
	// Leave the first press to HudPlaces::KeyPress: it rolls back an active
	// drag before exiting edit. Do not let a held key do both in one press.
	if (route == A::KeyRoute::Places) {
		taken = "edit";
		return p.repeat;
	}
	if (route != A::KeyRoute::Actions) {
		taken = focused ? "text focus" : "modal";
		if (route == A::KeyRoute::CancelText && PushFunction(L, "textFocus", "cancel")) lua_call(L, 0, 0);
		if (route == A::KeyRoute::CloseModal && !p.repeat && PushFunction(L, "hudModal", "CloseTop")) lua_call(L, 0, 0);
		return true;
	}
	for (const auto& id: actions) {
		const bool lua = PushHandler(L, id);
		if (p.repeat) {
			if (lua) lua_pop(L, 1);
			else if (!HudActions::Has(id)) continue;
		} else if (HudActions::Run(id)) {
			if (lua) lua_pop(L, 1);
		} else if (lua) lua_call(L, 0, 0);
		else continue;
		taken = "action " + id;
		return true;
	}
	return false;
}
bool Intercepted(lua_State* L, int key, int mods) {       // the dialogs that do not block are asked first
	Ref(L, state->intercepts);
	const int list = lua_gettop(L);
	for (lua_pushnil(L); lua_next(L, list) != 0;) {
		if (lua_isfunction(L, -1)) {
			lua_pushvalue(L, key);
			lua_pushvalue(L, mods);
			lua_call(L, 2, 1);                            // DESIGN: the key and its modifiers
			if (lua_toboolean(L, -1)) {
				lua_pushvalue(L, -2);                     // DESIGN: a copy of the name, its type stays
				state->taken = "intercept " + Text(L, -1);
				return true;
			}
		}
		lua_pop(L, 1);
	}
	return false;
}
bool Mod(lua_State* L, int mods, const char* field) {
	if (!lua_istable(L, mods)) return false;
	lua_getfield(L, mods, field);
	const bool on = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	return on;
}
int LKeyPress(lua_State* L) {
	enum Place { WIDGET = 1, KEY, MODS, REPEAT, LABEL, UTF32, SCAN };   // DESIGN: argument places
	lua_settop(L, SCAN);
	state->taken.clear();
	if (lua_type(L, KEY) == LUA_TNUMBER) {
		lua_checkstack(L, SCAN);
		// While moving panels, Escape must not answer an offer or step the
		// build grid. Press still gives capture, text and actual dialogs priority.
		const int key = static_cast<int>(lua_tonumber(L, KEY));
		const auto* hud = key == A::ESCAPE ? HudKit::El("hud") : nullptr;
		const bool editEscape = hud && hud->IsClassSet("edit");
		if (!editEscape && Intercepted(L, KEY, MODS)) lua_pushboolean(L, true);
		else {
			const Pressed p{key, static_cast<int>(lua_tonumber(L, SCAN)),
				{Mod(L, MODS, "ctrl"), Mod(L, MODS, "shift"), Mod(L, MODS, "alt")}, lua_toboolean(L, REPEAT) != 0};
			lua_pushboolean(L, state->ready && On() && Press(L, p, editEscape));
		}
	} else lua_pushboolean(L, false);                     // a caller passing the widget twice
	return 1;
}
int LUpdate(lua_State* L) {
	if (!On()) {
		if (state->ready) HudActions::SetLive(false);
		state->ready = false;
		return 0;
	}
	if (state->ready) return 0;
	Ref(L, state->wg);
	lua_getfield(L, -1, "hud");
	state->ready = lua_istable(L, -1);                    // the front end's match has no HUD: its keys stay the engine's
	if (state->ready) Ready(L);
	return 0;
}

// ---- WG.actions ----
int LRegister(lua_State* L) {
	lua_settop(L, 2);                                     // DESIGN: id, function
	Ref(L, state->handlers);
	lua_insert(L, 1);
	lua_settable(L, 1);
	return 0;
}
int LIntercept(lua_State* L) {
	lua_settop(L, 2);                                     // DESIGN: id, function
	Ref(L, state->intercepts);
	lua_insert(L, 1);
	lua_settable(L, 1);
	return 0;
}
int LRun(lua_State* L) {                                  // id, arguments
	const int count = lua_gettop(L);
	const auto id = Text(L, 1);
	if (PushHandler(L, id)) {
		lua_replace(L, 1);
		lua_call(L, count - 1, LUA_MULTRET);
		return lua_gettop(L);
	}
	HudActions::Run(id);
	return 0;
}
int LLastTaken(lua_State* L) {
	if (state->taken.empty()) return 0;
	lua_pushstring(L, state->taken.c_str());
	return 1;
}
int LHasHandler(lua_State* L) {
	const auto id = Text(L, 1);
	lua_pushboolean(L, PushHandler(L, id) || HudActions::Has(id));
	return 1;
}
int LBoundAt(lua_State* L) {
	lua_pushnumber(L, static_cast<float>(Map().BoundAt(static_cast<int>(lua_tonumber(L, 1)))));
	return 1;
}
int LKeys(lua_State* L) {
	PushList(L, Map().Keys(Text(L, 1)));
	return 1;
}
int LDefaults(lua_State* L) {
	const auto* a = Map().Find(Text(L, 1));
	PushList(L, a == nullptr ? A::Specs() : a->keys);
	return 1;
}
int LList(lua_State* L) {
	lua_newtable(L);
	int n = 0;
	for (const auto& a: Map().actions) {
		PushAction(L, a);
		lua_rawseti(L, -2, ++n);
	}
	return 1;
}
int LOwner(lua_State* L) {                                // spec, an action to leave out
	const auto* a = Map().Owner(Text(L, 1), lua_gettop(L) > 1 ? Text(L, 2) : std::string());   // DESIGN: argument places
	if (a == nullptr) return 0;
	PushAction(L, *a);
	return 1;
}
int LSetKeys(lua_State* L) {
	lua_settop(L, 2);                                     // DESIGN: id, keys
	Map().SetKeys(Text(L, 1), Listed(L, 2));
	Changed(L);
	return 0;
}
int LSwap(lua_State* L) {
	lua_settop(L, 2);                                     // DESIGN: the two actions
	Map().Swap(Text(L, 1), Text(L, 2));
	Changed(L);
	return 0;
}
int LResetKeys(lua_State* L) {                            // none: all
	lua_settop(L, 1);
	if (lua_isnil(L, 1)) Map().overrides.clear();
	else Map().ResetKeys(Text(L, 1));
	Changed(L);
	return 0;
}
int LApplyPreset(lua_State* L) {                          // port 17-098: a named [preset.<name>] table replaces the edits
	const std::string name = Text(L, 1);
	Map().overrides.clear();
	if (const auto* root = HudData::Table("gamedata/input_actions"))
		if (const auto* presets = root->Find("preset"))
			if (const auto* p = presets->Find(name.c_str()))
				for (size_t i = 0; i < p->keys.size(); ++i) Map().overrides[p->keys[i]] = KeysOf(&p->items[i]);
	Changed(L);
	return 0;
}
int LDuplicates(lua_State* L) {
	lua_newtable(L);
	int n = 0;
	for (const auto& d: Map().Duplicates()) {
		lua_newtable(L);
		Field(L, "spec", d.spec);
		PushList(L, d.ids);
		lua_setfield(L, -2, "ids");
		lua_rawseti(L, -2, ++n);
	}
	return 1;
}
int LTwinConflicts(lua_State* L) {
	lua_newtable(L);
	int n = 0;
	for (const auto& t: Map().TwinConflicts()) {
		lua_newtable(L);
		Field(L, "spec", t.spec);
		Field(L, "twinOf", t.twinOf);
		Field(L, "owner", t.owner);
		lua_rawseti(L, -2, ++n);
	}
	return 1;
}
int LTestBind(lua_State* L) {                             // TEST ONLY: without taking keys away elsewhere and without saving
	lua_settop(L, 2);                                     // DESIGN: id, keys; none: the stored ones
	if (lua_istable(L, 2)) Map().overrides[Text(L, 1)] = Listed(L, 2);
	else Map().overrides.erase(Text(L, 1));
	if (state->ready) Build(L);
	return 0;
}
int LCapture(lua_State* L) {                              // the next press goes to fn(spec); Esc cancels: fn(nil)
	lua_settop(L, 1);
	SetCapture(L, 1);
	return 0;
}

} // namespace

void Name(lua_State* L, const char* name, const char* file, int layer) {
	Field(L, "name", name);
	Field(L, "file", file);
	lua_pushinteger(L, layer);
	lua_setfield(L, -2, "layer");
	lua_pushboolean(L, false);
	lua_setfield(L, -2, "dev");
}

int LActions(lua_State* L) {
	constexpr int LAYER = -1000;                          // DESIGN: the widget's layer
	lua_settop(L, 2);                                     // DESIGN: WG, Spring
	if (CLuaHandle::GetHandleSynced(L) || !lua_istable(L, 1)) return 0;
	state = std::make_unique<State>();
	lua_pushvalue(L, 1);
	state->wg = luaL_ref(L, LUA_REGISTRYINDEX);
	for (int* ref: {&state->handlers, &state->intercepts}) {
		lua_newtable(L);
		*ref = luaL_ref(L, LUA_REGISTRYINDEX);
	}
	HudActions::SetLive(false);
	HudActions::Map() = {};
	HudCore::PushTable(L, {{"Register", LRegister}, {"Run", LRun}, {"LastTaken", LLastTaken}, {"HasHandler", LHasHandler}, {"BoundAt", LBoundAt},
		{"Keys", LKeys}, {"Defaults", LDefaults}, {"List", LList}, {"Owner", LOwner}, {"SetKeys", LSetKeys}, {"Swap", LSwap}, {"ResetKeys", LResetKeys}, {"ApplyPreset", LApplyPreset},
		{"Duplicates", LDuplicates}, {"TwinConflicts", LTwinConflicts}, {"TestBind", LTestBind}, {"TestUnbind", LTestBind}, {"Capture", LCapture},
		{"Intercept", LIntercept}});
	lua_setfield(L, 1, "actions");
	HudCore::PushTable(L, {{"KeyPress", LKeyPress}, {"Update", LUpdate}});
	Name(L, "Input and actions", "engine/InputActions", LAYER);
	return 1;
}

int LText(lua_State* L) {
	lua_settop(L, 2);                                     // DESIGN: key, arguments
	Core::HudKit::TextArgs args;
	if (lua_istable(L, 2)) {
		for (lua_pushnil(L); lua_next(L, 2) != 0; lua_pop(L, 1)) {
			lua_pushvalue(L, -2);                         // DESIGN: the key; lua_tostring changes what it reads
			const std::string key = Text(L, -1);
			lua_pop(L, 1);
			if (lua_isstring(L, -1)) args[key] = lua_tostring(L, -1);
			else if (lua_isboolean(L, -1)) args[key] = lua_toboolean(L, -1) ? "true" : "false";
		}
	}
	lua_pushstring(L, HudData::T(Text(L, 1), args).c_str());
	return 1;
}

void ResetKeys(lua_State* L) {                            // WG.actions.ResetKeys() without the Lua call
	Map().overrides.clear();
	if (state) Changed(L);
}

namespace {

class InputActions final: public Rule {
public:
	InputActions(): Rule(HudKit::Panel::PanelInfo(NAME, "LuaUI/Widgets/ui_input.lua")) {}
	void PushLua(lua_State* L) override {
		LuaPushNamedCFunc(L, "Actions", LActions);
		LuaPushNamedCFunc(L, "Quit", LQuit);
		LuaPushNamedCFunc(L, "T", LText);
	}
};

} // namespace
} // namespace KT1::InputActions

namespace KT1 {
using HudInputRule = InputActions::InputActions;
KT1_REGISTER_SYSTEM(HudInput, 8009, HudInputRule)
} // namespace KT1
