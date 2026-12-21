/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: use the same factory surface for movement, obstacle queries and scripted exits.
#pragma once

#include "Game/KT1/Core/Move/RaisedPlatform.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"

namespace KT1 {

inline bool IsHatchery(const UnitDef& def) {
	return DefParams::Is(def, "art_model", "t1_fac_land_x");
}

struct FactoryDeck {
	explicit FactoryDeck(const CUnit* unit): owner(unit) {
		// QueryBuildInfo uses base. Read its bind height so animation cannot
		// change the contact surface. R1 has a ground pivot and keeps its strips.
		if (owner == nullptr || owner->unitDef == nullptr || !IsHatchery(*owner->unitDef) || !owner->localModel.Initialized())
			return;
		if (const auto* base = owner->localModel.GetRoot()->original)
			platen = base->offset.y;
	}

	float Lift(float x, float z) const {
		if (owner == nullptr || owner->unitDef == nullptr) return 0.0f;
		const auto& q = owner->unitDef->raisedPlatforms;
		return Core::Move::Lift(q.data(), int(q.size()), owner->pos.x, owner->pos.z, x, z, owner->buildFacing, platen);
	}

	const CUnit* owner;
	float platen = 0.0f;
};

} // namespace KT1
