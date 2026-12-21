/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Defence core (LUA-FREE S22): see DefenceState.h.

#include "Game/KT1/Core/Defence/DefenceState.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace KT1::Core::Defence {

void DefenceState::MissileCreated(int32_t projectile, int32_t ally, float health, MissileKind kind) {
	auto at = std::lower_bound(missiles.begin(), missiles.end(), projectile,
		[](const Missile& m, int32_t p) { return m.projectile < p; });
	const Missile m{projectile, ally, health, kind};
	if (at != missiles.end() && at->projectile == projectile) *at = m;
	else missiles.insert(at, m);
}

void DefenceState::MissileGone(int32_t projectile) {
	missiles.erase(std::remove_if(missiles.begin(), missiles.end(),
		[projectile](const Missile& m) { return m.projectile == projectile; }), missiles.end());
}

void DefenceState::FlareCreated(int32_t projectile, int32_t ally, int32_t launcher, int32_t weaponDef) {
	auto at = std::lower_bound(flares.begin(), flares.end(), projectile,
		[](const Flare& f, int32_t p) { return f.projectile < p; });
	const Flare f{projectile, ally, launcher, weaponDef, 0};
	if (at != flares.end() && at->projectile == projectile) *at = f;
	else flares.insert(at, f);
}

void DefenceState::FlareGone(int32_t projectile) {
	flares.erase(std::remove_if(flares.begin(), flares.end(),
		[projectile](const Flare& f) { return f.projectile == projectile; }), flares.end());
}

void DefenceState::ChargeCreated(int32_t projectile, int32_t ally, int32_t launcher, int32_t weaponDef) {
	auto at = std::lower_bound(charges.begin(), charges.end(), projectile,
		[](const Charge& c, int32_t p) { return c.projectile < p; });
	const Charge c{projectile, ally, launcher, weaponDef, 0};
	if (at != charges.end() && at->projectile == projectile) *at = c;
	else charges.insert(at, c);
}

void DefenceState::ChargeGone(int32_t projectile) {
	charges.erase(std::remove_if(charges.begin(), charges.end(),
		[projectile](const Charge& c) { return c.projectile == projectile; }), charges.end());
}

// gadget:UnitCreated: defences[u][n] = { wd, ready = 0 } for each defending weapon (a unit made again starts fresh guns
// only for the weapons it has; the Lua keeps an existing table, then sets each n)
void DefenceState::DefenderCreated(int32_t unit, const std::vector<std::pair<int32_t, int32_t>>& list) {
	Defender* d = nullptr;
	for (const auto& [n, wd] : list) {
		if (wd < 0 || static_cast<size_t>(wd) >= defends.size() || !defends[wd]) continue;
		if (d == nullptr) {
			auto at = std::lower_bound(defenders.begin(), defenders.end(), unit,
				[](const Defender& x, int32_t u) { return x.unit < u; });
			if (at == defenders.end() || at->unit != unit) at = defenders.insert(at, Defender{unit, {}});
			d = &*at;
		}
		auto g = std::lower_bound(d->guns.begin(), d->guns.end(), n, [](const Gun& x, int32_t k) { return x.weapon < k; });
		if (g != d->guns.end() && g->weapon == n) *g = Gun{n, wd, 0};
		else d->guns.insert(g, Gun{n, wd, 0});
	}
}

void DefenceState::DefenderGone(int32_t unit) {
	defenders.erase(std::remove_if(defenders.begin(), defenders.end(),
		[unit](const Defender& d) { return d.unit == unit; }), defenders.end());
	sharedReady.erase(unit);
	// Pending callbacks can outlive their source. Keep the event and its
	// deadline, but release the unit ID before another unit inherits it.
	for (Missile& m : missiles) if (m.launcher == unit) m.launcher = NONE;
	for (Flare& f : flares) if (f.launcher == unit) f.launcher = NONE;
	for (Charge& c : charges) if (c.launcher == unit) c.launcher = NONE;
}

