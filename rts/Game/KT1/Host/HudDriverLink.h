/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The driver's own parts (HudDriver.cpp, HudEffects.cpp): one panel in one LuaUI, and what both files call.

#ifndef KT1_HOST_HUD_DRIVER_LINK_H
#define KT1_HOST_HUD_DRIVER_LINK_H

#include "Game/KT1/KT1Registry.h"
#include "HudDriver.h"
#include "HudKit.h"
#include "lib/lua/include/LuaInclude.h"

namespace KT1::HudDriver {

constexpr int SPARE = 32;                        // DESIGN: Lua stack slots one call needs at most besides its arguments

struct Link {                                    // one panel in one LuaUI
	std::string name;
	HudKit::Entry entry;
	int wg = LUA_NOREF, spring = LUA_NOREF, data = LUA_NOREF, self = LUA_NOREF, step = LUA_NOREF, event = LUA_NOREF, release = LUA_NOREF;
	int onTake = LUA_NOREF, onRelease = LUA_NOREF;
	const HudKit::Door* stepDoor = nullptr;
	std::vector<const HudKit::Door*> late;               // waiting for the input layer
	bool active = false, answering = false;

	HudKit::Panel* Get() const { return static_cast<HudKit::Panel*>(Registry::Get().Find(name.c_str())); }
};

Link* Find(const std::string& name);
void Ref(lua_State* L, int ref);
void PushPath(lua_State* L, const Link& l, const std::string& path);   // a dotted path of WG, or of "Spring."
int Event(lua_State* L, Link& l, const char* name, int count);
// what a panel asks of other HUD parts that the driver answers itself ("WG.hudNative."); false: not one of these
bool Shared(lua_State* L, const Link& l, const std::string& path, const std::vector<HudKit::Value>& args);

} // namespace KT1::HudDriver

#endif
