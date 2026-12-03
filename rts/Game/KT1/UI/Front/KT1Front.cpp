/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 interface system: Front (version 1, LUA-FREE FRONT). The menu screens outside a match, drawn natively into the front
// end's document. The main menu with its offers, the skirmish setup, the credits,
// Options, the replay browser, the first run.
//
// Replaces:   code/LuaUI/frontend/screens/{main,skirmish,credits,tutorial,showcase,options,replays,firstrun}.lua. The router (widgets/fe_core.lua) and
//             the screens still in Lua stay: the router has each native screen as one entry (screens/native.lua).
// Switch:     mod option kt1_front = 0 (default) / 1; family front (kt1_fam_front). Unsynced.
// Lua:        Spring.KT1.Front
//               Attach() -> bool          the document is open and the rule is on: the native screens may be entered
//               Detach()
//               Screens() -> {name...}
//               Enter(name, profile)      profile: the front end's part of the HUD profile
//               Leave()  Update(dt)       Key(key, shift) -> bool
//               Call(name, access, ...)   named access to a screen (the lobby, the test drivers)
//               Lobby(class, badge, text) the lobby's state, for the menu's card
//               Outside(table)            what Lua still owns: the HUD's and the sound's option rows, the HUD's scale
//               Profile(table)            the HUD's profile was read after the first screen
//               Blur()                    the focused text field lets go
//               Take() -> {{what, ...}}   what the screens asked since: go, back, restart, quit, remember, echo, focus
// Doc:        game-build docs/engine/rules/front.md

#include "FrontScreens.h"

#include "Game/KT1/Host/DrawPhases.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Rml/Backends/RmlUi_Backend.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1 {
namespace {

using Front::Value;
constexpr const char* NAME = "Front";
constexpr int DEEPEST = 16;                   // DESIGN: a profile table nests a few levels

class FrontSystem final: public Rule, public DrawSystem {
public:
	FrontSystem(): Rule(Info()) {}
	static RuleInfo Info() {
		RuleInfo i{NAME, 1, false, "LuaUI/frontend/screens/main.lua and skirmish.lua", false};
		i.persist = Core::Registry::Persist::Stateless;
		return i;
	}
	void Start() override { DrawPhases::Add(this); }
	void PushLua(lua_State* L) override;
	const char* Name() const override { return NAME; }
	unsigned Phases() const override { return 0; }
	bool Active() const override { return false; }
	void Draw(const DrawContext&) override {}
	void Kill() override { Detach(); }

	bool Attach() {
		Detach();
		auto made = std::make_unique<Front::Host>();
		if (!made->Attach()) return false;
		host = std::move(made);
		screens["main"] = Front::MakeMain(*host);
		screens["skirmish"] = Front::MakeSkirmish(*host);
		screens["credits"] = Front::MakeCredits(*host);
		screens["options"] = Front::MakeOptions(*host);
		screens["replays"] = Front::MakeReplays(*host);
		screens["firstrun"] = Front::MakeFirstRun(*host);
		return true;
	}
	void Detach() {
		current = nullptr;
		// the document's listeners point into the screens
		if (host) {
			host->screen.Clear();
			host->box.Clear();
		}
		screens.clear();
		host.reset();
	}
	Front::Screen* Find(const std::string& name) const {
		const auto s = screens.find(name);
		return s == screens.end() ? nullptr : s->second.get();
	}
	void Enter(const std::string& name, Value profile) {
		auto* s = Find(name);
		if (s == nullptr) return;
		if (profile.IsTable()) host->profile = std::move(profile);
		current = s;
		s->Enter();
	}
	void Leave() {
		if (current != nullptr) current->Leave();
		current = nullptr;
	}

