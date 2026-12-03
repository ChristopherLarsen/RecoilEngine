/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Defence core: see DefenceSave.h.

#include "Game/KT1/Core/Defence/DefenceSave.h"

namespace KT1::Core::Defence {

void SaveDefence(const DefenceState& state, Registry::Writer& w) {
	Registry::PutCount(w, state.missiles.size());
	for (const Missile& m : state.missiles) {
		w.I32(m.projectile);
		w.I32(m.ally);
		w.F32(m.health);
		w.U8(static_cast<uint8_t>(m.kind));
	}
	Registry::PutCount(w, state.defenders.size());
	for (const Defender& d : state.defenders) {
		w.I32(d.unit);
		Registry::PutCount(w, d.guns.size());
		for (const Gun& g : d.guns) {
			w.I32(g.weapon);
			w.I32(g.weaponDef);
			w.I32(g.ready);
		}
	}
	w.Bool(state.shares);
	Registry::PutMap(w, state.sharedReady, [&w](int32_t step) { w.I32(step); });
}

bool LoadDefence(DefenceState& state, Registry::Reader& r) {
	state.missiles.clear();
	state.defenders.clear();
	const bool missiles = Registry::GetIds(r, [&](int32_t id) {
		Missile m;
		m.projectile = id;
		m.ally = r.I32();
		m.health = r.F32();
		const uint8_t kind = r.U8();
		if (id < 0 || kind > static_cast<uint8_t>(MissileKind::Torpedo)) return false;
		m.kind = static_cast<MissileKind>(kind);
		state.missiles.push_back(m);
		return r.Ok();
	});
	if (!missiles) return false;
	const bool defenders = Registry::GetIds(r, [&](int32_t id) {
		Defender d{id, {}};
		const bool guns = Registry::GetIds(r, [&](int32_t n) {
			Gun g;
			g.weapon = n;
			g.weaponDef = r.I32();
			g.ready = r.I32();
			d.guns.push_back(g);
			return r.Ok() && Registry::InRange(g.weaponDef, state.defends.size()) && state.defends[g.weaponDef];
		});
		state.defenders.push_back(d);
		return id >= 0 && guns;
	});
	if (!defenders) return false;
	state.shares = r.Bool();
	return Registry::GetMap(r, state.sharedReady, [&](int32_t id, int32_t& step) { step = r.I32(); return id >= 0; }) && r.Ok();
}

} // namespace KT1::Core::Defence
