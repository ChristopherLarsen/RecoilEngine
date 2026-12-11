/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The window close asks first (code/LuaUI/Widgets/hud_quit.lua; UI-SPEC UIA-101): the engine asks LuaUI before a close request quits
// (AllowQuit). A dialog is opened, the HUD's in a match, else the front end's; Yes quits for good. A second request while it is
// open is held too. With no dialog to show the quit goes on.

#include "InputActions.h"

#include "Game/KT1/Host/HudDriver.h"
#include "Game/KT1/Host/HudKit.h"
#include "Game/KT1/UI/HudHost/HudCoreState.h"
#include "Game/KT1/UI/HudHost/HudProfile.h"
#include "Lua/LuaHandle.h"

namespace KT1::InputActions {
namespace {

constexpr const char* QUESTION = "Quit the game?";        // PLACEHOLDER wording

struct Quit { int wg = LUA_NOREF, asked = 0; bool asking = false; };   // asked: dialogs opened, for the checks
Quit quit;

// WG.<owner>[.<field>] on the top, nil when there is none
void Push(lua_State* L, const char* owner, const char* field = nullptr) {
	HudCore::Ref(L, quit.wg);
	lua_getfield(L, -1, owner);
	lua_remove(L, -2);                                    // DESIGN: WG
	if (field == nullptr) return;
	if (lua_istable(L, -1)) lua_getfield(L, -1, field);
	else lua_pushnil(L);
	lua_remove(L, -2);                                    // DESIGN: the owner
}
int LYes(lua_State* L) {
	quit.asking = false;
	HudKit::Panel::RunCommand("quitforce");
	return 0;
}
bool Asks(lua_State* L) {                                 // the function that asks on the top; true: the HUD's
	Push(L, "hud");
	const bool hud = lua_toboolean(L, -1) != 0;
	lua_pop(L, 1);
	if (hud) {
		Push(L, "hudConfirm", "Ask");
		if (lua_isfunction(L, -1)) return true;
		lua_pop(L, 1);
	}
	Push(L, "fe", "Confirm");
	return false;
}
int LAllowQuit(lua_State* L) {
	lua_settop(L, 0);
	if (HudProfile::Flag("quickexit")) {                  // the player turned the question off
		lua_pushboolean(L, true);
		return 1;
	}
	if (!quit.asking) {
		const bool hud = Asks(L);
		if (!lua_isfunction(L, -1)) {
			lua_pushboolean(L, true);
			return 1;
		}
		quit.asking = true;
		++quit.asked;
		if (!hud) lua_pushliteral(L, "Quit");             // PLACEHOLDER wording
		lua_pushstring(L, QUESTION);
		if (!hud) lua_pushliteral(L, "Quit");             // PLACEHOLDER wording
		lua_pushcfunction(L, LYes);
		lua_call(L, hud ? 2 : 4, 0);                      // DESIGN: question, yes; or title, question, button, yes
	}
	lua_pushboolean(L, false);
	return 1;
}
bool Open(lua_State* L) {
	Push(L, "hudConfirm", "Open");
	if (lua_isfunction(L, -1)) lua_call(L, 0, 1);
	if (lua_toboolean(L, -1) != 0) return true;
	lua_settop(L, 0);
	lua_pushliteral(L, "dialog");
	return HudDriver::Send(L, "FrontMenu", "state", 1) > 1 && lua_toboolean(L, -1) != 0;   // DESIGN: the handled flag and the answer
}
int LUpdate(lua_State* L) {                               // closed with No or Esc: the next request asks again
	lua_settop(L, 0);
	if (quit.asking && !Open(L)) quit.asking = false;
	return 0;
}
int LAsking(lua_State* L) {
	lua_pushboolean(L, quit.asking);
	return 1;
}
int LAsked(lua_State* L) {
	lua_pushinteger(L, quit.asked);
	return 1;
}

} // namespace

int LQuit(lua_State* L) {
	lua_settop(L, 2);                                     // DESIGN: WG, Spring
	if (CLuaHandle::GetHandleSynced(L) || !lua_istable(L, 1)) return 0;
	quit = {};
	lua_pushvalue(L, 1);
	quit.wg = luaL_ref(L, LUA_REGISTRYINDEX);
	HudCore::PushTable(L, {{"Asking", LAsking}, {"Asked", LAsked}});
	lua_setfield(L, 1, "quitConfirm");
	HudCore::PushTable(L, {{"AllowQuit", LAllowQuit}, {"Update", LUpdate}});
	Name(L, "Quit confirm", "engine/InputQuit", 0);
	return 1;
}

} // namespace KT1::InputActions
