/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: DrawShots.h.

#include "DrawShots.h"

#include "Game/Camera.h"
#include "Game/CameraHandler.h"
#include "Game/KT1/Host/DrawSight.h"
#include "Sim/Projectiles/Projectile.h"
#include "Sim/Projectiles/ProjectileHandler.h"
#include "Sim/Projectiles/WeaponProjectiles/WeaponProjectile.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Weapons/WeaponDefHandler.h"

namespace KT1::DrawShots {

void Visible(int allyTeam, float fraction, std::vector<Shot>& out, bool wholeMap) {
	out.clear();
	for (const CProjectile* p: projectileHandler.GetActiveProjectiles(true)) {
		if (p == nullptr || p->piece) continue;
		if (allyTeam >= 0 && !DrawSight::ProjectileSeenBy(allyTeam, *p)) continue;
		// Use the same sample as ProjectileDrawer after checking the viewer's sight.
		const float3 pos = p->GetDrawPos(fraction);
		if (!wholeMap && !p->hitscan && !camera->InView(pos, p->GetDrawRadius())) continue;   // a beam may cross the view with both ends outside
		Shot shot;
		shot.pos = pos;
		shot.team = p->GetTeamID();
		shot.id = p->id;
		shot.dir = p->speed;
		if (p->weapon) {
			const WeaponDef* def = static_cast<const CWeaponProjectile*>(p)->GetWeaponDef();
			if (def != nullptr) shot.weaponDefId = def->id;
			if (p->hitscan) {
				const auto* w = static_cast<const CWeaponProjectile*>(p);
				shot.beam = true;
				shot.from = w->GetStartPos();
				shot.to = w->GetTargetPos();
				shot.gun = (static_cast<uint64_t>(p->GetOwnerID()) << 32) | w->GetWeaponNum();   // DESIGN: the owner in the upper half
			}
		}
		out.push_back(shot);
	}
}

void Readable(int allyTeam, std::vector<Flying>& out) {
	out.clear();
	for (const CProjectile* p: projectileHandler.GetActiveProjectiles(true)) {
		if (p == nullptr || p->piece || !p->weapon) continue;
		if (allyTeam >= 0 && !DrawSight::ProjectileShownBy(allyTeam, *p)) continue;
		const WeaponDef* def = static_cast<const CWeaponProjectile*>(p)->GetWeaponDef();
		if (def != nullptr) out.push_back({p->id, def->id, p->pos, p->speed, p->mygravity});
	}
}

std::vector<int> UnitWeapons(int id) {
	std::vector<int> out;
	const UnitDef* def = unitDefHandler->GetUnitDefByID(id);
	if (def == nullptr) return out;
	for (const UnitDefWeapon& w: def->weapons) {
		if (w.def != nullptr) out.push_back(w.def->id);
	}
	return out;
}

WeaponFacts Facts(int id) {
	const WeaponDef* def = weaponDefHandler->GetWeaponDefByID(id);
	if (def == nullptr) return {};
	return {def->type == "Cannon", def->range};
}

std::string WeaponType(int id) {
	const WeaponDef* def = weaponDefHandler->GetWeaponDefByID(id);
	return def != nullptr ? def->type : std::string();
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
