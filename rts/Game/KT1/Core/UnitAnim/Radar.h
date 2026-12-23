/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core: the radar tower deploy, sweep and stow of scripts/pm/radar.lua (owner 2026-11-06, T1-RADAR-A rig
// revision 2; visual only), as a state machine the rule steps where the Lua thread would wake (LUA-FREE S36). No engine
// include.
//
// The Lua thread, while the unit lives: active (built, switched on, upkeep paid) and not yet deployed: mast1..3 rise one
// after the other (Move, WaitForMove), the petals open 1..6 (21 eased steps a petal, one frame each, the hinge rotation set
// as three Euler angles), then spin1 spins. Not active and not stowed: the spin stops and turns forward (WaitForTurn), the
// petals close 6..1, the masts retract 3..1. Then it sleeps 100 ms and looks again. A Sleep of ms wakes floor(ms / 33)
// frames on (at least 1); a WaitFor wakes in the frame the piece stops (the adapter tells: MoveDone / TurnDone). Step
// writes the piece calls the Lua made, in its order. The float maths follows the Lua's expression order.

#ifndef KT1_CORE_UNITANIM_RADAR_H
#define KT1_CORE_UNITANIM_RADAR_H

#include <cmath>
#include <cstdint>
#include <vector>

#include "Game/KT1/Core/Common/SyncMath.h"

namespace KT1::Core::UnitAnim {

constexpr int N_RADAR_MAST = 3;    // DESIGN: mast1..mast3
constexpr int N_RADAR_PETAL = 6;   // DESIGN: petal1..petal6
// piece slots: masts 0..2, spin 3, petals 4..9
constexpr int RD_SPIN = N_RADAR_MAST;                          // DESIGN: slot of spin1
constexpr int RD_PETAL0 = N_RADAR_MAST + 1;                    // DESIGN: slot of petal1
constexpr int N_RADAR_PIECE = N_RADAR_MAST + 1 + N_RADAR_PETAL;   // DESIGN: pieces the radar look names

enum RadarOp { DO_MOVE, DO_TURN_NOW, DO_TURN, DO_SPIN, DO_STOP_SPIN };
enum RadarPhase { DP_STOWED, DP_DEPLOYING, DP_DEPLOYED, DP_STOWING };   // the probe radar.phase
constexpr int N_RADAR_PHASE = 4;   // DESIGN: number of phases
// where the thread waits
enum RadarAt {
	DA_TOP,           // the loop head
	DA_SLEEP,         // in the loop's Sleep(100)
	DA_MAST_UP,       // WaitForMove of a rising mast
	DA_PETAL_OPEN,    // between the steps of an opening petal
	DA_FWD,           // WaitForTurn of the spin going forward
	DA_PETAL_CLOSE,   // between the steps of a closing petal
	DA_MAST_DOWN,     // WaitForMove of a retracting mast
	DA_STOW,          // not a wait: on with the stow loops (inside Resume only)
};
constexpr int N_RADAR_AT = 8;   // DESIGN: number of thread positions
enum RadarWait { DW_SLEEP, DW_MOVE, DW_TURN };

struct RadarCall {
	RadarOp op;
	int32_t slot;
	int32_t axis = 1;   // DESIGN: the engine's y axis (0 x, 1 y, 2 z)
	float a = 0;        // DO_MOVE, DO_TURN, DO_TURN_NOW: the destination; DO_SPIN: the speed
	float speed = 0;    // DO_MOVE, DO_TURN: per second
};

struct RadarState {
	int32_t at = DA_TOP;
	int32_t wait = DW_SLEEP;
	int32_t wakeAt = 0;     // DW_SLEEP: the frame the thread wakes
	int32_t waitSlot = 0;   // DW_MOVE, DW_TURN: the piece it waits on
	int32_t k = 1;          // the next step of a petal
	int32_t petal = 0;      // the petal in motion (0-based)
	int32_t masts = 0, petals = 0;
	bool sweeping = false;
	bool open[N_RADAR_PETAL] = {false, false, false, false, false, false};
	// probes (pm/radar.lua X.pr): phase and the game frame of each step
	int32_t phase = DP_STOWED;
	int32_t tDeploy = 0, tMasts = 0, tPetals = 0, tSweep = 0, tStow = 0, tFwd = 0, tClosed = 0, tStowed = 0;
};

namespace Radar {
	constexpr float M2E = 3.0f;                 // PARITY: pm/radar.lua M2E, elmos per metre (model report)
	constexpr float RISE = 0.42f * M2E;         // PARITY: pm/radar.lua RISE, one mast stage (elmos)
	constexpr float RISE_S = 0.7f;              // PARITY: pm/radar.lua RISE_S, seconds a stage
	constexpr float SWEEP_DPS = 60;             // PARITY: pm/radar.lua SWEEP_DPS, 6 s a turn
	constexpr float FWD_DPS = 90;               // PARITY: pm/radar.lua FWD_DPS
	constexpr float PETAL_S = 0.7f;             // PARITY: pm/radar.lua PETAL_S, seconds a petal
	constexpr int PETAL_FR = 30;                // PARITY: pm/radar.lua PETAL_FR, steps a second   // KT1 lint: allow frame-literal the Lua's own petal steps a second, PARITY
	constexpr int MS_PER_S = 1000;              // DESIGN: milliseconds per second
	constexpr int LOOK_MS = 100;                // PARITY: pm/radar.lua, the loop's Sleep
	constexpr float PI = 3.14159265358979323846f;   // DESIGN: math constant (Lua math.pi, as a float)
	constexpr float DEG = PI / 180;             // DESIGN: math.rad
	// hinge axes in the spin1 frame, a = N x r for r at 30, 90, 150, 210, 270, 330 degrees round the hexagon (pm/radar.lua OPEN)
	constexpr float AXES[N_RADAR_PETAL][3] = {   // PARITY: pm/radar.lua OPEN
		{-0.5f, 0.8365f, -0.2241f}, {-1, 0, 0}, {-0.5f, -0.8365f, 0.2241f},
		{0.5f, -0.8365f, 0.2241f}, {1, 0, 0}, {0.5f, 0.8365f, -0.2241f},
	};

	inline int SleepFrames(int ms, int frameMs) { const int n = ms / frameMs; return n <= 0 ? 1 : n; }
	inline int PetalSteps() { return (int)std::floor(PETAL_S * PETAL_FR + 0.5f); }   // pm/radar.lua: math.floor(PETAL_S * PETAL_FR + 0.5)
	inline int PetalSleepMs() { return (int)(float(MS_PER_S) / PETAL_FR); }   // Sleep(1000 / PETAL_FR): the base Sleep floors it

	// pm/radar.lua Set: the rotation by t about the petal's hinge axis, as the engine's Euler angles (R = Rz Rx Ry)
	inline void Set(int petal, float t, std::vector<RadarCall>& out) {
		const float ax = AXES[petal][0], ay = AXES[petal][1], az = AXES[petal][2];
		const float c = SyncMath::Cos(t), s = SyncMath::Sin(t);
		const float C = 1 - c;
		const float m12 = ax * ay * C - az * s, m22 = c + ay * ay * C, m31 = ax * az * C - ay * s, m32 = ay * az * C + ax * s,
		            m33 = c + az * az * C;
		const float ex = SyncMath::Asin(m32), ey = SyncMath::Atan2(-m31, m33), ez = SyncMath::Atan2(-m12, m22);
		const int slot = RD_PETAL0 + petal;
		out.push_back({DO_TURN_NOW, slot, 0, -ex});
		out.push_back({DO_TURN_NOW, slot, 1, -ey});
		out.push_back({DO_TURN_NOW, slot, 2, -ez});
	}
	inline float PetalAngle(int k, int n, bool open) {
		const float u = float(k) / n;
		const float e = (1 - SyncMath::Cos(PI * u)) / 2;
		return PI * (open ? e : (1 - e));
	}

	inline void Sleep(RadarState& s, RadarAt at, int ms, int f, int frameMs) {
		s.at = at; s.wait = DW_SLEEP; s.wakeAt = f + SleepFrames(ms, frameMs);
	}
	inline void MastMove(RadarState& s, int i, bool up, RadarAt at, std::vector<RadarCall>& out) {
		out.push_back({DO_MOVE, i, 1, up ? RISE : 0, RISE / RISE_S});
		s.at = at; s.wait = DW_MOVE; s.waitSlot = i;
	}
	inline void PetalStart(RadarState& s, int i, bool open, int f, int frameMs, std::vector<RadarCall>& out) {
		s.petal = i; s.k = 1;
		Set(i, PetalAngle(1, PetalSteps(), open), out);
		s.k = 2;
		Sleep(s, open ? DA_PETAL_OPEN : DA_PETAL_CLOSE, PetalSleepMs(), f, frameMs);
	}

	// the thread from where it waits to its next wait, at frame f; active: pm/radar.lua Active() now
	// KT1 lint: allow function-size one switch over the Lua's resume cases, kept in its order
	inline void Resume(RadarState& s, int f, bool active, int frameMs, std::vector<RadarCall>& out) {
		const int n = PetalSteps();
		for (;;) {
			switch (s.at) {
				case DA_SLEEP:
					s.at = DA_TOP;
					continue;
				case DA_MAST_UP:
					++s.masts;
					if (s.masts == N_RADAR_MAST) s.tMasts = f;
					break;   // on with the deploy
				case DA_PETAL_OPEN:
				case DA_PETAL_CLOSE: {
					const bool open = s.at == DA_PETAL_OPEN;
					if (s.k <= n) {
						Set(s.petal, PetalAngle(s.k, n, open), out);
						++s.k;
						Sleep(s, open ? DA_PETAL_OPEN : DA_PETAL_CLOSE, PetalSleepMs(), f, frameMs);
						return;
					}
					Set(s.petal, open ? PI : 0, out);
					s.open[s.petal] = open;
					s.petals += open ? 1 : -1;
					if (open && s.petals == N_RADAR_PETAL) s.tPetals = f;
					if (!open && s.petals == 0) s.tClosed = f;
					if (!open) s.at = DA_STOW;
					break;
				}
				case DA_FWD:
					s.sweeping = false;
					s.tFwd = f;
					s.at = DA_STOW;
					break;
				case DA_MAST_DOWN:
					--s.masts;
					if (s.masts == 0) { s.tStowed = f; s.phase = DP_STOWED; }
					s.at = DA_STOW;
					break;
				case DA_STOW:
					break;
				case DA_TOP:
				default:
					if (active) {
						if (!(s.masts == N_RADAR_MAST && s.petals == N_RADAR_PETAL && s.sweeping)) {
							if (s.phase != DP_DEPLOYING) { s.phase = DP_DEPLOYING; s.tDeploy = f; }
							s.at = DA_MAST_UP;   // into the deploy loops
							break;
						}
					} else if (s.sweeping || s.petals > 0 || s.masts > 0) {
						if (s.phase != DP_STOWING) { s.phase = DP_STOWING; s.tStow = f; }
						if (s.sweeping) {
							out.push_back({DO_STOP_SPIN, RD_SPIN, 1});
							out.push_back({DO_TURN, RD_SPIN, 1, 0, FWD_DPS * DEG});
							s.at = DA_FWD; s.wait = DW_TURN; s.waitSlot = RD_SPIN;
							return;
						}
						s.at = DA_STOW;
						break;
					}
					Sleep(s, DA_SLEEP, LOOK_MS, f, frameMs);
					return;
			}
			// the deploy loops (after a mast rose, a petal opened, or from the loop head)
			if (s.at == DA_MAST_UP || s.at == DA_PETAL_OPEN) {
				if (s.masts < N_RADAR_MAST && active) { MastMove(s, s.masts, true, DA_MAST_UP, out); return; }
				if (s.masts == N_RADAR_MAST && s.petals < N_RADAR_PETAL && active) { PetalStart(s, s.petals, true, f, frameMs, out); return; }
				if (s.masts == N_RADAR_MAST && s.petals == N_RADAR_PETAL && !s.sweeping && active) {
					out.push_back({DO_SPIN, RD_SPIN, 1, SWEEP_DPS * DEG});
					s.sweeping = true;
					s.tSweep = f; s.phase = DP_DEPLOYED;
				}
				Sleep(s, DA_SLEEP, LOOK_MS, f, frameMs);
				return;
			}
			// the stow loops (DA_STOW: after the forward turn, a petal closed or a mast retracted)
			if (s.petals > 0 && !active) {
				int i = N_RADAR_PETAL - 1;
				while (i >= 0 && !s.open[i]) --i;   // close 6..1: the highest open petal
				if (i >= 0) { PetalStart(s, i, false, f, frameMs, out); return; }
			}
			if (s.petals == 0 && s.masts > 0 && !active) { MastMove(s, s.masts - 1, false, DA_MAST_DOWN, out); return; }
			Sleep(s, DA_SLEEP, LOOK_MS, f, frameMs);
			return;
		}
	}

	// script.Create: the thread's first run (Radar.Start), at frame f
	inline void Start(RadarState& s, int f, bool active, int frameMs, std::vector<RadarCall>& out) {
		s = RadarState();
		Resume(s, f, active, frameMs, out);
	}
	// one frame, where the Lua sleepers wake (the unit script framework's GameFrame)
	inline void StepSleep(RadarState& s, int f, bool active, int frameMs, std::vector<RadarCall>& out) {
		if (s.wait == DW_SLEEP && f >= s.wakeAt) Resume(s, f, active, frameMs, out);
	}
	// after the frame's piece animation: a WaitForMove or WaitForTurn wakes when its piece stopped (done)
	inline void StepAnim(RadarState& s, int f, bool active, bool done, int frameMs, std::vector<RadarCall>& out) {
		if (s.wait != DW_SLEEP && done) Resume(s, f, active, frameMs, out);
	}
} // namespace Radar

// what the saved game keeps of one unit's radar look
struct RadarSaved {
	int32_t pieces[N_RADAR_PIECE] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
	RadarState s;
	bool scriptWake = false;
};

} // namespace KT1::Core::UnitAnim

#endif
