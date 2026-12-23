/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 aim points on live weapons (port 06-072; rule in Core/Projectiles/AimBones.h). Header-only adapter for Weapon.cpp.
// The weapon's choice is saved in CWeapon::kt1AimPiece: a model piece index, -1 for none, or -2-i for entry i of
// the target def's list when that entry is a "@x;y;z" point. The entries come from the unit def; nothing is kept
// between matches.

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

// the world position of a choice (a piece index, or -2-i for the point in entry i); false: none
inline bool ChoicePos(const CUnit& u, int choice, float3& out) {
	if (u.model == nullptr || u.unitDef == nullptr || choice == -1) return false;
	if (choice >= 0) {
		if (!u.localModel.HasPiece(choice)) return false;
		out = u.GetObjectSpacePos(u.localModel.GetRawPiecePos(choice));
		return true;
	}
	const int i = -2 - choice;
	float f[3];
	if (i >= static_cast<int>(u.unitDef->kt1AimPieces.size()) || !Core::Projectiles::ParseAimPoint(u.unitDef->kt1AimPieces[i], f)) return false;
	using Core::Projectiles::AimPointAxis;
	const S3DModel& m = *u.model;
	out = u.GetObjectSpacePos(float3(AimPointAxis(f[0], m.mins.x, m.maxs.x), AimPointAxis(f[1], m.mins.y, m.maxs.y), AimPointAxis(f[2], m.mins.z, m.maxs.z)));
	return true;
}

// one aim cycle: draw what to aim at on this target, or -1 for the stock aim point. Draws from the synced RNG only
// when the target lists entries the model has.
inline int Pick(const CUnit* target, const WeaponDef& wd) {
	if (target == nullptr || target->unitDef == nullptr || target->model == nullptr) return -1;
	std::vector<int> choices;
	std::vector<float> ys;
	float f[3];
	float3 pos;
	for (int i = 0; i < static_cast<int>(target->unitDef->kt1AimPieces.size()); ++i) {
		const std::string& n = target->unitDef->kt1AimPieces[i];
		int choice = -2 - i;
		if (!Core::Projectiles::ParseAimPoint(n, f)) {
			const size_t p = target->model->FindPieceOffset(n);
			if (p == size_t(-1)) continue;
			choice = static_cast<int>(p);
		}
		if (!ChoicePos(*target, choice, pos)) continue;
		choices.push_back(choice);
		ys.push_back(pos.y);
	}
	if (choices.empty()) return -1;
	const int k = Core::Projectiles::PickAimPiece(ys, wd.waterweapon, gsRNG.NextInt());
	return (k < 0) ? -1 : choices[k];
}

// the shift from the target's stock aim point to the choice (zero without one)
inline float3 Offset(const CUnit* target, int choice) {
	float3 pos;
	if (target == nullptr || !ChoicePos(*target, choice, pos)) return ZeroVector;
	return pos - target->aimPos;
}

} // namespace KT1::Rules::AimBones

#endif
