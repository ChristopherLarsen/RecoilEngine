/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: SiloState.h, as spc_silo.lua has it.
#pragma GCC optimize("fp-contract=off")

#include "Game/KT1/Core/Silo/SiloState.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace KT1::Core::Silo {

const Def& State::Of(int32_t def) const {
	static const Def& NONE = *new Def();   // never destroyed (mimalloc at exit)
	return def >= 0 && static_cast<size_t>(def) < defs.size() ? defs[static_cast<size_t>(def)] : NONE;
}

void State::Purge(int32_t frame) {
	std::erase_if(allIcpt, [frame](const auto& i) { return i.second.result != 0 && i.second.lastFrame < frame; });
	std::erase_if(all, [this, frame](const auto& m) {
		if (m.second.Alive() || m.second.deadFrame >= frame) return false;
		return std::none_of(allIcpt.begin(), allIcpt.end(), [&m](const auto& i) { return i.second.target == m.first; });
	});
}

float Dist(float ax, float az, float bx, float bz) {
	const float dx = ax - bx, dz = az - bz;
	return std::sqrt(dx * dx + dz * dz);
}

int32_t Frames(float seconds, float fps) { return static_cast<int32_t>(std::floor(seconds * fps + 0.5f)); }   // DESIGN: rounds as the Lua

// 07-018, after Damage SplitWeave's hold/steps/end: a split child starts at 10.5 mu, holds, steps down, ends at 0.52 mu
float WeaveAmp(float ageS, float distFrac, bool splitChild, float zigMu) {
	constexpr float TERM_ZIGMU = 1.08f, TERM_FRACTION = 0.26f, TERM_MULT = 0.27f;   // DESIGN (07-018): near the original's, never equal
	if (splitChild) {
		constexpr float HOLD_S = 0.95f, STEP_S = 0.31f, START_MU = 10.5f, END_MU = 0.52f;   // DESIGN (07-018)
		if (ageS < HOLD_S) return START_MU;
		const int32_t i = static_cast<int32_t>(std::floor((ageS - HOLD_S) / STEP_S));   // the first step applies at the hold's end
		return i >= 0 && i < 9 ? 9.5f - static_cast<float>(i) : END_MU;   // 9.5, 8.5, ..., 1.5 mu, then the end value
	}
	if (zigMu > TERM_ZIGMU && distFrac <= TERM_FRACTION) return zigMu * TERM_MULT;   // at/below the threshold: jitter only, categorical
	return zigMu;
}

void PositionAt(const Missile& m, int32_t f, float zigMu, float fps, float mu, float& x, float& z) {
	float t = static_cast<float>(f - m.launchFrame) / static_cast<float>(std::max(1, m.hitFrame - m.launchFrame));
	t = std::max(0.0f, std::min(1.0f, t));
	x = m.sx + (m.x - m.sx) * t;
	z = m.sz + (m.z - m.sz) * t;
	// 07-018: the weave, laterally in sim (was draw-only). The phase is derived from launchFrame/def/start, so no new
	// saved state; it vanishes at launch and at the hit, so Velocity (the straight mean) stays consistent with Lead.
	if (t <= 0.0f || t >= 1.0f || !(fps > 0) || !(mu > 0)) return;
	const float ageS = static_cast<float>(f - m.launchFrame) / fps;
	const float ampMu = WeaveAmp(ageS, 1.0f - t, m.splitChild, zigMu);
	const float dx = m.x - m.sx, dz = m.z - m.sz, len = std::sqrt(dx * dx + dz * dz);
	if (!(ampMu > 0) || len <= EPS) return;
	constexpr float FREQ_PER_AMP = 0.104f, TWO_PI = 6.2831853f, PI = 3.14159265f;   // DESIGN (07-018): redraws a second per mu of amplitude
	uint32_t h = std::bit_cast<uint32_t>(m.sx) * 2654435761u;                      // DESIGN: the phase seed, deterministic
	h ^= std::bit_cast<uint32_t>(m.sz) * 40503u;
	h ^= static_cast<uint32_t>(m.launchFrame) * 97531u;
	h ^= static_cast<uint32_t>(m.def) * 2654435761u;
	const float phase = static_cast<float>(h % 6283u) / 1000.0f;
	const float lat = ampMu * mu * std::sin(TWO_PI * FREQ_PER_AMP * ampMu * ageS + phase) * std::sin(PI * t);
	x += -dz / len * lat;
	z += dx / len * lat;
}

