/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "LuaGuard.h"

#include "Game/KT1/Core/LuaGuard/LuaGuardCore.h"
#include "lib/lua/include/LuaUser.h" // spring_lua_alloc_get_stats
#include "System/Log/ILog.h"

#include <atomic>
#include <mutex>
#include <string>

namespace KT1::LuaGuard {
namespace {
std::atomic<bool> open{false};
std::mutex lock;
Core::LuaGuard::Counter counter;
bool logged = false;
}

void MatchStart(bool luaWanted) {
	std::lock_guard<std::mutex> g(lock);
	counter.Start(luaWanted);
	logged = false;
	open = counter.Open();
}

void Call(const char* handle, const char* callin) {
	if (!open.load(std::memory_order_relaxed)) return;
	std::lock_guard<std::mutex> g(lock);
	if (counter.Hit(handle ? handle : "?", callin ? callin : "?"))
		LOG("[LUAGUARD] call %s:%s", handle ? handle : "?", callin ? callin : "?");
}

void Parse(const char* file) { Call("LuaParser", file); }

void MatchEnd() {
	std::lock_guard<std::mutex> g(lock);
	open = false;
	if (logged || !counter.Started()) return;
	const bool wasOpen = counter.Open();
	counter.Over();
	logged = true;
	for (const auto& [key, n]: counter.Sites())
		LOG("[LUAGUARD] site %s %llu", key.c_str(), (unsigned long long) n);
	SLuaAllocState st = {{0}, {0}, {0}, {0}};
	spring_lua_alloc_get_stats(&st);
	LOG("[LUAGUARD] calls=%llu states=%llu", (unsigned long long) counter.Calls(), (unsigned long long) st.numLuaStates.load());
	if (!wasOpen) LOG("[LUAGUARD] not counted: the match wants Lua ([LUARUN] dev|test)");
}

void Reset() {
	std::lock_guard<std::mutex> g(lock);
	open = false;
	counter.Reset();
	logged = false;
}

} // namespace KT1::LuaGuard
