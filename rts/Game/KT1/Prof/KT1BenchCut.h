/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BenchCut: work the frame benchmark leaves out while it measures what that work costs (game-build docs/perf/FRAME-BENCH-PLAN.md,
// stage 3). Trial engines only, and only while KT1FrameBench is on. Setting KT1BenchCut, a sum, read once a picture.
// Animation changes what the simulation does (it asks the camera), so never use it in a network match or for a replay.

#ifndef KT1_BENCHCUT_H
#define KT1_BENCHCUT_H

namespace KT1::BenchCut {
	enum Cut { Animation = 1, SoundSearch = 2, HalfShadows = 4, Bars = 8 };
	inline constexpr int EVERY = 4;            // DESIGN: a unit off the screen moves its pieces every 4th step
	inline int mask = 0;
	inline bool On(Cut c) { return (mask & c) != 0; }
}

#endif
