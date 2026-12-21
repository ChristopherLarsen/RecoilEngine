/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: what the local viewer may know of a unit or feature: LuaUI's own rules (LuaUtils::IsAllyUnit and friends;
// CLuaUI::UpdateTeams: a full view reads everything, else the local ally team). For Host/ only: it includes Sim/.

#ifndef KT1_HOST_VIEWERRULES_H
#define KT1_HOST_VIEWERRULES_H

#include "Game/GlobalUnsynced.h"
#include "Game/KT1/Core/DrawHost/ViewerSight.h"
#include "Sim/Features/Feature.h"
#include "Sim/Misc/TeamHandler.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"

namespace KT1::ViewerRules {

static_assert(LOS_INLOS == Core::DrawHost::SIGHT_NOW && LOS_INRADAR == Core::DrawHost::SIGHT_RADAR
	&& LOS_PREVLOS == Core::DrawHost::SIGHT_BEFORE && LOS_CONTRADAR == Core::DrawHost::SIGHT_TRACKED);

inline bool ReadsAsAlly(const CUnit& u) { return gu->spectatingFullView || u.allyteam == gu->myAllyTeam; }

// IsUnitVisible, and a remembered structure (INT-006 v4 R1): the unit exists for the viewer
inline bool Seen(const CUnit& u) {
	return ReadsAsAlly(u) || (teamHandler.IsValidAllyTeam(gu->myAllyTeam)
		&& Core::DrawHost::Exists(u.losStatus[gu->myAllyTeam], u.unitDef->IsImmobileUnit()));
}

// IsUnitInLos
inline bool InSight(const CUnit& u) { return ReadsAsAlly(u) || (teamHandler.IsValidAllyTeam(gu->myAllyTeam) && (u.losStatus[gu->myAllyTeam] & LOS_INLOS) != 0); }

// IsUnitTyped: in sight, or seen before and not lost from radar since; a structure seen before stays typed
inline bool Typed(const CUnit& u) {
	if (ReadsAsAlly(u)) return true;
	if (!teamHandler.IsValidAllyTeam(gu->myAllyTeam)) return false;
	return Core::DrawHost::TypeKnown(u.losStatus[gu->myAllyTeam], u.unitDef->IsImmobileUnit());
}

// GetUnitDefID: the def id the viewer may know, 0 when the type is unknown
inline int DefId(const CUnit& u) {
	if (ReadsAsAlly(u)) return u.unitDef->id;
	if (!Typed(u)) return 0;
	return (u.unitDef->decoyDef != nullptr) ? u.unitDef->decoyDef->id : u.unitDef->id;
}

// IsFeatureVisible
inline bool Seen(const CFeature& f) { return gu->spectatingFullView || (teamHandler.IsValidAllyTeam(gu->myAllyTeam) && f.IsInLosForAllyTeam(gu->myAllyTeam)); }

} // namespace KT1::ViewerRules

#endif
