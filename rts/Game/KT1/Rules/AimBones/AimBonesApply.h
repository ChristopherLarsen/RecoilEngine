/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 aim points on live weapons (port 06-072; rule in Core/Projectiles/AimBones.h). Header-only adapter for Weapon.cpp.
// The weapon's chosen piece (a model piece index, -1: none) is saved in CWeapon::kt1AimPiece. The names
// come from the unit def; nothing is kept between matches.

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

// the model piece indices a unit's def lists in customParams.target_pieces (empty: no list or no such pieces)
inline std::vector<int> Pieces(const CUnit& u) {
	std::vector<int> out;
	if (u.model == nullptr) return out;
	for (const std::string& n : u.unitDef->kt1AimPieces) {
		const size_t i = u.model->FindPieceOffset(n);
		if (i != size_t(-1)) out.push_back(static_cast<int>(i));
	}
	return out;
}

inline float3 PieceWorldPos(const CUnit& u, int piece) {
	return u.GetObjectSpacePos(u.localModel.GetRawPiecePos(piece));
}

// one aim cycle: draw the piece to aim at on this target, or -1 for the stock aim point. Draws from the synced RNG
// only when the target lists pieces.
inline int Pick(const CUnit* target, const WeaponDef& wd) {
	if (target == nullptr || target->unitDef == nullptr) return -1;
	const std::vector<int> ps = Pieces(*target);
	if (ps.empty()) return -1;
	std::vector<float> ys;
	ys.reserve(ps.size());
	for (int p : ps) ys.push_back(target->localModel.HasPiece(p) ? PieceWorldPos(*target, p).y : 0.0f);
	const int k = Core::Projectiles::PickAimPiece(ys, wd.waterweapon, gsRNG.NextInt());
	return (k < 0) ? -1 : ps[k];
}

// the shift from the target's stock aim point to the chosen piece (zero without one)
inline float3 Offset(const CUnit* target, int piece) {
	if (piece < 0 || target == nullptr || !target->localModel.HasPiece(piece)) return ZeroVector;
	return PieceWorldPos(*target, piece) - target->aimPos;
}

} // namespace KT1::Rules::AimBones

#endif