	std::unique_ptr<Front::Host> host;
	std::map<std::string, std::unique_ptr<Front::Screen>> screens;
	Front::Screen* current = nullptr;
};

FrontSystem* System(lua_State* L) {           // only for the interface's own Lua
	if (CLuaHandle::GetHandleSynced(L)) return nullptr;
	auto* ui = RmlGui::GetLuaState();
	if (ui == nullptr || CLuaHandle::GetHandle(L) != CLuaHandle::GetHandle(ui)) return nullptr;
	auto* rule = Registry::Get().Find(NAME);
	if (rule == nullptr || !rule->Enabled() || rule->SwitchMode() != Rule::Mode::On) return nullptr;
	return static_cast<FrontSystem*>(rule);
}
FrontSystem* Attached(lua_State* L) {
	auto* s = System(L);
	return s != nullptr && s->host ? s : nullptr;
}

std::string Text(lua_State* L, int i) {
	size_t size = 0;
	const char* text = lua_isstring(L, i) ? lua_tolstring(L, i, &size) : nullptr;
	return text == nullptr ? std::string() : std::string(text, size);
}
Value Read(lua_State* L, int i, int depth = 0) {
	if (i < 0) i = lua_gettop(L) + i + 1;
	switch (lua_type(L, i)) {
		case LUA_TBOOLEAN: return Value(lua_toboolean(L, i) != 0);
		case LUA_TNUMBER: return Value::Float(static_cast<float>(lua_tonumber(L, i)));
		case LUA_TSTRING: return Value(Text(L, i));
		case LUA_TTABLE: break;
		default: return Value();
	}
	Value out = Value::Table();
	if (depth > DEEPEST || !lua_checkstack(L, 4)) return out;   // DESIGN: a key, a value and their copies
	for (lua_pushnil(L); lua_next(L, i) != 0; lua_pop(L, 1)) {
		const int kind = lua_type(L, -2);
		const Value key = kind == LUA_TNUMBER ? Value::Float(static_cast<float>(lua_tonumber(L, -2))) : kind == LUA_TSTRING ? Value(Text(L, -2)) : Value();   // DESIGN: lua_next leaves the key here
		if (!key.IsNil()) out.Set(key, Read(L, -1, depth + 1));
	}
	return out;
}
void Push(lua_State* L, const Value& v) {
	switch (v.kind) {
		case Value::Kind::Nil: lua_pushnil(L); return;
		case Value::Kind::Bool: lua_pushboolean(L, v.b); return;
		case Value::Kind::Number: lua_pushnumber(L, v.n); return;
		case Value::Kind::String: lua_pushlstring(L, v.s.data(), v.s.size()); return;
		case Value::Kind::Table: break;
	}
	lua_checkstack(L, 4);   // DESIGN: a table, a key and a value
	lua_createtable(L, 0, static_cast<int>(v.entries.size()));
	for (const auto& [key, value]: v.entries) {
		Push(L, key);
		Push(L, value);
		lua_rawset(L, -3);   // DESIGN: the table is under them
	}
}

int LAttach(lua_State* L) {
	auto* s = System(L);
	lua_pushboolean(L, s != nullptr && s->Attach());
	return 1;
}
int LDetach(lua_State* L) {
	if (auto* s = Attached(L)) s->Detach();
	return 0;
}
int LScreens(lua_State* L) {
	auto* s = Attached(L);
	lua_newtable(L);
	int n = 0;
	if (s != nullptr) for (const auto& [name, screen]: s->screens) {
		lua_pushlstring(L, name.data(), name.size());
		lua_rawseti(L, -2, ++n);   // DESIGN: the table is under the name
	}
	return 1;
}
int LEnter(lua_State* L) {
	if (auto* s = Attached(L)) s->Enter(Text(L, 1), Read(L, 2));   // DESIGN: (name, profile)
	return 0;
}
int LLeave(lua_State* L) {
	if (auto* s = Attached(L)) s->Leave();
	return 0;
}
int LUpdate(lua_State* L) {
	auto* s = Attached(L);
	if (s == nullptr) return 0;
	const float dt = static_cast<float>(luaL_optnumber(L, 1, 0));
	s->host->Tick(dt);
	if (s->current != nullptr) s->current->Update(dt);
	return 0;
}
int LKey(lua_State* L) {
	auto* s = Attached(L);
	const int key = static_cast<int>(luaL_optnumber(L, 1, 0));
	const bool shift = lua_toboolean(L, 2) != 0;   // DESIGN: (key, shift)
	lua_pushboolean(L, s != nullptr && (s->host->DialogKey(key) || (s->current != nullptr && s->current->Key(key, shift))));
	return 1;
}
int LCall(lua_State* L) {
	auto* s = Attached(L);
	auto* screen = s == nullptr ? nullptr : s->Find(Text(L, 1));
	if (screen == nullptr) return 0;
	std::vector<Value> args;
	for (int i = 3; i <= lua_gettop(L); ++i) args.push_back(Read(L, i));   // DESIGN: (screen, access, arguments)
	const auto results = screen->Call(Text(L, 2), args);                  // DESIGN: the access's name
	lua_settop(L, 0);
	for (const auto& r: results) Push(L, r);
	return static_cast<int>(results.size());
}
int LLobby(lua_State* L) {
	auto* s = Attached(L);
	if (s == nullptr) return 0;
	s->host->lobbyClass = Text(L, 1);
	s->host->lobbyBadge = Text(L, 2);   // DESIGN: (class, badge, text)
	s->host->lobbyText = Text(L, 3);    // DESIGN: (class, badge, text)
	return 0;
}
int LOutside(lua_State* L) {
	auto* s = Attached(L);
	if (s != nullptr && lua_istable(L, 1)) s->host->outside = Read(L, 1);
	return 0;
}
int LProfile(lua_State* L) {
	auto* s = Attached(L);
	if (s != nullptr && lua_istable(L, 1)) s->host->profile = Read(L, 1);
	return 0;
}
int LBlur(lua_State* L) {
	if (auto* s = Attached(L)) s->host->BlurText();
	return 0;
}
int LTake(lua_State* L) {
	auto* s = Attached(L);
	if (s == nullptr) return 0;
	const auto asks = s->host->Take();
	if (asks.empty()) return 0;
	lua_newtable(L);
	int n = 0;
	for (const auto& ask: asks) {
		Value row = Value::Table();
		row.Set(Value(1), Value(ask.what));
		int i = 1;
		for (const auto& a: ask.args) row.Set(Value(++i), a);
		Push(L, row);
		lua_rawseti(L, -2, ++n);   // DESIGN: the list is under the row
	}
	return 1;
}

void FrontSystem::PushLua(lua_State* L) {
	LuaPushNamedCFunc(L, "Attach", LAttach);
	LuaPushNamedCFunc(L, "Detach", LDetach);
	LuaPushNamedCFunc(L, "Screens", LScreens);
	LuaPushNamedCFunc(L, "Enter", LEnter);
	LuaPushNamedCFunc(L, "Leave", LLeave);
	LuaPushNamedCFunc(L, "Update", LUpdate);
	LuaPushNamedCFunc(L, "Key", LKey);
	LuaPushNamedCFunc(L, "Call", LCall);
	LuaPushNamedCFunc(L, "Lobby", LLobby);
	LuaPushNamedCFunc(L, "Outside", LOutside);
	LuaPushNamedCFunc(L, "Profile", LProfile);
	LuaPushNamedCFunc(L, "Blur", LBlur);
	LuaPushNamedCFunc(L, "Take", LTake);
}

} // namespace

KT1_REGISTER_SYSTEM(Front, 8200, FrontSystem)

} // namespace KT1
