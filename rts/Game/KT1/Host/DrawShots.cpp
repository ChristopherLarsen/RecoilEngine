/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: DrawShots.h.

#include "DrawShots.h"

#include "Game/Camera.h"
#include "Game/CameraHandler.h"
#include "Sim/Misc/LosHandler.h"
#include "Sim/Projectiles/Projectile.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectile.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Weapons/WeaponDefHandler.h"

namespace KT1::DrawShots {

void Visible(int allyTeam, std::vector<Shot>& out) {
	out.clear();
	for (const CProjectile* p: projectileHandler.GetActiveProjectiles(true)) {
		if (p == nullptr || p->piece) continue;
		if (allyTeam >= 0 && !losHandler->InLos(p, allyTeam)) continue;
		if (!camera->InView(p->pos, p->GetDrawRadius())) continue;
		Shot shot;
		shot.pos = p->pos;
		shot.team = p->GetTeamID();
		if (p->weapon) {
			const WeaponDef* def = static_cast<const CWeaponProjectile*>(p)->GetWeaponDef();
			if (def != nullptr) shot.weaponDefId = def->id;
		}
		out.push_back(shot);
	}
}

std::string WeaponName(int id) {
	const WeaponDef* def = weaponDefHandler->GetWeaponDefByID(id);
	return def != nullptr ? def->name : std::string();
}

std::string WeaponParam(int id, const char* key) {
	const WeaponDef* def = weaponDefHandler->GetWeaponDefByID(id);
	if (def == nullptr) return {};
	const auto it = def->customParams.find(key);
	return it != def->customParams.end() ? it->second : std::string();
}

} // namespace KT1::DrawShots
