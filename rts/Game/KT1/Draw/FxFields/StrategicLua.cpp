/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 StrategicFx: Spring.KT1.StrategicFx, the HUD bridge's calls.

#include "Game/KT1/Draw/FxFields/StrategicSystem.h"

#include <algorithm>
#include <cmath>

#include "Game/KT1/KT1Registry.h"
#include "Lua/LuaHandle.h"
#include "Lua/LuaUtils.h"

namespace KT1::FxFields {

// ---------------------------------------------------------------- Lua

namespace {

StrategicRule* Rule0() {
	auto* r = static_cast<StrategicRule*>(Registry::Get().Find("StrategicFx"));
	return r != nullptr && r->Enabled() ? r : nullptr;
}

int LSetReduceMotion(lua_State* L) {
	if (StrategicRule* r = Rule0(); r != nullptr) r->reduceMotion = lua_toboolean(L, 1) != 0;
	return 0;
}

int LNoBlast(lua_State* L) {
	StrategicRule* r = Rule0();
	lua_pushboolean(L, r != nullptr && r->NoBlast(luaL_checkint(L, 1)));
	return 1;
}

void Text(lua_State* L, const char* key, const std::string& value) {
	lua_pushlstring(L, value.data(), value.size());
	lua_setfield(L, -2, key);   // DESIGN: under the value
}
void Num(lua_State* L, const char* key, float value) {
	lua_pushnumber(L, value);
	lua_setfield(L, -2, key);   // DESIGN: under the value
}

// warnings { { kind, text, sound, pings = { { x, z } .. } } .. }, sounds { { variant, x, y, z, onscreen, def, team } .. }; emptied
int LTake(lua_State* L) {
	StrategicRule* r = Rule0();
	if (r == nullptr) return 0;
	lua_newtable(L);
	int n = 0;
	for (const Announcement& a: r->announcements) {
		lua_newtable(L);
		Text(L, "kind", a.kind);
		Text(L, "text", a.warning.text);
		Text(L, "sound", a.warning.sound);
		lua_newtable(L);
		for (int i = 0; i < a.pingCount; ++i) {
			lua_newtable(L);
			Num(L, "x", a.pings[i].x);
			Num(L, "z", a.pings[i].z);
			lua_rawseti(L, -2, i + 1);   // DESIGN: under the value
		}
		lua_setfield(L, -2, "pings");    // DESIGN
		lua_rawseti(L, -2, ++n);         // DESIGN
	}
	r->announcements.clear();
	lua_newtable(L);
	n = 0;
	for (const BlastSound& s: r->sounds) {
		lua_newtable(L);
		Text(L, "variant", s.variant);
		Num(L, "x", s.at.x);
		Num(L, "y", s.at.y);
		Num(L, "z", s.at.z);
		lua_pushboolean(L, s.onScreen);
		lua_setfield(L, -2, "onscreen");   // DESIGN
		if (s.defId >= 0) {
			Num(L, "def", static_cast<float>(s.defId));
			Num(L, "team", static_cast<float>(s.team));
		}
		lua_rawseti(L, -2, ++n);           // DESIGN
	}
	r->sounds.clear();
	return 2;   // DESIGN: the two lists
}

} // namespace

void StrategicRule::PushLua(lua_State* L) {
	if (CLuaHandle::GetHandleSynced(L)) return;
	LuaPushRawNamedCFunc(L, "SetReduceMotion", LSetReduceMotion);
	LuaPushRawNamedCFunc(L, "NoBlast", LNoBlast);
	LuaPushRawNamedCFunc(L, "Take", LTake);
}

} // namespace KT1::FxFields
