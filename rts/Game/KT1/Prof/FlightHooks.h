/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 flight recorder (setting KT1FlightRecorder, 0 for players): what the engine is about to do, for a run that takes the
// machine down with it. This header is all a hook needs: with the recorder off a hook reads one flag. It only takes notes: no
// hook gives anything back to the game. The files are written by Prof/FlightRecorder.cpp.

#ifndef KT1_FLIGHT_HOOKS_H
#define KT1_FLIGHT_HOOKS_H

#include "FreezeHooks.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>

namespace KT1::Flight {

inline constexpr int OFF = 0, STAGES = 1, FULL_LOG = 2, DRIVER = 3;   // each level has all of the one before
inline constexpr int NO_NUMBER = -1;
inline constexpr size_t BIG_ORDER = 100;                             // DESIGN: units in one order from which it is a big one

inline std::atomic<int> level{OFF};
inline std::atomic<const char*> lastBegun{""}, lastDraw{""};         // names that live as long as the process
inline std::atomic<int> step{NO_NUMBER}, units{0};
inline std::atomic<uint32_t> pictures{0}, lastUs{0}, worstUs{0};
inline std::atomic<bool> stepSeen{false}, pictureSeen{false}, orderSeen{false};
inline void (*stageHook)(const char* kind, const char* what, int number, bool wait) = nullptr;

inline bool On() { return level.load(std::memory_order_relaxed) != OFF; }

// begins now: the line is on the drive before this returns, on the main and the loading thread. Any other thread never waits
inline void Stage(const char* kind, const char* what = "", int number = NO_NUMBER) {
	Freeze::Note(kind, what);
	if (On() && stageHook != nullptr) stageHook(kind, what, number, true);
}

// one of very many (a model, a texture): no thread waits, the line is on the drive a moment later
inline void Item(const char* kind, const char* what, int number = NO_NUMBER) {
	Freeze::Note(kind, what);
	if (On() && stageHook != nullptr) stageHook(kind, what, number, false);
}

// a part that begins in every picture or step: only its name is kept, for the line each second
inline void Begin(const char* name) {
	if (!On()) return;
	lastBegun.store(name, std::memory_order_relaxed);
	if (std::strstr(name, "Draw") != nullptr) lastDraw.store(name, std::memory_order_relaxed);
}

inline void NewMatch() {
	stepSeen = false;
	pictureSeen = false;
	orderSeen = false;
}

// main thread, as a picture of the match begins
inline void Picture(int frame, int alive) {
	using Clock = std::chrono::steady_clock;
	if (!On()) return;
	static Clock::time_point before;
	const Clock::time_point now = Clock::now();
	if (!pictureSeen.exchange(true)) {
		Stage("first picture");
	} else {
		const auto us = static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::microseconds>(now - before).count());
		lastUs = us;
		if (us > worstUs) worstUs = us;
	}
	before = now;
	step = frame;
	units = alive;
	++pictures;
}

inline void Step(int frame) {
	if (!On()) return;
	step = frame;
	if (!stepSeen.exchange(true)) Stage("first step", "", frame);
}

inline void Order(size_t count) {
	if (On() && count >= BIG_ORDER && !orderSeen.exchange(true)) Stage("first big order", "units", static_cast<int>(count));
}

} // namespace KT1::Flight

#endif
