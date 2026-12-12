/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
#include "MoveTypeFactory.h"
#include "MoveDefHandler.h"
#include "StrafeAirMoveType.h"
#include "HoverAirMoveType.h"
#include "GroundMoveType.h"
#include "SupComAirMoveType.h"
#include "SupComGroundMoveType.h"
#include "StaticMoveType.h"
#include "ScriptMoveType.h"

#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "MoveTypeStorage.h"
static_assert(MOVETYPE_BUFFER_BYTES == UNIT_AMT_BUFFER_BYTES && MOVETYPE_BUFFER_ALIGN == UNIT_AMT_BUFFER_ALIGN, "Unit.h amtMemBuffer out of step with MoveTypeStorage.h");

#include "System/Misc/TracyDefs.h"

void MoveTypeFactory::InitStatic() {
	RECOIL_DETAILED_TRACY_ZONE;
	static_assert(sizeof(CGroundMoveType) >= sizeof(CStrafeAirMoveType), "");
	static_assert(sizeof(CGroundMoveType) >= sizeof(CHoverAirMoveType ), "");
	static_assert(sizeof(CGroundMoveType) >= sizeof(CStaticMoveType   ), "");
	static_assert(sizeof(CGroundMoveType) >= sizeof(CScriptMoveType   ), "");
}

AMoveType* MoveTypeFactory::GetMoveType(CUnit* unit, const UnitDef* ud) {
	RECOIL_DETAILED_TRACY_ZONE;
	static_assert(sizeof(CGroundMoveType) <= sizeof(unit->amtMemBuffer), "");
	static_assert(sizeof(CSupComGroundMoveType) <= sizeof(unit->amtMemBuffer), "");
	static_assert(sizeof(CSupComAirMoveType) <= sizeof(unit->amtMemBuffer), "");
	static_assert(sizeof(CScriptMoveType) <= sizeof(unit->smtMemBuffer), "");
	static_assert(alignof(CGroundMoveType) <= MOVETYPE_BUFFER_ALIGN && alignof(CSupComGroundMoveType) <= MOVETYPE_BUFFER_ALIGN && alignof(CSupComAirMoveType) <= MOVETYPE_BUFFER_ALIGN, "");

	if (ud->IsGroundUnit()) {
		// mobile ground-unit
		assert(!ud->canfly);
		assert(ud->pathType != -1u);
		assert(unit->moveDef == nullptr);

		unit->moveDef = moveDefHandler.GetMoveDefByPathType(ud->pathType);

		// continuous-time ground movement, chosen per unit definition (customParams.supcom_move)
		if (CSupComGroundMoveType::IsWantedBy(ud))
			return (new (unit->amtMemBuffer) CSupComGroundMoveType(unit));

		return (new (unit->amtMemBuffer) CGroundMoveType(unit));
	}

	if (ud->IsAirUnit()) {
		// mobile air-unit
		assert(ud->canfly);
		assert(ud->pathType == -1u);
		assert(unit->moveDef == nullptr);

		// continuous-time air movement, chosen per unit definition (customParams.supcom_air)
		if (CSupComAirMoveType::IsWantedBy(ud))
			return (new (unit->amtMemBuffer) CSupComAirMoveType(unit));

		if (ud->IsStrafingAirUnit())
			return (new (unit->amtMemBuffer) CStrafeAirMoveType(unit));

		// flying builders, transports, gunships
		return (new (unit->amtMemBuffer) CHoverAirMoveType(unit));
	}

	// unit is immobile (but not necessarily a structure)
	assert(ud->IsImmobileUnit());
	return (new (unit->amtMemBuffer) CStaticMoveType(unit));
}

AMoveType* MoveTypeFactory::GetScriptMoveType(CUnit* unit) {
	RECOIL_DETAILED_TRACY_ZONE;
	return (new (unit->smtMemBuffer) CScriptMoveType(unit));
}

