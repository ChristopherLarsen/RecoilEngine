/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "Game/KT1/Core/HudQuick/Actions.h"
#include "Game/KT1/KT1Register.h"
#include "Game/KT1/KT1Registry.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"
#include "Rml/Backends/RmlUi_Backend.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1 {
namespace {

namespace Quick = Core::HudQuick;
constexpr char NAME[] = "HudQuick";

bool Active(lua_State* L) {
	if (CLuaHandle::GetHandleSynced(L)) return false;
	auto* ui = RmlGui::GetLuaState();
	if (ui == nullptr || CLuaHandle::GetHandle(L) != CLuaHandle::GetHandle(ui)) return false;
	const auto* rule = Registry::Get().Find(NAME);
	return rule != nullptr && rule->Enabled() && rule->SwitchMode() == Rule::Mode::On;
}

int LReady(lua_State* L) {
	lua_pushboolean(L, Active(L));
	return 1;
}

// Widget arrays are dense and ordered. Holes stop the same walk as ipairs.
template<class Visit>
void VisitArray(lua_State* L, int table, Visit visit) {
	for (int i = 1;; ++i) {
		lua_rawgeti(L, table, i);
		if (lua_isnil(L, -1)) {
			lua_pop(L, 1);
			return;
		}
		visit(i);
		lua_pop(L, 1);
	}
}

int LClick(lua_State* L) {
	if (!Active(L)) return 0;
	luaL_checktype(L, 1, LUA_TTABLE);
	const int after = luaL_checkinteger(L, 2);
	const auto button = lua_toboolean(L, 3) ? Quick::Button::Left
		: lua_toboolean(L, 4) ? Quick::Button::Right : Quick::Button::Middle;
	Quick::Cursor cursor;
	VisitArray(L, 1, [&](int) {
		const int unit = luaL_checkinteger(L, -1);
		cursor.Consider(unit, unit, after);
	});
	if (!cursor.First()) return 0;
	const auto plan = Quick::Click(cursor, button, lua_toboolean(L, 5), lua_toboolean(L, 6),
		lua_toboolean(L, 7), lua_toboolean(L, 8));
	if (!plan) return 0;
	lua_pushinteger(L, plan->focus);
	lua_pushboolean(L, plan->advance);
	lua_pushboolean(L, plan->all);
	lua_pushboolean(L, plan->zoom);
	lua_pushboolean(L, plan->screen);
	return 5;
}

int LCreation(lua_State* L) {
	if (!Active(L)) return 0;
	luaL_checktype(L, 1, LUA_TTABLE);
	const int after = luaL_checkinteger(L, 2);
	Quick::Cursor cursor;
	VisitArray(L, 1, [&](int i) { cursor.Consider(i, luaL_checkinteger(L, -1), after); });
	if (!cursor.First()) return 0;
	const int index = cursor.Next();
	lua_rawgeti(L, 1, index);
	const int selected = luaL_checkinteger(L, -1);
	lua_pop(L, 1);
	int left = 0;
	VisitArray(L, 1, [&](int) { if (luaL_checkinteger(L, -1) > selected) ++left; });
	lua_pushinteger(L, index);
	lua_pushinteger(L, selected);
	lua_pushinteger(L, left);
	return 3;
}

int LNearest(lua_State* L) {
	if (!Active(L)) return 0;
	luaL_checktype(L, 1, LUA_TTABLE);
	Quick::RankedChoice best;
	VisitArray(L, 1, [&](int i) { best.Consider(i, -luaL_checknumber(L, -1)); });
	if (!best.best) return 0;
	lua_pushinteger(L, *best.best);
	return 1;
}

int LFace(lua_State* L) {
	if (!Active(L)) return 0;
	luaL_checktype(L, 1, LUA_TTABLE);
	const bool factory = lua_toboolean(L, 2);
	if (factory) {
		luaL_checktype(L, 3, LUA_TTABLE);
		luaL_checktype(L, 4, LUA_TTABLE);
	}
	Quick::RankedChoice best;
	VisitArray(L, 1, [&](int i) {
		const float tier = luaL_checknumber(L, -1);
		float priority = tier;
		if (factory) {
			lua_rawgeti(L, 3, i);
			const auto domain = luaL_checkstring(L, -1);
			lua_rawgeti(L, 4, i);
			priority = Quick::FacePriority(tier, domain, lua_toboolean(L, -1), true);
			lua_pop(L, 2);
		}
		best.Consider(i, priority);
	});
	if (!best.best) return 0;
	lua_pushinteger(L, *best.best);
	return 1;
}

int LPlace(lua_State* L) {
	if (!Active(L)) return 0;
	const auto result = Quick::Place(luaL_checknumber(L, 1), luaL_checknumber(L, 2),
		luaL_checknumber(L, 3), luaL_checknumber(L, 4), luaL_checkinteger(L, 5));
	lua_pushnumber(L, result.top);
	lua_pushnumber(L, result.fit);
	return 2;
}

class HudQuick final : public Rule {
public:
	HudQuick() : Rule(Info()) {}
	static RuleInfo Info() {
		RuleInfo info{NAME, 1, false, "LuaUI/Widgets/hud_quick.lua (actions and placement)", false};
		info.persist = Core::Registry::Persist::Stateless;
		return info;
	}

	void PushLua(lua_State* L) override {
		LuaPushNamedCFunc(L, "Ready", LReady);
		LuaPushNamedCFunc(L, "Click", LClick);
		LuaPushNamedCFunc(L, "Creation", LCreation);
		LuaPushNamedCFunc(L, "Nearest", LNearest);
		LuaPushNamedCFunc(L, "Face", LFace);
		LuaPushNamedCFunc(L, "Place", LPlace);
	}
};

} // namespace

KT1_REGISTER_SYSTEM(HudQuick, 8022, HudQuick)
} // namespace KT1
