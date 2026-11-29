/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Host: the synchronous listeners. See SimHooks.h.

#include "SimHooks.h"

#include <string>
#include <utility>

#include "Check.h"
#include "Fakes.h"
#include "Game/KT1/Core/SimHost/Listeners.h"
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
	ListenerChain<SimHooks::UnitDestroyedFn> unitDestroyed;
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
void SimHooks::AddUnitDestroyed(const char* system, int order, UnitDestroyedFn fn) { Add(chains.unitDestroyed, system, order, std::move(fn)); }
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
void UnitDestroyed(const CUnit* unit, const CUnit* attacker, int weaponDefID) {
	if (chains.unitDestroyed.Empty()) return;
	Hear(chains.unitDestroyed, Check::Gate(), Fakes::Is(unit), [&](const auto& l) {
		ScopedTimer t(l.timer);
		l.fn(unit, attacker, weaponDefID);
		return false;
	});
}

} // namespace SimHookCalls
} // namespace KT1
