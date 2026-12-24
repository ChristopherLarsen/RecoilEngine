/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Rally core (LUA-FREE S15): factory guard on a factory (REQ FAC-002 v5 R9, R10) - the decisions of
// LuaRules/Gadgets/fac_guard.lua: AllowCommand's answer, the target's waiting entries, and the assist record's step each
// look (GameFrame every LOOK_S seconds). Pure; the rule reads the queues and gives the orders. No engine include.

#ifndef KT1_CORE_RALLY_FACTORY_GUARD_H
#define KT1_CORE_RALLY_FACTORY_GUARD_H

#include <cstdint>
#include <span>
#include <vector>

#include "RallyCore.h"

namespace KT1::Core::Rally {

// fac_guard.lua AllowCommand: Pass (true), Refuse (false: R9) or Assist (true, and the record starts: R10)
enum class GuardAllow : uint8_t { Pass, Refuse, Assist };
struct GuardFacts {
	bool guard = false;            // cmdID == CMD.GUARD
	bool orderedFactory = false;
	bool hasTarget = false;        // params[1] is a valid unit
	bool targetFactory = false;
	bool targetSelf = false;
	bool fromLua = false;
};
GuardAllow AllowGuard(const GuardFacts& f);

// the first-start delay in frames: floor(ASSIST_START_S * FPS + 0.5) (fac_gap_values.lua ASSIST_START_S, default 0.5)
int32_t StartFrames(Num assistStartS, int32_t fps);
int32_t LookFrames();   // LOOK_S in steps

// fac_guard.lua Waiting(b): the target's build entries (negative command ids) without the item it is building
void Waiting(std::span<const int32_t> queueCmds, bool building, std::vector<int32_t>& out);

// 10-091: factory build commands are negative ids. Leave unsupported jobs on the lead's queue.
template<class Options>
int32_t FirstBuildable(std::span<const int32_t> waiting, const Options& options) {
	for (const int32_t cmd : waiting)
		if (cmd < 0 && options.find(cmd) != options.end()) return cmd;
	return 0;
}

// What a factory has for its helpers: its waiting items, or the one item a repeating factory loops on while it makes it
// (that one is copied, not taken). A helper's own single job, given to it by its lead, is not a loop.
struct SpareItems {
	std::vector<int32_t> cmds;
	bool copyRunning = false;
};
SpareItems SpareOf(std::span<const int32_t> queueCmds, bool building, bool repeat, bool assists);

// A type can occur on either side of another type, or already be in production.
// Remove the exact waiting item, never the last matching item or the running one.
template<class Queue>
int32_t WaitingTag(const Queue& queue, bool building, int32_t command) {
	for (const auto& order : queue) {
		if (order.GetID() >= 0) continue;
		if (building) { building = false; continue; }
		if (order.GetID() == command) return static_cast<int32_t>(order.GetTag());
	}
	return 0;
}

// DS-000133 (parity: the assist is the factory's own order, never its rally): a finished unit inherits every order the
// factory keeps for new units except the guard that is the factory's assist (`assistOf`; -1: it assists none). It leaves by
// the factory's exit and goes to the assisted factory's rally or rest point (FAC-002 v10 R10).
inline bool ProductInherits(bool guard, int32_t target, int32_t assistOf) {
	return !(guard && assistOf >= 0 && target == assistOf);
}

// fac_guard.lua assist[a]
struct AssistRecord {
	UnitId of = -1;
	int32_t at = 0;           // frame of the click
	bool waiting = false;     // s.wait
	int32_t n0 = 0;           // the target's queue length when the removal was asked
	int32_t def = 0;          // the build command taken
	int32_t waitAt = 0;
};
struct AssistFacts {
	bool alive = true;              // both factories valid and alive
	bool ownGuard = false;          // the guard on `of` is still in A's queue
	int32_t targetQueue = 0;        // #GetFactoryCommands(b)
	bool assistantBuilding = false;
	bool assistantHasBuild = false; // a build entry in A's own queue
	bool targetBuilding = false;
	int32_t firstWaiting = 0;       // Waiting(b)[1].id; 0: none
};
enum class AssistAct : uint8_t { None, Release, AskRemove, GiveAssistant, WaitExpired };
// one look at frame f; AskRemove: give `of` record.def with the right-click option; GiveAssistant: give A record.def
AssistAct AssistStep(AssistRecord& r, const AssistFacts& facts, int32_t f, int32_t startFrames);

} // namespace KT1::Core::Rally

#endif
