/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: use the same factory surface for movement, obstacle queries and scripted exits.
#pragma once

#include "Game/KT1/Core/Move/RaisedPlatform.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Rules/Common/MusterGate.h"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"

#include <span>
#include <string>

namespace KT1 {

inline bool IsHatchery(const UnitDef& def) {
	const std::string* model = DefParams::Find(def, "art_model");
	return model != nullptr && Core::Move::HatcheryModel(*model);
}

struct FactoryDeck {
	FactoryDeck(const CUnit* unit, const CUnit* mover): owner(unit), quads(MusterGate::Deck(unit, mover)) {
		// QueryBuildInfo uses base. Read its bind height so animation cannot
		// change the contact surface. R1 has a ground pivot and keeps its strips.
		if (owner == nullptr || owner->unitDef == nullptr || !IsHatchery(*owner->unitDef) || !owner->localModel.Initialized())
			return;
		if (const auto* base = owner->localModel.GetRoot()->original)
			platen = base->offset.y;
	}

	float Lift(float x, float z) const {
		if (quads.empty()) return 0.0f;
		return Core::Move::Lift(quads.data(), int(quads.size()), owner->pos.x, owner->pos.z, x, z, owner->buildFacing, platen);
	}

	const CUnit* owner;
	std::span<const float> quads; // the deck this mover uses
	float platen = 0.0f;
};

} // namespace KT1
