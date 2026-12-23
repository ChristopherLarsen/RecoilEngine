/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// When a client's own thread serves the line to the server in the game's place. No engine include.

#ifndef KT1_CORE_HUD_SESSION_LINE_KEEPER_H
#define KT1_CORE_HUD_SESSION_LINE_KEEPER_H

#include <atomic>
#include <cstdint>
#include <thread>

namespace KT1::Core::HudSession {

constexpr int64_t GAME_HANGS_MS = 500;   // DESIGN: well under SILENT_S; above it the game has skipped several frames

constexpr bool KeepsLine(int64_t sinceGameMs) { return sinceGameMs >= GAME_HANGS_MS; }

class LineKeeper {
public:
	LineKeeper() = default;
	LineKeeper(const LineKeeper&) = delete;
	LineKeeper& operator=(const LineKeeper&) = delete;
	~LineKeeper() { Stop(); }

	void GameServed(int64_t nowMs) { gameMs = nowMs; }   // the game served the line itself
	// make: turns a function into a running std::thread, which calls Run
	template<class Make> void Start(int64_t nowMs, Make make) {
		if (thread.joinable()) return;
		gameMs = nowMs;
		keeps = true;
		thread = make();
	}
	// the thread's loop. now: ms; serve: updates the line; rest: waits between two looks
	template<class Now, class Serve, class Rest> void Run(Now now, Serve serve, Rest rest) {
		while (keeps) {
			if (KeepsLine(now() - gameMs)) serve();
			rest();
		}
	}
	// The game is dead (a crash dialog): the line goes quiet. Only a flag, since the crashed game may hold any lock, or be in serve
	void GiveUp() noexcept { keeps = false; }
	// After it nobody but the caller touches the line. Not with a lock that serve takes
	void Stop() {
		keeps = false;
		if (thread.joinable()) thread.join();
	}

private:
	std::atomic<bool> keeps{false};
	std::atomic<int64_t> gameMs{0};
	std::thread thread;
};

} // namespace KT1::Core::HudSession

#endif
