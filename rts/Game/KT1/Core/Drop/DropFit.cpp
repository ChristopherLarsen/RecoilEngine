/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Drop core (LUA-FREE S22): see DropFit.h. The operation order is the Lua's, so the floats are its floats.

#include "Game/KT1/Core/Drop/DropFit.h"

#include <algorithm>
#include <cmath>

namespace KT1::Core::Drop {

namespace {
constexpr float TINY = 1e-9f;      // DESIGN: the Lua's 1e-9 guards
constexpr float SMALL = 1e-6f;     // DESIGN: the Lua's 1e-6 guards
}

float FallTime(float h, float a) { return std::sqrt(2 * std::max(h, 0.0f) / std::max(a, TINY)); }   // DESIGN: the Lua formula's constant

float Accel(float h, float t) { return 2 * std::max(h, 0.0f) / std::max(t * t, TINY); }   // DESIGN: the Lua formula's constant

float SalvoOffset(int32_t k, int32_t n, float salvoDelay, float factor, float speed, const std::vector<float>& offsets) {
	if (!offsets.empty()) {
		const int32_t m = static_cast<int32_t>(offsets.size());
		if (k <= m) return offsets[k - 1];
		const float gap = m > 1 ? (offsets[m - 1] - offsets[m - 2]) : factor * salvoDelay * speed;
		return offsets[m - 1] + static_cast<float>(k - m) * gap;
	}
	return (static_cast<float>(k) - static_cast<float>(n + 1) / 2) * factor * salvoDelay * speed;   // DESIGN: the Lua formula's constant
}

FitResult Fit(const Release& rel, const Carrier* carrier, const Target* target, int32_t k, int32_t n, const FitValues& v) {
	FitResult r;
	const float speed = carrier ? std::sqrt(carrier->vx * carrier->vx + carrier->vz * carrier->vz) : 0;
	const float step = v.factor * v.salvoDelay;
	if (!v.fit || target == nullptr || speed <= TINY) {
		// R8: the plain acceleration; a salvo keeps R7's time steps around that fall time
		const float t0 = FallTime(rel.h, v.defaultAccel);
		r.accel = v.defaultAccel;
		r.t = t0;
		if (!v.fit || n <= 1) return r;
		const float c = static_cast<float>(n + 1) / 2;   // DESIGN: the Lua formula's constant
		const float t = t0 + (static_cast<float>(k) - c) * (step - v.salvoDelay);
		if (t <= SMALL) return r;
		r.accel = Accel(rel.h, t);
		r.t = t;
		return r;
	}
	const float dx = carrier->vx / speed, dz = carrier->vz / speed;
	const float off = SalvoOffset(k, n, v.salvoDelay, v.factor, speed, v.offsets);
	float t = 0;
	for (int i = 0; i < 3; ++i) {   // DESIGN: the Lua formula's constant; the predicted target moves while the bomb falls: refine twice
		float px = target->x, pz = target->z;
		if (target->moving) { px = target->x + target->vx * t; pz = target->z + target->vz * t; }
		px = px + dx * off;
		pz = pz + dz * off;
		const float along = (px - rel.x) * dx + (pz - rel.z) * dz;
		t = std::max(along, SMALL) / speed;
	}
	r.landing = true;
	r.lx = rel.x + dx * speed * t;
	r.lz = rel.z + dz * speed * t;
	r.accel = Accel(rel.h, t);
	r.t = t;
	return r;
}

bool NextBomb(Salvo& s, bool exists, int32_t step, float salvoDelay, int32_t n, int32_t stepsPerSecond) {
	const int32_t gap = static_cast<int32_t>(std::floor(salvoDelay * static_cast<float>(stepsPerSecond) + 0.5f)) + 2;   // DESIGN: the Lua's 2-step slack
	bool fresh = false;
	if (exists && step - s.last <= gap && s.k < n) {
		s.k = s.k + 1;
	} else {
		s = Salvo{};
		s.k = 1;
		fresh = true;
	}
	s.last = step;
	return fresh;
}

} // namespace KT1::Core::Drop
