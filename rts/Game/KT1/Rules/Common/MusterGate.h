/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
// KT1: match the installed gate, so old games and all other factories keep their build pieces and decks.
#pragma once

#include "Game/KT1/Core/Move/MusterGate.h"
#include "Game/KT1/Rules/Common/DefParams.h"
#include "Game/KT1/Core/Move/RaisedPlatform.h"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"

#include <span>

namespace KT1::MusterGate {

inline constexpr const char* GATE_DEF = "t3_gate_a";
inline constexpr const char* HADEAN_DEF = "t3_gate_z";
inline bool IsGate(const UnitDef& def) { return def.name == GATE_DEF || def.name == HADEAN_DEF; }

// Deck() is empty for every unit of any other def
inline bool MayCarryDeck(const UnitDef& def) { return !def.raisedPlatforms.empty() || IsGate(def); }

inline int Pad(const CUnit* gate) {
	if (gate == nullptr || gate->unitDef == nullptr || !IsGate(*gate->unitDef) || !gate->localModel.Initialized())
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
	const bool matches = gate->unitDef->name == HADEAN_DEF
		? Core::MusterGate::Hadean::Markers(y, z) : Core::MusterGate::Markers(y, z);
	return matches ? pad : -1;
}

inline std::span<const float> Deck(const CUnit* gate, const CUnit* mover) {
	if (gate == nullptr || gate->unitDef == nullptr) return {};
	if (gate->immobile && mover != nullptr && mover->unitDef != nullptr && Pad(gate) >= 0) {
		if (gate->unitDef->name == HADEAN_DEF) {
			if (DefParams::Is(*mover->unitDef, "art_model", "t3_land_deputy_z"))
				return Core::MusterGate::Hadean::QUADS;
		} else if (DefParams::Is(*mover->unitDef, "art_model", "t3_land_deputy_a")) {
			return Core::MusterGate::QUADS;
		}
	}
	return gate->unitDef->raisedPlatforms;
}

inline bool OnBridge(const CUnit* gate, const CUnit* mover) {
	return gate != nullptr && gate->unitDef != nullptr && gate->unitDef->name == HADEAN_DEF
	    && Deck(gate, mover).data() == Core::MusterGate::Hadean::QUADS;
}

// The normal follows the gate's facing, even when the deputy approaches diagonally.
// Apply after heading changes. Settle back to upright at the toe without changing XZ orders.
inline bool Surface(const CUnit& gate, const float3& pos, float ground, bool driven, float& height, float3& normal) {
	namespace MG = Core::MusterGate;
	const float dx = pos.x - gate.pos.x, dz = pos.z - gate.pos.z;
	const int facing = gate.buildFacing;
	const float fx = (facing == 1) - (facing == 3), fz = (facing == 0) - (facing == 2);
	const float z = dx * fx + dz * fz;
	const float x = dx * fz - dz * fx;
	const bool bridge = gate.unitDef->name == HADEAN_DEF;
	const bool centerLane = std::abs(x) <= (bridge ? MG::Hadean::W : MG::HALF_WIDTH);
	// Keep sampling until both heels have left the ramp. One radius beyond
	// the reach of a sole restores flat contact at the end of a normal step.
	const bool ramp = centerLane && z >= MG::CREST && z <= MG::TOE + 2 * MG::SOLE_RADIUS;
	if (bridge) {
		if (!centerLane || std::abs(z) > MG::Hadean::TOE + MG::SOLE_RADIUS) return false;
	} else if (!ramp && Core::Move::Lift(MG::QUADS, std::size(MG::QUADS), gate.pos.x, gate.pos.z, pos.x, pos.z, facing) <= 0)
		return false;
	const auto pose = bridge ? MG::Hadean::Support(z, driven) : centerLane ? MG::Support(z) : MG::Contact{MG::HEIGHT, 0};
	height = pose.lift > 0 ? std::max(ground, gate.pos.y + pose.lift) : ground;
	normal = float3{fx * pose.slope, 1.0f, fz * pose.slope}.Normalize();
	return true;
}

} // namespace KT1::MusterGate
