/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: a unit def's model drawn by draw code (DrawShape.h; LUA-FREE D15; LuaOpenGL.cpp GLObjectShape's path).

#include "Game/KT1/Host/DrawShape.h"

#include "Rendering/Common/ModelDrawer.h"
#include "Rendering/Env/ISky.h"
#include "Rendering/Env/SunLighting.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/Models/3DModel.hpp"
#include "Rendering/Models/3DModelMisc.hpp"
#include "Rendering/Models/3DModelPiece.hpp"
#include "Rendering/Units/SupComModelCutoff.h"
#include "Rendering/Units/UnitDrawer.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureDefHandler.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Units/UnitHandler.h"

#include <cstdlib>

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

Copies::Copies() { S3DModelHelpers::BindLegacyAttrVBOs(); }
Copies::~Copies() { S3DModelHelpers::UnbindLegacyAttrVBOs(); }
void Copies::Draw(int defId) const {
	const auto* def = unitDefHandler != nullptr ? unitDefHandler->GetUnitDefByID(defId) : nullptr;
	const S3DModel* model = def != nullptr ? def->LoadModel() : nullptr;
	if (model == nullptr) return;
	for (const S3DModelPiece* piece: model->pieceObjects) piece->DrawStaticLegacy(false, true);   // as S3DModel::DrawStatic
}

bool FeatureDef(int defId, int team, bool rawState, bool opaque) {
	return featureDefHandler != nullptr && Draw(featureDefHandler->GetFeatureDefByID(defId), team, rawState, opaque);
}

void SunLit(const std::array<float, 3>& colour, float alpha) {
	glColor4f(colour[0], colour[1], colour[2], alpha);             // without a sun: flat
	const auto* sky = ISky::GetSky().get();
	if (sky == nullptr || sky->GetLight() == nullptr) return;
	const float4& dir = sky->GetLight()->GetLightDir();
	const float4& ambient = sunLighting->modelAmbientColor;
	const float4& diffuse = sunLighting->modelDiffuseColor;
	const float at[4] = {dir.x, dir.y, dir.z, 0.0f};              // 0: a direction, not a place
	const float amb[4] = {ambient.x, ambient.y, ambient.z, 1.0f}, dif[4] = {diffuse.x, diffuse.y, diffuse.z, 1.0f};
	const float none[4] = {0.0f, 0.0f, 0.0f, 1.0f};
	const float paint[4] = {colour[0], colour[1], colour[2], alpha};
	for (int i = 1; i < 8; ++i) glDisable(GL_LIGHT0 + i);          // 8: GL's own lights
	glDisable(GL_COLOR_MATERIAL);
	glEnable(GL_LIGHTING);
	glEnable(GL_LIGHT0);
	glEnable(GL_NORMALIZE);
	glLightModeli(GL_LIGHT_MODEL_TWO_SIDE, GL_FALSE);
	glLightModelfv(GL_LIGHT_MODEL_AMBIENT, none);
	glLightfv(GL_LIGHT0, GL_POSITION, at);
	glLightfv(GL_LIGHT0, GL_AMBIENT, amb);
	glLightfv(GL_LIGHT0, GL_DIFFUSE, dif);
	glLightfv(GL_LIGHT0, GL_SPECULAR, none);
	glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE, paint);
	glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, none);
	glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, none);
}

Rise RiseOf(int defId) {
	const auto* def = unitDefHandler != nullptr ? unitDefHandler->GetUnitDefByID(defId) : nullptr;
	if (def == nullptr) return {};
	const auto number = [def](const char* key) {
		const auto found = def->customParams.find(key);
		return found == def->customParams.end() ? 0.0f : std::strtof(found->second.c_str(), nullptr);
	};
	constexpr float ELMOS = 8.0f;                                  // DESIGN: a map unit
	Rise out;
	out.sizeY = number("pm_size_y") * ELMOS;
	if (out.sizeY <= 0.0f) out.sizeY = def->collisionVolume.GetScales().y;   // the commanders have no pm_size_y
	out.elevation = def->canfly ? def->wantedHeight : number("supcom_submarine") > 0.0f ? -number("supcom_dive_depth") : 0.0f;
	return out;
}

bool PastCutoff(int unitId, float x, float y, float z) {
	const auto* unit = unitHandler.GetUnit(unitId);
	return unit != nullptr && SupComModelCutoff::HideModel(unit, float3(x, y, z));
}

} // namespace KT1::DrawShape
