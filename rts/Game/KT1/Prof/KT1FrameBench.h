/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FrameBench: the frame benchmark's tools (game-build docs/perf/FRAME-BENCH-PLAN.md, section 4). Measuring only, off by
// default, trial engines only. Unsynced: it reads the simulation and never writes to it.
// Setting KT1FrameBench, a sum: 1 frame report, 2 frame ledger, 4 GPU clock, 8 waste count, 16 stack samples.
// Every 10 s of a match the log gets a line [KT1Rate]: full pictures, extra ones and those that move the camera, average/slowest 5%.
// Rows go to kt1-frames.txt.gz in the write folder, from a thread of their own. All times are microseconds on one clock; the log line
// "[KT1Bench] clock=<us>" ties it to the log's own [t=]. tools/perf/frame_report.py reads both.

#ifndef KT1_FRAMEBENCH_H
#define KT1_FRAMEBENCH_H

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>

namespace KT1::FrameBench {
	using Clock = std::chrono::steady_clock;
	enum Want { Report = 1, Ledger = 2, Gpu = 4, Waste = 8, Stacks = 16 };
	inline int wants = 0;                       // set once by the first LoopStart, before a match runs
	inline bool Wants(int what) { return (wants & what) != 0; }

	int64_t Us(Clock::time_point t);
	inline int64_t Now() { return Us(Clock::now()); }

	void LoopStart();                           // the main loop's top: what the player does is read next
	void NetBegin();                            // ClientReadNet, with the steps it runs
	void NetEnd();
	void ReadEnds(char why, float limitMs);     // why it took no further step: e no packet, q its share of steps, t its time, y one step a picture, o other
	void StepBegin();
	void StepEnd(int frame);
	void Shown();                               // right after the swap
	void PictureEnd();                          // after it, with every timer of the picture closed
	void Extra(char kind, int tick, Clock::time_point sampled, Clock::time_point shown, float ageMs);   // the display thread's pictures
	void Camera(char who, Clock::time_point shown, float x, float y, float z, float fov);   // where it stood in that picture; fov 0: the last full one's
	void OrderSent();
	void OrderSeen(const uint8_t* packet, size_t length);
	void Row(const std::string& row);           // any thread; without the line's end
	void Stop();

	// waste count: only on the pictures that count (every 30th) and the one before each
	bool Counting();
	// count 0 first, with the whole of the data; then once for each part that is sent
	void Upload(const char* what, const void* data, size_t offset, size_t count, size_t size, size_t total);
	void PanelReuse(bool reused);
	void PaintCall(const char* panel);
	void Paint(const char* panel, const void* data, size_t bytes);   // one drawing call of the interface, by what decides its look
	template<typename... T> void PaintOf(const char* panel, const T&... parts) { if (Counting()) {
		PaintCall(panel);
		(Paint(panel, &parts, sizeof(parts)), ...);
	} }
}

#endif
