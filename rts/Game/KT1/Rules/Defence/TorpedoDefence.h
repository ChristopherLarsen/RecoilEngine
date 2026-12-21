/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Defence: which weapon defs launch real interceptors at torpedoes and missiles. The Defence rule flies those itself, so the
// Projectiles rule keeps no flight for them.

#ifndef KT1_RULES_DEFENCE_TORPEDODEFENCE_H
#define KT1_RULES_DEFENCE_TORPEDODEFENCE_H

#include <string>

#include "Game/KT1/Data/LuaParams.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectileTypes.h"
#include "Sim/Weapons/WeaponDef.h"

namespace KT1::Rules::Defence {

inline bool DefendsTorpedo(const WeaponDef& wd) {
	const std::string* targets = Data::Param(wd.customParams, "targets");
	return targets != nullptr && targets->find("incoming torpedo") != std::string::npos
		&& targets->find("incoming rocket") == std::string::npos && !Data::ParamIs(wd.customParams, "interceptor", "1");
}

// what a missile defence's shot does (defence_flight). None: it hits at once, as every beam
enum class RocketFlight { None, Straight, Homing, Flare, Redirect };

inline RocketFlight RocketFlightOf(const WeaponDef& wd) {
	const std::string* targets = Data::Param(wd.customParams, "targets");
	const std::string* flight = Data::Param(wd.customParams, "defence_flight");
	if (flight == nullptr || targets == nullptr || targets->find("incoming rocket") == std::string::npos) return RocketFlight::None;
	if (*flight == "straight") return RocketFlight::Straight;
	if (*flight == "homing") return RocketFlight::Homing;
	if (*flight == "flare") return RocketFlight::Flare;
	if (*flight == "redirect") return RocketFlight::Redirect;
	return RocketFlight::None;
}

// a beam has no projectile that flies: its shot still hits at once
inline bool LaunchesInterceptor(const WeaponDef& wd) {
	const RocketFlight rocket = RocketFlightOf(wd);
	const bool flies = DefendsTorpedo(wd) || (rocket != RocketFlight::None && rocket != RocketFlight::Redirect);
	return flies && (wd.projectileType == WEAPON_EXPLOSIVE_PROJECTILE || wd.projectileType == WEAPON_LASER_PROJECTILE);
}

} // namespace KT1::Rules::Defence

#endif
