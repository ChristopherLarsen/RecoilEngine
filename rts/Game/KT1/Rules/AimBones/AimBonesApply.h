/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 aim points on live weapons (port 06-072; rule in Core/Projectiles/AimBones.h). Header-only adapter for Weapon.cpp.
// The weapon's chosen piece (a model piece index, -1: none) is saved in CWeapon::kt1AimPiece. Piece lists are
// resolved once per unit def; defs never change in a match, and the next match starts with an empty table.

#ifndef KT1_RULES_AIMBONES_AIMBONES_APPLY_H
#define KT1_RULES_AIMBONES_AIMBONES_APPLY_H

#include <unordered_map>
#include <vector>

#include "Game/KT1/Core/Projectiles/AimBones.h"
#include "Rendering/Models/3DModel.hpp"
#include "Sim/Misc/GlobalSynced.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Weapons/WeaponDef.h"
#include "System/SupComMatch.h"

namespace KT1::Rules::AimBones {

// the model piece indices a def lists in customParams.target_pieces (empty: no list or no such pieces)
inline const std::vector<int>& Pieces(const CUnit& u) {
	static SupComMatch::Table<std::unordered_map<const UnitDef*, std::vector<int>>> table;
	auto& cache = table.Now();
	const auto it = cache.find(u.unitDef);
	if (it != cache.end()) return it->second;
	std::vector<int>& out = cache[u.unitDef];
	const auto cp = u.unitDef->customParams.find("target_pieces");
	if (cp != u.unitDef->customParams.end() && u.model != nullptr) {
		for (const std::string& n : Core::Projectiles::SplitAimPieces(cp->second)) {
			const size_t i = u.model->FindPieceOffset(n);
			if (i != size_t(-1)) out.push_back(static_cast<int>(i));
		}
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
	const std::vector<int>& ps = Pieces(*target);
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
