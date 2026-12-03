/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Host: development builds only. Spring.KT1.WatchPasses(fn) tells synced Lua of the passes the engine runs (PassHost.h), as a
// wrapper round the pass gadgets' calls did: fn("before" | "after", pass, call-in, { answers }, arguments...). A pass whose name
// and call-in no watcher named with Spring.KT1.WatchPass(pass, call-in) is run without it. A watcher only looks: what it returns is
// not read.
// LUA: reads nothing of the simulation itself; the arguments and answers of the pass are copied into the LuaRules state.

#ifndef KT1_HOST_PASS_WATCH_H
#define KT1_HOST_PASS_WATCH_H

#include <string>

struct lua_State;

namespace KT1::PassWatch {

void PushLua(lua_State* L);   // the two functions, into Spring.KT1
bool Watched(const std::string& pass, const char* callin);
// the values from stack places first to last of `from` are the arguments; answersFrom to answersTo the pass's (none: from > to)
void Tell(bool before, const std::string& pass, const char* callin, lua_State* from, int first, int last, int answersFrom, int answersTo);

} // namespace KT1::PassWatch

#endif
