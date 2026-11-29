/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Drop core (LUA-FREE S22): a dropped shot's fall (REQ CMB-014 v3 R6 to R8, CMB-019 v3 R7), ported from
// game/gamedata/cmb_drop.lua (FallTime, Accel, SalvoOffset, Fit) and cmb_drop.lua's salvo count. Map units and seconds,
// in the Lua number type (float). No engine include.

#ifndef KT1_CORE_DROP_DROPFIT_H
#define KT1_CORE_DROP_DROPFIT_H

#include <cstdint>
#include <vector>

namespace KT1::Core::Drop {

float FallTime(float h, float a);
float Accel(float h, float t);
// where bomb k of n lands relative to the target along the track; offsets: a carrier's measured landing points
float SalvoOffset(int32_t k, int32_t n, float salvoDelay, float factor, float speed, const std::vector<float>& offsets);

struct Release { float x = 0, z = 0, h = 0; };
struct Carrier { float vx = 0, vz = 0; };
struct Target { float x = 0, z = 0, vx = 0, vz = 0; bool moving = false; };   // moving: vx, vz given (a unit)
struct FitValues {
	bool fit = false;
	float salvoDelay = 0, factor = 0, defaultAccel = 0;
	std::vector<float> offsets;
};
struct FitResult {
	float accel = 0;
	bool landing = false;          // lx, lz given
	float lx = 0, lz = 0;
	float t = 0;
};
// D.Fit(rel, carrier, target, k, n, v); carrier and target may be absent
FitResult Fit(const Release& rel, const Carrier* carrier, const Target* target, int32_t k, int32_t n, const FitValues& v);

// cmb_drop.lua's salvo count per (carrier, weapon def): bomb k of the salvo released at step f
struct Salvo {
	int32_t last = 0;              // the step of the last release
	int32_t k = 0;
	bool hasTarget = false;
	float tx = 0, tz = 0;          // where the salvo last aimed (map units)
};
// the gap: floor(salvoDelay x rate + 0.5) + 2 steps; a release within it, below n, is the next bomb, else a new salvo
// (returns true when a new salvo starts)
bool NextBomb(Salvo& s, bool exists, int32_t step, float salvoDelay, int32_t n, int32_t stepsPerSecond);

} // namespace KT1::Core::Drop

#endif
