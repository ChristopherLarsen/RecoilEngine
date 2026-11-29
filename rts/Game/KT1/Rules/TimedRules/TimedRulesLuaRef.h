/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 TimedRules: the synced Lua a Hooks() registry ref belongs to, as a save names it (LUA-FREE H06 part 2;
// TimedHooks::handle). A loaded game's synced Lua is the saved state restored, registry and refs included, in a new
// lua_State: the rule finds that state again by the handle it was made in.

#ifndef KT1_TIMED_RULES_LUA_REF_H
#define KT1_TIMED_RULES_LUA_REF_H

#include <cstdint>

struct lua_State;

namespace KT1::TimedRules {

uint8_t LuaHandleOf(lua_State* L);         // 1 LuaRules, 2 LuaGaia, 0 another
lua_State* SyncedLua(uint8_t handle);      // that handle's synced state now; nullptr: none

} // namespace KT1::TimedRules

#endif