void Velocity(const Missile& m, float& vx, float& vz) {
	const float n = static_cast<float>(std::max(1, m.hitFrame - m.launchFrame));
	vx = (m.x - m.sx) / n;
	vz = (m.z - m.sz) / n;
}

std::vector<Missile> SplitChildren(const Missile& parent, const Def& def, int32_t frame, float mx, float mz, float speed, float fps, float mu) {
	std::vector<Missile> out;
	if (parent.kind != static_cast<int32_t>(Kind::Tactical) || parent.splitChild || !def.splitDamage) return out;
	constexpr int32_t CHILDREN = 3;   // DESIGN: exactly three (the original's ChildCount)
	const float rest = Dist(mx, mz, parent.x, parent.z) / (mu > 0 ? mu : 1.0f);   // MU still to fly, as at a launch
	const int32_t hit = speed > 0 ? frame + Frames(rest / speed, fps) : frame;
	for (int32_t k = 0; k < CHILDREN; ++k) {
		Missile c;
		c.kind = parent.kind;
		c.owner = parent.owner;
		c.team = parent.team;
		c.ally = parent.ally;
		c.def = parent.def;
		c.x = parent.x; c.y = parent.y; c.z = parent.z;   // the parent's target point, as ground
		c.sx = mx; c.sz = mz;
		c.dist = rest;
		c.splitChild = true;
		c.orderFrame = frame;
		c.launchFrame = frame;
		c.hitFrame = hit;
		out.push_back(c);
	}
	return out;
}

std::vector<Band> Bands(const Def& d, int32_t start, float fps) {
	std::vector<Band> out;
	for (const bool inner : {true, false}) {
		const Zone& z = inner ? d.inner : d.outer;
		if (!z.r || !(*z.r > 0) || !z.d) continue;
		if (z.spread <= 0) {
			out.push_back({start, inner, true, -1.0f, *z.r});   // DESIGN: -1 the centre too
			continue;
		}
		const float steps = static_cast<float>(z.steps), width = *z.r / steps;
		for (int32_t k = 1; k <= z.steps; ++k) {
			const float n = static_cast<float>(k);
			out.push_back({start + static_cast<int32_t>(std::floor((n - 1) * z.spread / steps * fps + 0.5f)), inner, k == 1,   // DESIGN: rounds as the Lua
				k == 1 ? -1.0f : (n - 1) * width, n * width});   // DESIGN: -1 the centre too
		}
	}
	std::stable_sort(out.begin(), out.end(), [](const Band& a, const Band& b) { return a.at != b.at ? a.at < b.at : a.inner && !b.inner; });
	return out;
}

float ReachFrames(float d, float v, float a, float vmax, float mu, float fps) {
	constexpr float HALF = 0.5f, LEAST = 1e-6f;   // DESIGN: kinematics, and the Lua's least speed
	const float dm = d / mu;
	const float ta = a > 0 ? std::max(0.0f, (vmax - v) / a) : 0.0f;   // seconds to top speed
	const float da = v * ta + HALF * a * ta * ta;
	float t;
	if (dm <= da && a > 0) t = (-v + std::sqrt(v * v + 2 * a * dm)) / a;   // DESIGN: kinematics
	else t = ta + (dm - da) / std::max(vmax, LEAST);
	return t * fps;
}

bool Hittable(const Missile& m, int32_t f, int32_t after) {
	return m.kind == static_cast<int32_t>(Kind::Strategic) && m.icpt == 0 && m.Alive() && !m.redirected && f >= m.launchFrame + after;
}

void Lead(const Missile& m, const Icpt& i, int32_t f, float accel, float vmax, float mu, float fps, float zigMu, float& x, float& z) {
	constexpr int REFINE = 3;   // DESIGN: the meeting time, refined on the predicted point
	float mx, mz, vx, vz, t = 0;
	PositionAt(m, f, zigMu, fps, mu, mx, mz);
	Velocity(m, vx, vz);
	for (int n = 0; n < REFINE; ++n) {
		const float px = mx + vx * t, pz = mz + vz * t;
		t = std::min(ReachFrames(Dist(i.x, i.z, px, pz), i.speed, accel, vmax, mu, fps), std::max(0.0f, static_cast<float>(m.hitFrame - f)));
	}
	x = mx + vx * t;
	z = mz + vz * t;
}

} // namespace KT1::Core::Silo
