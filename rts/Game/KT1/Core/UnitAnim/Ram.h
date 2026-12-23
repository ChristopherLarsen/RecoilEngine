/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core: the extractor ram look of scripts/pm/ram.lua (owner 2026-11-06, T1-MEX-A; visual only), as a state
// machine the rule steps on the frames the Lua thread would wake (LUA-FREE S36). No engine include.
//
// The Lua thread: at Create the hot copies hide, the glows show and the ram seats; then, while the unit lives: under
// construction it sleeps 500 ms; else it lifts in 20 eased steps of 200 ms, strikes in 4 steps of 100 ms, and at the
// impact shows the hot copies, counts the cycle and sets the unit rules param "ram_impact_frame", hides them 150 ms later
// and holds 50 ms more. A Sleep of ms wakes floor(ms / 33) frames on (at least 1; base unit_script.lua at 30 Hz). The
// float maths follows the Lua's expression order (the engine Lua number is a float).
// Step writes the piece calls the Lua made, in its order; the adapter issues them (a missing piece is skipped there).

#ifndef KT1_CORE_UNITANIM_RAM_H
#define KT1_CORE_UNITANIM_RAM_H

#include <cmath>
#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Common/SyncMath.h"

namespace KT1::Core::UnitAnim {

enum RamPiece { RP_RAM, RP_RING_HOT, RP_BAND_HOT, RP_RING_GLOW, RP_BAND_GLOW };
constexpr int N_RAM_PIECE = 5;   // DESIGN: pieces the ram look names
enum RamOp { RO_SHOW, RO_HIDE, RO_MOVE_NOW, RO_MOVE, RO_IMPACT };
enum RamPhase { RH_IDLE, RH_LIFT, RH_STRIKE, RH_HOLD };   // the probe ram.phase: idle, lift, strike, hold
constexpr int N_RAM_PHASE = 4;   // DESIGN: number of phases
// where the thread is: at the loop top, before lift step k, before strike step k, in the flash, in the hold
enum RamAt { RA_TOP, RA_LIFT, RA_STRIKE, RA_FLASH, RA_PAUSE };
constexpr int N_RAM_AT = 5;   // DESIGN: number of thread positions

struct RamCall {
	RamOp op;
	RamPiece piece;
	float dest = 0;    // RO_MOVE, RO_MOVE_NOW: the y the piece goes to (elmos)
	float speed = 0;   // RO_MOVE: elmos per second
};

struct RamState {
	int32_t at = RA_TOP;    // RamAt
	int32_t k = 1;          // the next step of the lift or strike
	int32_t wakeAt = 0;     // the frame the thread wakes
	float prev = 0;         // the last commanded height
	// probes (pm/ram.lua X.pr)
	int32_t phase = RH_IDLE;
	float h = 0;
	int32_t cycles = 0;
	int32_t tLift = 0, tImpact = 0, tHotOn = 0, tHotOff = 0;
	bool hot = false;
};

namespace Ram {
	constexpr float LIFT = 7.72f;          // PARITY: pm/ram.lua LIFT, elmos (model report: 2.573 m at 3.0 elmos per metre)
	constexpr int LIFT_STEPS = 20;         // PARITY: pm/ram.lua LIFT_STEPS
	constexpr int LIFT_STEP_MS = 200;      // PARITY: pm/ram.lua LIFT_STEP_MS
	constexpr int STRIKE_STEPS = 4;        // PARITY: pm/ram.lua STRIKE_STEPS
	constexpr int STRIKE_STEP_MS = 100;    // PARITY: pm/ram.lua STRIKE_STEP_MS
	constexpr int FLASH_MS = 150;          // PARITY: pm/ram.lua FLASH_MS
	constexpr int PAUSE_MS = 200;          // PARITY: pm/ram.lua PAUSE_MS
	constexpr int BUILD_WAIT_MS = 500;     // PARITY: pm/ram.lua, the Sleep while under construction
	constexpr int MS_PER_S = 1000;         // DESIGN: milliseconds per second
	constexpr float PI = 3.14159265358979323846f;   // DESIGN: math constant (Lua math.pi, as a float)

