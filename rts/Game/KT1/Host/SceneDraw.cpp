/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "SceneDraw.h"
#include "ViewerRules.h"

#include <string>

#include "Rendering/Models/3DModelPiece.hpp"
#include "Rendering/Models/LocalModel.hpp"
#include "Rendering/Models/LocalModelPiece.hpp"
#include "Game/KT1/Rules/Economy/EconomyApi.h"

#include "Game/Camera.h"
#include "Game/GlobalUnsynced.h"
#include "Game/TraceRay.h"
#include "Rendering/GL/myGL.h"
#include "Sim/Units/Unit.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"

namespace KT1::SceneDraw {

bool UnitModel(int unitId) {
	const CUnit* unit = unitHandler.GetUnit(unitId);
	if (unit == nullptr || !unit->model) return false;
	// DrawIndividual enters the opaque pass and turns depth writes back on. A silhouette must
	// test against the existing world depth without replacing it or changing the flat colour.
	glPushMatrix();
	glMultMatrixf(unit->GetTransformMatrix());
	unit->localModel.Draw();
	glPopMatrix();
	return true;
}

bool Obscured(int unitId, float clearance) {
	const CUnit* unit = unitHandler.GetUnit(unitId);
	if (!unit) return false;
	const float3 eye = camera->GetPos();
	const float3 ray = unit->drawMidPos - eye;
	const float length = ray.Length();
	if (length <= clearance) return false;
	const CUnit* blocker = nullptr;
	const CFeature* feature = nullptr;
	const float hit = TraceRay::GuiTraceRay(eye, ray / length, length, unit, blocker, feature, false, false, true);
	if (hit < 0.0f || hit + clearance >= length) return false;
	if (!blocker) return true;   // visible feature or ground
	return !blocker->noDraw && !blocker->GetIsIcon() && !blocker->IsInVoid() &&
		(gu->spectatingFullView || (blocker->losStatus[gu->myAllyTeam] & LOS_INLOS) != 0);
}

bool Economy(int unitId, Flow& out) {
	const CUnit* unit = unitHandler.GetUnit(unitId);
	if (unit == nullptr) return false;
	Core::Economy::UnitRates rates;
	if (KT1::Economy::ReadRates(unitId, rates)) {
		out = {rates.made.m, rates.used.m, rates.made.e, rates.used.e};
		return true;
	}
	out = {unit->resourcesMake.metal, unit->resourcesUse.metal, unit->resourcesMake.energy, unit->resourcesUse.energy};
	return true;
}

bool StockModelVisible(int unitId, int defId, int team) {
	const CUnit* u = unitHandler.GetUnit(unitId);
	if (u == nullptr || !u->model || u->isDead || u->beingBuilt || u->noDraw || u->IsInVoid() || u->GetIsIcon()) return false;
	if (u->team != team || u->unitDef->id != defId || !ViewerRules::ReadsAsAlly(*u) || !ViewerRules::InSight(*u)) return false;
	// Do not mark a suppressed model, a shadow-only pass or a cloaked structure.
	return u->HasDrawFlag(DrawFlags::SO_OPAQUE_FLAG) && (u->engineDrawMask & DrawFlags::SO_OPAQUE_FLAG) != 0;
}

Store StoreOf(int defId) {
	const UnitDef* def = unitDefHandler->GetUnitDefByID(defId);
	if (def == nullptr || !def->IsImmobileUnit()) return {};
	if (def->IsFactoryUnit() && def->IsBuildingUnit() && !def->buildOptions.empty() && def->name.starts_with("t")) {
		const auto it = def->customParams.find("pm_desc");
		if (it != def->customParams.end() && it->second.find(";a_lights=1;") != std::string::npos)
			return {false, false, true};
	}
	if (def->HasWeapons() || !def->buildOptions.empty()) return {};
	return {def->storage.metal > 0.0f, def->storage.energy > 0.0f && !def->customParams.contains("kt1_visionpoints_rv_r")};
}

void DrawFactoryLamp(int unitId, int defId, int team) {
	if (!StockModelVisible(unitId, defId, team)) return;
	const CUnit* u = unitHandler.GetUnit(unitId);
	if (u == nullptr || !u->activated) return;
	for (const LocalModelPiece& lamp: u->localModel.pieces) {
		if (!lamp.original || lamp.original->name != "lamp1") continue;
		if (!lamp.GetScriptVisible() || !lamp.original->HasGeometryData()) return;
		// The normal model owns the blink and the pose. Only tint the lit geometry.
		glPushAttrib(GL_CURRENT_BIT | GL_ENABLE_BIT | GL_POLYGON_BIT);
		glEnable(GL_POLYGON_OFFSET_FILL);
		glPolygonOffset(-1.0f, -1.0f); // DESIGN: avoid coplanar depth fighting
		glColor4f(1.0f, 0.08f, 0.03f, 0.85f); // DESIGN: red shortage tint
		glPushMatrix();
		glMultMatrixf(u->GetTransformMatrix());
		lamp.Draw();
		glPopMatrix();
		glPopAttrib();
		return;
	}
}

} // namespace KT1::SceneDraw
