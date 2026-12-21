/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Defence: which weapon defs launch real interceptors at torpedoes. The Defence rule flies those itself, so the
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

// a beam has no projectile that flies: its shot still hits at once
inline bool LaunchesInterceptor(const WeaponDef& wd) {
	return DefendsTorpedo(wd) && (wd.projectileType == WEAPON_EXPLOSIVE_PROJECTILE || wd.projectileType == WEAPON_LASER_PROJECTILE);
}

} // namespace KT1::Rules::Defence

#endif
