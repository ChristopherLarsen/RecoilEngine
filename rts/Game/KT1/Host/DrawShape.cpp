/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: a unit def's model drawn by draw code (DrawShape.h; LUA-FREE D15; LuaOpenGL.cpp GLObjectShape's path).

#include "Game/KT1/Host/DrawShape.h"

#include "Rendering/Common/ModelDrawer.h"
#include "Rendering/Units/UnitDrawer.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"

namespace KT1::DrawShape {

bool UnitDef(int defId, int team, bool rawState, bool opaque) {
	if (unitDefHandler == nullptr) return false;
	const ::UnitDef* def = unitDefHandler->GetUnitDefByID(defId);
	if (def == nullptr || def->LoadModel() == nullptr) return false;
	ScopedModelDrawerImpl<CUnitDrawer> legacy(true, false);
	if (opaque) unitDrawer->DrawIndividualDefOpaque(def, team, rawState, false);
	else unitDrawer->DrawIndividualDefAlpha(def, team, rawState, false);
	return true;
}

} // namespace KT1::DrawShape
