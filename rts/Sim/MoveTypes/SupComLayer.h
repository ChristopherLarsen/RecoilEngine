/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// 02-035/037-040: the same layer for synced reads, intel and target checks.
#pragma once

#include "Game/KT1/Core/Move/LayerTransition.h"
#include "Game/KT1/Core/Targeting/TargetPick.h"
#include "Map/Ground.h"
#include "Sim/MoveTypes/AAirMoveType.h"
#include "Sim/MoveTypes/SupComGroundMoveType.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"

namespace SupComLayer {

inline const char* StaticName(const CUnit& unit, bool synced = true) {
	const float terrain = CGround::GetHeightReal(unit.pos.x, unit.pos.z, synced);
	const auto& def = *unit.unitDef;
	if (terrain >= 0.0f) return "land";
	const auto it = def.customParams.find("build_on");
	const std::string_view layers = it != def.customParams.end() ? std::string_view(it->second) : std::string_view{};
	return KT1::Core::Move::LayerTransition::StructureLayer(terrain, def.floatOnWater, layers);
}

inline const char* AirName(const AAirMoveType& air) {
	return air.aircraftState == AAirMoveType::AIRCRAFT_LANDED ? "land" : "air";
}

inline const char* Name(const CUnit& unit) {
	if (const auto* ground = dynamic_cast<const CSupComGroundMoveType*>(unit.moveType))
		return ground->GetLayerName();
	if (unit.unitDef->canfly) {
		const auto* air = dynamic_cast<const AAirMoveType*>(unit.moveType);
		return air != nullptr ? AirName(*air) : "air";
	}
	return StaticName(unit);
}

// the layer a gun's own choice goes by (RR-20). PARITY:lua/sim/Unit.lua:3399 a unit aboard has its transport's layer
inline bool PickedAsAir(const CUnit& unit) {
	const CUnit* carrier = &unit;
	while (carrier->GetTransporter() != nullptr) carrier = carrier->GetTransporter();
	return KT1::Core::Targeting::PickLayerAir(std::string_view(Name(unit)) == "air", carrier != &unit, std::string_view(Name(*carrier)) == "air");
}

} // namespace SupComLayer
