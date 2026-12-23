/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 aim points on live weapons (port 06-072; rule in Core/Projectiles/AimBones.h). Header-only adapter for Weapon.cpp.
// The weapon's chosen entry (an index into the target def's list, -1: none) is saved in CWeapon::kt1AimPiece. The
// entries (piece names and "@x;y;z" points) come from the unit def; nothing is kept between matches.

#ifndef KT1_RULES_AIMBONES_AIMBONES_APPLY_H
#define KT1_RULES_AIMBONES_AIMBONES_APPLY_H

#include <string>
#include <vector>

#include "Game/KT1/Core/Projectiles/AimBones.h"
#include "Rendering/Models/3DModel.hpp"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Weapons/WeaponDef.h"

namespace KT1::Rules::AimBones {

// entry i of the unit def's list in world space; false: no such piece on the model, or a bad index
inline bool EntryPos(const CUnit& u, int i, float3& out) {
	if (u.model == nullptr || i < 0 || i >= static_cast<int>(u.unitDef->kt1AimPieces.size())) return false;
	const std::string& n = u.unitDef->kt1AimPieces[i];
	float f[3];
	if (Core::Projectiles::ParseAimPoint(n, f)) {
		using Core::Projectiles::AimPointAxis;
		const S3DModel& m = *u.model;
		out = u.GetObjectSpacePos(float3(AimPointAxis(f[0], m.mins.x, m.maxs.x), AimPointAxis(f[1], m.mins.y, m.maxs.y), AimPointAxis(f[2], m.mins.z, m.maxs.z)));
		return true;
	}
	const size_t p = u.model->FindPieceOffset(n);
	if (p == size_t(-1) || !u.localModel.HasPiece(static_cast<int>(p))) return false;
	out = u.GetObjectSpacePos(u.localModel.GetRawPiecePos(static_cast<int>(p)));
	return true;
}

// one aim cycle: draw the entry to aim at on this target, or -1 for the stock aim point. Draws from the synced RNG
// only when the target lists entries.
inline int Pick(const CUnit* target, const WeaponDef& wd) {
	if (target == nullptr || target->unitDef == nullptr || target->unitDef->kt1AimPieces.empty()) return -1;
	std::vector<int> ids;
	std::vector<float> ys;
	float3 pos;
	for (int i = 0; i < static_cast<int>(target->unitDef->kt1AimPieces.size()); ++i) {
		if (!EntryPos(*target, i, pos)) continue;
		ids.push_back(i);
		ys.push_back(pos.y);
	}
	if (ids.empty()) return -1;
	const int k = Core::Projectiles::PickAimPiece(ys, wd.waterweapon, gsRNG.NextInt());
	return (k < 0) ? -1 : ids[k];
}

// the shift from the target's stock aim point to the chosen entry (zero without one)
inline float3 Offset(const CUnit* target, int entry) {
	float3 pos;
	if (target == nullptr || target->unitDef == nullptr || !EntryPos(*target, entry, pos)) return ZeroVector;
	return pos - target->aimPos;
}

} // namespace KT1::Rules::AimBones

#endif
