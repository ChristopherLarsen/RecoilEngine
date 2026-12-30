/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FrameBench: the graphics card's time for every drawing pass of every picture (setting KT1FrameBench, 4). Each thread that draws has
// a clock of its own, for queries belong to one context. A result is read once it is there; the game never waits for one.
// Rows: "N <who> <id> <pass>", "G <who> <picture> <id>,<start>,<us>,<depth> ..." on the card's clock, "K <who> <our us> <card us>" ties
// the two clocks, "GL <who> <n>" pictures not timed because too many were under way. who: m the main picture, x the extra ones, whose
// picture is the time it was shown.
#pragma once
#include <cstdint>

namespace KT1::GpuClock {
	void Begin(const char* pass);
	void End();
	void PictureEnd(char who, int64_t picture);
	void Free();                       // with the thread's context still current
}
