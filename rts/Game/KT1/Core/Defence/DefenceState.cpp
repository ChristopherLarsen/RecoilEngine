/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Defence core (LUA-FREE S22): see DefenceState.h.

#include "Game/KT1/Core/Defence/DefenceState.h"

#include <algorithm>
#include <cmath>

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
}

void Step(DefenceState& state, int32_t f, const StepValues& values, DefenceWorld& world) {
	if (state.missiles.empty()) return;
	for (size_t di = 0; di < state.defenders.size(); ++di) {
		Defender& d = state.defenders[di];
		const int32_t u = d.unit;
		float up[3] = {0, 0, 0};
		const bool hasPos = world.UnitPosition(u, up);
		const int32_t ally = world.AllyTeam(u);
		for (Gun& g : d.guns) {
			const DefenceWeapon& w = state.weapons[g.weaponDef];
			const int32_t shared = w.roster ? world.SharedReady(u) : NONE;
			if (f < g.ready || (w.roster && shared != NONE && f < shared) || world.BeingBuilt(u)) continue;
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
			world.Shot(u, f, best);
			auto it = std::find_if(state.missiles.begin(), state.missiles.end(),
				[best](const Missile& m) { return m.projectile == best; });
			it->health = it->health - w.damage;
			if (it->health < values.threshold || w.sure) {
				state.missiles.erase(it);
				world.Kill(u, f, best);
			}
			const int32_t over = world.PeriodOverride(u);
			const int32_t period = over != NONE ? over : w.period;
			g.ready = f + period + values.extraSteps;
			if (w.roster && shared != NONE) world.SetSharedReady(u, std::max(shared, f + period));
			if (state.missiles.empty()) return;
		}
	}
}

} // namespace KT1::Core::Defence
