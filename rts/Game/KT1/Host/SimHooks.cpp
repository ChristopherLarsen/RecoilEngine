/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Host: the synchronous listeners. See SimHooks.h.

#include "SimHooks.h"

#include <string>
#include <utility>

#include "Check.h"
#include "Fakes.h"
#include "Game/KT1/Core/SimHost/Listeners.h"
#include "Sim/Units/Unit.h"
#include "System/EventHandler.h"
#include "System/StringHash.h"
#include "System/TimeProfiler.h"

namespace KT1 {
namespace {

using Core::SimHost::Hear;
using Core::SimHost::ListenerChain;

struct Chains {
	ListenerChain<SimHooks::ExplosionFn> explosion;
	ListenerChain<SimHooks::ProjectileFn> created;
	ListenerChain<SimHooks::ProjectileFn> destroyed;
	ListenerChain<SimHooks::UnitDeletedFn> unitDeleted;
	ListenerChain<SimHooks::UnitDestroyedFn> unitDestroyed;
	ListenerChain<SimHooks::UnitDamagedFn> unitDamaged;
	ListenerChain<SimHooks::UnitGivenFn> unitGiven;
	ListenerChain<SimHooks::RamImpactFn> ramImpact;
};

Chains chains;

template<class Fn> void Add(ListenerChain<Fn>& chain, const char* system, int order, Fn fn) {
	const std::string timer = std::string("KT1::") + system;
	CTimeProfiler::RegisterTimer(timer.c_str());
	chain.Add(order, system, {system, Check::InCheck(system), Fakes::Sees(system), hashString(timer.c_str()), std::move(fn)});
}

} // namespace

void SimHooks::AddExplosion(const char* system, int order, ExplosionFn fn) { Add(chains.explosion, system, order, std::move(fn)); }
void SimHooks::AddProjectileCreated(const char* system, int order, ProjectileFn fn) { Add(chains.created, system, order, std::move(fn)); }
void SimHooks::AddProjectileDestroyed(const char* system, int order, ProjectileFn fn) { Add(chains.destroyed, system, order, std::move(fn)); }
void SimHooks::AddUnitDeleted(const char* system, int order, UnitDeletedFn fn) { Add(chains.unitDeleted, system, order, std::move(fn)); }
void SimHooks::AddUnitDestroyed(const char* system, int order, UnitDestroyedFn fn) { Add(chains.unitDestroyed, system, order, std::move(fn)); }
void SimHooks::AddUnitDamaged(const char* system, int order, UnitDamagedFn fn) { Add(chains.unitDamaged, system, order, std::move(fn)); }
void SimHooks::AddUnitGiven(const char* system, int order, UnitGivenFn fn) { Add(chains.unitGiven, system, order, std::move(fn)); }
void SimHooks::AddRamImpact(const char* system, int order, RamImpactFn fn) { Add(chains.ramImpact, system, order, std::move(fn)); }
void SimHooks::Reset() { chains = Chains(); }

namespace SimHookCalls {

// KT1 hot
bool Explosion(int weaponDefID, const WeaponDef* weaponDef, const CExplosionParams& params) {
	if (chains.explosion.Empty()) return false;
	return Hear(chains.explosion, Check::Gate(), false, [&](const auto& l) {
		ScopedTimer t(l.timer);
		return l.fn(weaponDefID, weaponDef, params);
	});
}

// KT1 hot
void ProjectileCreated(const CProjectile* projectile) {
	if (chains.created.Empty()) return;
	Hear(chains.created, Check::Gate(), false, [&](const auto& l) {
		ScopedTimer t(l.timer);
		l.fn(projectile);
		return false;
	});
}

// KT1 hot
void ProjectileDestroyed(const CProjectile* projectile) {
	if (chains.destroyed.Empty()) return;
	Hear(chains.destroyed, Check::Gate(), false, [&](const auto& l) {
		ScopedTimer t(l.timer);
		l.fn(projectile);
		return false;
	});
}

// KT1 hot
void UnitDeleted(const CUnit* unit) {
	if (chains.unitDeleted.Empty()) return;
	Hear(chains.unitDeleted, Check::Gate(), Fakes::Is(unit), [&](const auto& l) {
		ScopedTimer t(l.timer);
		l.fn(unit->id);
		return false;
	});
}

// KT1 hot
void UnitDestroyed(const CUnit* unit, const CUnit* attacker, int weaponDefID) {
	if (chains.unitDestroyed.Empty()) return;
	Hear(chains.unitDestroyed, Check::Gate(), Fakes::Is(unit), [&](const auto& l) {
		ScopedTimer t(l.timer);
		l.fn(unit, attacker, weaponDefID);
		return false;
	});
}


// KT1 hot
void UnitDamaged(const CUnit* unit, const CUnit* attacker, float damage, int weaponDefID, int projectileID, bool paralyzer) {
	if (chains.unitDamaged.Empty()) return;
	Hear(chains.unitDamaged, Check::Gate(), Fakes::Is(unit), [&](const auto& l) {
		ScopedTimer t(l.timer);
		l.fn(unit, attacker, damage, weaponDefID, projectileID, paralyzer);
		return false;
	});
}

// KT1 hot
void UnitGiven(const CUnit* unit, int oldTeam, int newTeam) {
	if (chains.unitGiven.Empty()) return;
	Hear(chains.unitGiven, Check::Gate(), Fakes::Is(unit), [&](const auto& l) {
		ScopedTimer t(l.timer);
		l.fn(unit, oldTeam, newTeam);
		return false;
	});
}

void RamImpact(const RamImpactEvent& impact, bool fake) {
	if (chains.ramImpact.Empty()) return;
	Hear(chains.ramImpact, Check::Gate(), fake, [&](const auto& l) {
		ScopedTimer t(l.timer);
		l.fn(impact);
		return false;
	});
}

} // namespace SimHookCalls
} // namespace KT1
