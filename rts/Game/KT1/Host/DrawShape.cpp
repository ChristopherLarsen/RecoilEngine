/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: a unit def's model drawn by draw code (DrawShape.h; LUA-FREE D15; LuaOpenGL.cpp GLObjectShape's path).

#include "Game/KT1/Host/DrawShape.h"

#include "Rendering/Common/ModelDrawer.h"
#include "Rendering/Units/UnitDrawer.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureDefHandler.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"

namespace KT1::DrawShape {

static bool Draw(const SolidObjectDef* def, int team, bool rawState, bool opaque) {
	if (def == nullptr || def->LoadModel() == nullptr) return false;
	ScopedModelDrawerImpl<CUnitDrawer> legacy(true, false);
	if (opaque) unitDrawer->DrawIndividualDefOpaque(def, team, rawState, false);
	else unitDrawer->DrawIndividualDefAlpha(def, team, rawState, false);
	return true;
}

bool UnitDef(int defId, int team, bool rawState, bool opaque) {
	return unitDefHandler != nullptr && Draw(unitDefHandler->GetUnitDefByID(defId), team, rawState, opaque);
}

bool FeatureDef(int defId, int team, bool rawState, bool opaque) {
	return featureDefHandler != nullptr && Draw(featureDefHandler->GetFeatureDefByID(defId), team, rawState, opaque);
}

} // namespace KT1::DrawShape