void Step(DefenceState& state, int32_t f, const StepValues& values, DefenceWorld& world) {
	if (state.missiles.empty()) return;
	// a redirected missile whose delayed-kill step has arrived dies by the flare's launcher
	for (size_t i = 0; i < state.missiles.size();) {
		Missile& m = state.missiles[i];
		if (m.killAt == NONE || f < m.killAt) { ++i; continue; }
		const int32_t projectile = m.projectile;
		const int32_t launcher = m.launcher;
		state.missiles.erase(state.missiles.begin() + static_cast<std::ptrdiff_t>(i));
		world.Kill(launcher, f, projectile);
	}
	if (state.missiles.empty()) return;
	// flares before guns: an enemy rocket inside the outer sphere is lured onto the flare (the flare counts to 3);
	// one touching the flare body dies at once, cap or not. Torpedoes are not lured.
	const float sps = static_cast<float>(std::max<int32_t>(1, values.stepsPerSecond));
	for (Flare& flare : state.flares) {
		if (flare.weaponDef < 0 || static_cast<size_t>(flare.weaponDef) >= state.isFlare.size() || !state.isFlare[flare.weaponDef]) continue;
		const float outer = state.flareWeapons[static_cast<size_t>(flare.weaponDef)].radii[2];
		float fp[3];
		if (!world.MissilePosition(flare.projectile, fp)) continue;
		for (size_t i = 0; i < state.missiles.size();) {
			Missile& m = state.missiles[i];
			if (m.kind != MissileKind::Rocket || m.ally == flare.ally) { ++i; continue; }
			float p[3];
			if (!world.MissilePosition(m.projectile, p)) { ++i; continue; }
			const float dx = p[0] - fp[0], dy = p[1] - fp[1], dz = p[2] - fp[2];
			const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
			if (dist <= FLARE_CONTACT_RADIUS) {
				const int32_t projectile = m.projectile;
				state.missiles.erase(state.missiles.begin() + static_cast<std::ptrdiff_t>(i));
				world.Kill(flare.launcher, f, projectile);
				continue;
			}
			if (dist <= outer && !m.redirected && flare.redirected < FLARE_MAX_REDIRECTED) {
				world.Lure(m.projectile, flare.projectile);
				m.redirected = true;
				m.launcher = flare.launcher;
				const float seconds = FLARE_KILL_BASE_S + FLARE_KILL_SPREAD_S * world.Random();
				m.killAt = f + static_cast<int32_t>(std::floor(seconds * sps + 0.5f));
				++flare.redirected;
			}
			++i;
		}
		if (state.missiles.empty()) return;
	}
	// charges after flares, before guns: an enemy torpedo inside the charge's sphere is lured onto the charge
	// (the charge counts to its deflect cap); one touching the charge body dies at once, cap or not.
	// No delayed kill: the torpedo steers into the charge and is expended on impact.
	for (Charge& charge : state.charges) {
		if (charge.weaponDef < 0 || static_cast<size_t>(charge.weaponDef) >= state.isCharge.size() || !state.isCharge[charge.weaponDef]) continue;
		const ChargeWeapon& cw = state.chargeWeapons[static_cast<size_t>(charge.weaponDef)];
		float cp[3];
		if (!world.MissilePosition(charge.projectile, cp)) continue;
		for (size_t i = 0; i < state.missiles.size();) {
			Missile& m = state.missiles[i];
			if (m.kind != MissileKind::Torpedo || m.ally == charge.ally) { ++i; continue; }
			float p[3];
			if (!world.MissilePosition(m.projectile, p)) { ++i; continue; }
			const float dx = p[0] - cp[0], dy = p[1] - cp[1], dz = p[2] - cp[2];
			const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
			if (dist <= FLARE_CONTACT_RADIUS) {
				const int32_t projectile = m.projectile;
				state.missiles.erase(state.missiles.begin() + static_cast<std::ptrdiff_t>(i));
				world.Kill(charge.launcher, f, projectile);
				continue;
			}
			if (dist <= cw.radius && !m.redirected && charge.deflected < cw.deflect) {
				world.Lure(m.projectile, charge.projectile);
				m.redirected = true;
				++charge.deflected;
			}
			++i;
		}
		if (state.missiles.empty()) return;
	}
	for (size_t di = 0; di < state.defenders.size(); ++di) {
		Defender& d = state.defenders[di];
		const int32_t u = d.unit;
		float up[3] = {0, 0, 0};
		const bool hasPos = world.UnitPosition(u, up);
		const int32_t ally = world.AllyTeam(u);
		for (Gun& g : d.guns) {
			const DefenceWeapon& w = state.weapons[g.weaponDef];
			const bool shared = w.roster && state.shares;
			if (f < g.ready || (shared && f < state.SharedReady(u)) || world.Inactive(u)) continue;
			// R1: the enemy missile nearest the defence, inside its range (ascending id: C-PRJ-1)
			int32_t best = NONE;
			float bestD = 0;
			for (const Missile& m : state.missiles) {
				if (m.ally == ally || m.kind != w.kind) continue;
				float p[3];
				if (!world.MissilePosition(m.projectile, p) || !hasPos) continue;
				const float dx = p[0] - up[0], dz = p[2] - up[2];
				const float dist = std::sqrt(dx * dx + dz * dz);
				if (dist <= w.range && (best == NONE || dist < bestD)) { best = m.projectile; bestD = dist; }
			}
			if (best == NONE) continue;
			// PARITY: every muzzle of the firing launches at the weapon's one target; those left over once it is dead are spent
			const int32_t shots = std::max<int32_t>(1, w.shots);
			for (int32_t k = 0; k < shots; ++k) world.Shot(u, f, best);
			auto it = std::find_if(state.missiles.begin(), state.missiles.end(),
				[best](const Missile& m) { return m.projectile == best; });
			for (int32_t k = 0; k < shots && (k == 0 || it->health > 0); ++k) it->health = it->health - w.damage;
			if (it->health <= 0) {   // 07-026 (CMB-015 v1 R4): dies only at 0 or below; no health (0) dies on the first hit
				state.missiles.erase(it);
				world.Kill(u, f, best);
			}
			const int32_t over = world.PeriodOverride(u);
			const int32_t period = over != NONE ? over : w.period;
			g.ready = f + period + values.extraSteps;
			if (shared) state.sharedReady[u] = std::max(state.SharedReady(u), f + period);
			if (state.missiles.empty()) return;
		}
	}
}

} // namespace KT1::Core::Defence
