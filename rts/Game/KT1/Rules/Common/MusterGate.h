/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
// KT1: match the installed gate, so old games and all other factories keep their build pieces and decks.
#pragma once

#include "Game/KT1/Core/Move/MusterGate.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Core/Move/RaisedPlatform.h"
#include "Map/Ground.h"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"

#include <span>

namespace KT1::MusterGate {

inline int Pad(const CUnit* gate) {
	if (gate == nullptr || gate->unitDef == nullptr || gate->unitDef->name != "t3_gate_a" || !gate->localModel.Initialized())
		return -1;
	int pad = -1;
	float y = 0, z = 0;
	for (const auto& piece: gate->localModel.pieces) {
		if (piece.parent != gate->localModel.GetRoot() || piece.original == nullptr) continue;
		const auto& p = *piece.original;
		if (p.name == "pad" && p.offset.x == 0 && p.offset.z == 0) {
			pad = static_cast<int>(piece.GetScriptPieceIndex());
			y = p.offset.y;
		}
		if (p.name == "exit" && p.offset.x == 0 && p.offset.y == 0)
			z = p.offset.z;
	}
	return Core::MusterGate::Markers(y, z) ? pad : -1;
}

inline std::span<const float> Deck(const CUnit* gate, const CUnit* mover) {
	if (gate == nullptr || gate->unitDef == nullptr) return {};
	if (gate->immobile && Pad(gate) >= 0 && mover != nullptr && mover->unitDef != nullptr
	    && DefParams::Is(*mover->unitDef, "art_model", "t3_land_deputy_a"))
		return Core::MusterGate::QUADS;
	return gate->unitDef->raisedPlatforms;
}

// The normal follows the gate's facing, even when the deputy approaches diagonally.
// Apply after heading changes. Settle back to upright at the toe without changing XZ orders.
inline bool Snap(const CUnit& gate, CUnit& mover, float& contactLift) {
	namespace MG = Core::MusterGate;
	const float3 pos = mover.pos;
	const float dx = pos.x - gate.pos.x, dz = pos.z - gate.pos.z;
	const int facing = gate.buildFacing;
	const float fx = (facing == 1) - (facing == 3), fz = (facing == 0) - (facing == 2);
	const float z = dx * fx + dz * fz;
	const float x = dx * fz - dz * fx;
	const bool centerLane = std::abs(x) <= MG::HALF_WIDTH;
	// Keep sampling until both heels have left the ramp. One radius beyond
	// the reach of a sole restores flat contact at the end of a normal step.
	const bool ramp = centerLane && z >= MG::CREST && z <= MG::TOE + 2 * MG::SOLE_RADIUS;
	if (!ramp && Core::Move::Lift(MG::QUADS, std::size(MG::QUADS), gate.pos.x, gate.pos.z, pos.x, pos.z, facing) <= 0)
		return false;
	const auto pose = centerLane ? MG::Support(z) : MG::Contact{MG::HEIGHT, 0};
	const float ground = CGround::GetHeightReal(pos.x, pos.z);
	const float y = pose.lift > 0 ? std::max(ground, gate.pos.y + pose.lift) : ground;
	mover.Move(UpVector * (y - pos.y), true);
	contactLift = Core::Move::ContactLift(mover.pos.y, ground, false);
	mover.UpdateDirVectors(float3{fx * pose.slope, 1.0f, fz * pose.slope}.Normalize());
	mover.UpdateMidAndAimPos();
	return true;
}

} // namespace KT1::MusterGate