	// base unit_script.lua Sleep: floor(ms / frameMs) frames, at least 1
	inline int SleepFrames(int ms, int frameMs) { const int n = ms / frameMs; return n <= 0 ? 1 : n; }

	inline void Hot(RamState& s, bool on, int frame, std::vector<RamCall>& out) {
		out.push_back({on ? RO_SHOW : RO_HIDE, RP_RING_HOT});
		out.push_back({on ? RO_SHOW : RO_HIDE, RP_BAND_HOT});
		s.hot = on;
		(on ? s.tHotOn : s.tHotOff) = frame;
	}

	// the thread from where it sleeps to its next Sleep, at frame f
	inline void Resume(RamState& s, int f, bool beingBuilt, int frameMs, std::vector<RamCall>& out) {
		switch (s.at) {
			case RA_TOP:
				if (beingBuilt) { s.wakeAt = f + SleepFrames(BUILD_WAIT_MS, frameMs); return; }
				s.phase = RH_LIFT; s.tLift = f;
				s.prev = 0; s.k = 1; s.at = RA_LIFT;
				[[fallthrough]];
			case RA_LIFT:
				if (s.k <= LIFT_STEPS) {
					const float h = LIFT * (1 - SyncMath::Cos(PI * s.k / LIFT_STEPS)) / 2;
					out.push_back({RO_MOVE, RP_RAM, h, (h - s.prev) / (float(LIFT_STEP_MS) / MS_PER_S)});
					s.prev = h; s.h = h; ++s.k;
					s.wakeAt = f + SleepFrames(LIFT_STEP_MS, frameMs);
					return;
				}
				s.phase = RH_STRIKE; s.k = 1; s.at = RA_STRIKE;
				[[fallthrough]];
			case RA_STRIKE:
				if (s.k <= STRIKE_STEPS) {
					const float u = float(s.k) / STRIKE_STEPS;
					const float h = LIFT * (1 - u * u);
					out.push_back({RO_MOVE, RP_RAM, h, (s.prev - h) / (float(STRIKE_STEP_MS) / MS_PER_S)});
					s.prev = h; s.h = h; ++s.k;
					s.wakeAt = f + SleepFrames(STRIKE_STEP_MS, frameMs);
					return;
				}
				s.phase = RH_HOLD; s.tImpact = f; ++s.cycles;   // the impact: seated, flash on, the rules param
				Hot(s, true, f, out);
				out.push_back({RO_IMPACT, RP_RAM});
				s.at = RA_FLASH;
				s.wakeAt = f + SleepFrames(FLASH_MS, frameMs);
				return;
			case RA_FLASH:
				Hot(s, false, f, out);
				s.at = RA_PAUSE;
				s.wakeAt = f + SleepFrames(PAUSE_MS - FLASH_MS, frameMs);
				return;
			case RA_PAUSE:
			default:
				s.at = RA_TOP;
				Resume(s, f, beingBuilt, frameMs, out);   // the loop top runs in the same wake
				return;
		}
	}

	// script.Create: the thread's first run (Ram.Start), at frame f
	inline void Start(RamState& s, int f, bool beingBuilt, int frameMs, std::vector<RamCall>& out) {
		s = RamState();
		Hot(s, false, f, out);
		out.push_back({RO_SHOW, RP_RING_GLOW});
		out.push_back({RO_SHOW, RP_BAND_GLOW});
		out.push_back({RO_MOVE_NOW, RP_RAM, 0});
		s.tHotOff = 0;
		Resume(s, f, beingBuilt, frameMs, out);
	}

	// one frame: the thread runs when its wake frame is due
	inline void Step(RamState& s, int f, bool beingBuilt, int frameMs, std::vector<RamCall>& out) {
		if (f >= s.wakeAt) Resume(s, f, beingBuilt, frameMs, out);
	}
} // namespace Ram

// what the saved game keeps of one unit's ram look: its piece numbers (-1: the model has none) and the thread
struct RamSaved {
	int32_t pieces[N_RAM_PIECE] = {-1, -1, -1, -1, -1};
	RamState s;
	bool orderedWake = false;   // a saved Lua unit-script wake ticket drives this record
};

} // namespace KT1::Core::UnitAnim

#endif
