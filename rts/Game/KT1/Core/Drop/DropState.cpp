/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Drop core (LUA-FREE S22): see DropState.h. The order of every float operation is cmb_drop.lua's.

#include "Game/KT1/Core/Drop/DropState.h"

#include <algorithm>

namespace KT1::Core::Drop {

namespace {
constexpr float STILL = 1e-12f;    // DESIGN: the Lua's 1e-12 guard of a bomb without its own velocity
}

DropRecord DropState::Created(int32_t pro, int32_t owner, int32_t weapon, int32_t step, World& world) {
	DropRecord out;
	if (weapon < 0 || static_cast<size_t>(weapon) >= bombs.size() || !bombs[weapon].known) return out;
	const BombDef& d = bombs[weapon];
	const std::pair<int32_t, int32_t> key{owner, weapon};
	const bool exists = salvos.count(key) != 0;
	Salvo& s = salvos[key];
	NextBomb(s, exists, step, d.salvoDelay, d.n, values.stepsPerSecond);
	float p[3];
	if (!world.ShotPosition(pro, p)) return out;
	const float mu = values.elmosPerMu, rate = static_cast<float>(values.stepsPerSecond);
	// R6: the bomb's own horizontal velocity, else its carrier's
	Carrier carrier;
	float vx = 0, vz = 0;
	bool moves = world.ShotVelocity(pro, vx, vz) && vx * vx + vz * vz > STILL;
	if (!moves) moves = world.UnitVelocity(owner, vx, vz);
	if (moves) carrier = Carrier{vx * rate / mu, vz * rate / mu};
	// a live unit target is read again for each bomb; else the place the salvo last used.
	// PARITY:lua TIFCarpetBombWeapon: a carpet salvo turns to that place after its first bomb
	Target t;
	const bool carpetPlace = d.carpet && s.k > 1 && s.hasTarget;
	bool has = !carpetPlace && world.TargetOf(owner, weapon, t);
	if (has) {
		t = Target{t.x / mu, t.z / mu, t.vx * rate / mu, t.vz * rate / mu, t.moving};
		s.hasTarget = true;
		s.tx = t.x;
		s.tz = t.z;
	} else if (s.k > 1 && s.hasTarget) {
		has = true;
		t = Target{s.tx, s.tz, 0, 0, false};
	}
	Release rel{p[0] / mu, p[2] / mu, (p[1] - std::max(world.Ground(p[0], p[2]), 0.0f)) / mu};
	FitValues v;
	v.fit = true;
	v.salvoDelay = d.salvoDelay;
	v.factor = values.factor;
	v.defaultAccel = values.defaultAccel;
	v.offsets = world.Offsets(owner);
	FitResult r = Fit(rel, moves ? &carrier : nullptr, has ? &t : nullptr, s.k, d.n, v);
	if (has && t.moving) {   // where it was predicted
		float ahead = r.t;
		if (d.carpet) {   // the middle of the salvo, not this bomb's place in it
			v.offsets.clear();
			ahead = Fit(rel, moves ? &carrier : nullptr, &t, 1, 1, v).t;
			v.offsets = world.Offsets(owner);
		}
		s.tx = t.x + t.vx * ahead;
		s.tz = t.z + t.vz * ahead;
	}
	if (r.landing) {   // the height above the ground where it lands
		rel.h = (p[1] - std::max(world.Ground(r.lx * mu, r.lz * mu), 0.0f)) / mu;
		r = Fit(rel, moves ? &carrier : nullptr, has ? &t : nullptr, s.k, d.n, v);
	}
	const float g = -r.accel * mu / (rate * rate);   // map units per s^2 -> elmos per step^2
	world.SetShotGravity(pro, g);
	refit.emplace_back(pro, g);   // again next step: the engine sets the weapon's own fall after the call-in
	out.made = true;
	out.k = s.k;
	out.n = d.n;
	out.fit = r;
	out.rx = rel.x;
	out.rz = rel.z;
	out.hasTarget = has;
	out.target = t;
	return out;
}

void DropState::GameFrame(World& world) {
	for (const auto& [pro, g] : refit) world.SetShotGravity(pro, g);
	refit.clear();
}

void DropState::UnitDestroyed(int32_t unit) {
	std::erase_if(salvos, [unit](const auto& kv) { return kv.first.first == unit; });
}

// Saved: the salvos and the falls to set again. Not saved: the bombs and values (rebuilt at Start). Refused: a salvo of a def
// that drops none, a cut chunk.
void SaveDrop(const DropState& state, Registry::Writer& w) {
	Registry::PutCount(w, state.salvos.size());
	for (const auto& [key, s] : state.salvos) {
		for (const int32_t v : {key.first, key.second, s.last, s.k}) w.I32(v);
		w.Bool(s.hasTarget);
		w.F32(s.tx);
		w.F32(s.tz);
	}
	Registry::PutCount(w, state.refit.size());
	for (const auto& [pro, g] : state.refit) { w.I32(pro); w.F32(g); }
}

bool LoadDrop(DropState& state, Registry::Reader& r) {
	state.salvos.clear();
	state.refit.clear();
	size_t n = 0;
	if (!Registry::GetCount(r, n)) return false;
	for (size_t i = 0; i < n; ++i) {
		const int32_t owner = r.I32(), weapon = r.I32();
		Salvo s;
		s.last = r.I32();
		s.k = r.I32();
		s.hasTarget = r.Bool();
		s.tx = r.F32();
		s.tz = r.F32();
		if (!r.Ok() || !Registry::InRange(weapon, state.bombs.size()) || !state.bombs[weapon].known) return false;
		if (!state.salvos.emplace(std::make_pair(owner, weapon), s).second) return false;
	}
	if (!Registry::GetCount(r, n)) return false;
	for (size_t i = 0; i < n; ++i) {
		const int32_t pro = r.I32();
		const float g = r.F32();
		state.refit.emplace_back(pro, g);
	}
	return r.Ok();
}

} // namespace KT1::Core::Drop
