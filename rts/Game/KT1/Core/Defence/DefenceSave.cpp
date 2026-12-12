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
		w.Bool(m.redirected);
		w.I32(m.killAt);
		w.I32(m.launcher);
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
	Registry::PutCount(w, state.flares.size());
	for (const Flare& f : state.flares) {
		w.I32(f.projectile);
		w.I32(f.ally);
		w.I32(f.launcher);
		w.I32(f.weaponDef);
		w.I32(f.redirected);
	}
	Registry::PutCount(w, state.charges.size());
	for (const Charge& c : state.charges) {
		w.I32(c.projectile);
		w.I32(c.ally);
		w.I32(c.launcher);
		w.I32(c.weaponDef);
		w.I32(c.deflected);
	}
}

bool LoadDefence(DefenceState& state, Registry::Reader& r) {
	state.missiles.clear();
	state.flares.clear();
	state.charges.clear();
	state.defenders.clear();
	const bool missiles = Registry::GetIds(r, [&](int32_t id) {
		Missile m;
		m.projectile = id;
		m.ally = r.I32();
		m.health = r.F32();
		const uint8_t kind = r.U8();
		if (id < 0 || kind > static_cast<uint8_t>(MissileKind::Torpedo)) return false;
		m.kind = static_cast<MissileKind>(kind);
		m.redirected = r.Bool();
		m.killAt = r.I32();
		m.launcher = r.I32();
		if (m.killAt < NONE || m.launcher < NONE) return false;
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
	if (!Registry::GetMap(r, state.sharedReady, [&](int32_t id, int32_t& step) { step = r.I32(); return id >= 0; })) return false;
	const bool flares = Registry::GetIds(r, [&](int32_t id) {
		Flare f;
		f.projectile = id;
		f.ally = r.I32();
		f.launcher = r.I32();
		f.weaponDef = r.I32();
		f.redirected = r.I32();
		if (id < 0 || f.ally < NONE || f.launcher < NONE) return false;
		if (f.redirected < 0 || f.redirected > FLARE_MAX_REDIRECTED) return false;
		if (!Registry::InRange(f.weaponDef, state.isFlare.size()) || !state.isFlare[static_cast<size_t>(f.weaponDef)]) return false;
		state.flares.push_back(f);
		return r.Ok();
	});
	if (!flares) return false;
	const bool charges = Registry::GetIds(r, [&](int32_t id) {
		Charge c;
		c.projectile = id;
		c.ally = r.I32();
		c.launcher = r.I32();
		c.weaponDef = r.I32();
		c.deflected = r.I32();
		if (id < 0 || c.ally < NONE || c.launcher < NONE) return false;
		if (!Registry::InRange(c.weaponDef, state.isCharge.size()) || !state.isCharge[static_cast<size_t>(c.weaponDef)]) return false;
		if (!Registry::InRange(c.weaponDef, state.chargeWeapons.size())) return false;
		if (c.deflected < 0 || c.deflected > state.chargeWeapons[static_cast<size_t>(c.weaponDef)].deflect) return false;
		state.charges.push_back(c);
		return r.Ok();
	});
	return charges && r.Ok();
}

} // namespace KT1::Core::Defence
