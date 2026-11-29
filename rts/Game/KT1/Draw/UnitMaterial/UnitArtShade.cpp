/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UNITDRAW D06b: UnitArtShade.h. Which texture batches are ours is Core/UnitMaterial/ArtTable.h (the unit shader
// gadget's def pass); a batch whose definitions disagree keeps the stock shading and is logged.

#include "UnitArtShade.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

#include "Game/GameSetup.h"
#include "Game/KT1/Core/UnitMaterial/ArtTable.h"
#include "Game/KT1/Draw/UnitMaterial/UnitMaterialValues.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/Models/3DModel.hpp"
#include "Rendering/Models/IModelParser.h"
#include "Rendering/Shaders/Shader.h"
#include "Rendering/Textures/NamedTextures.h"
#include "Sim/Units/UnitDef.h"          // KT1 lint: allow draw-sim-include the table is made from the unit definitions, once
#include "Sim/Units/UnitDefHandler.h"   // KT1 lint: allow draw-sim-include the table is made from the unit definitions, once
#include "System/Log/ILog.h"

namespace KT1::UnitArtShade {
namespace {

namespace UM = Core::UnitMaterial;

struct State {
	std::vector<std::string> normalByType;    // by texture type; empty: the stock shading
	float emissive = 0.0f, env = 0.0f;
	bool made = false, on = false, bound = false, used = false;
};
State s;

std::string Param(const UnitDef& def, const std::string& key) {
	const auto it = def.customParams.find(key);
	return (it != def.customParams.end()) ? it->second : std::string();
}

void Make() {
	const KT1::UnitMaterial::UnitMaterialConfig config;      // the defaults: art_unit's values
	s.emissive = config.emissive_gain;
	s.env = config.env_amount;
	const auto& options = CGameSetup::GetModOptions();
	if (const auto at = options.find("art_env"); at != options.end() && !at->second.empty())
		s.env = static_cast<float>(std::atof(at->second.c_str()));

	std::vector<UM::ArtDef> defs;
	for (const UnitDef& def : unitDefHandler->GetUnitDefsVec()) {
		if (def.id <= 0)
			continue;
		const S3DModel* model = def.LoadModel();
		if (model == nullptr || model->type == MODELTYPE_3DO)
			continue;
		const std::string path = modelLoader.FindModelPath(def.modelName);
		defs.push_back({def.id, model->textureType, Param(def, config.shader_param) == "1", Param(def, "art_model"),
			path.empty() ? def.modelName : path});
	}
	s.normalByType.clear();
	int shaded = 0;
	for (const UM::ArtType& t : UM::BuildArtTable(std::move(defs))) {
		if (t.fault != UM::ArtFault::None) {
			LOG_L(L_WARNING, "[KT1] UnitMaterial shading: texture type %d keeps the stock shading (definitions %d and %d %s)",
				t.textureType, t.defId, t.faultDefId,
				(t.fault == UM::ArtFault::Mixed) ? "mix our shading and the stock one" : "name two normal maps");
			continue;
		}
		if (t.textureType < 0)
			continue;
		if (CNamedTextures::GetInfo(t.normalMap, true) == nullptr) {
			LOG_L(L_WARNING, "[KT1] UnitMaterial shading: no normal map %s", t.normalMap.c_str());
			continue;
		}
		if (static_cast<size_t>(t.textureType) >= s.normalByType.size())
			s.normalByType.resize(t.textureType + 1);
		s.normalByType[t.textureType] = t.normalMap;
		shaded++;
	}
	LOG("[KT1] UnitMaterial shading in the engine: %d texture type(s)", shaded);
	s.made = true;
}

} // namespace

void SetOn(bool on) {
	if (on && !s.made && unitDefHandler != nullptr)
		Make();
	s.on = on && s.made;
}

void Reset() { s = State(); }

void BindType(Shader::IProgramObject* shader, int modelType, int textureType) {
	if (!s.on || shader == nullptr)
		return;
	const bool ours = modelType != MODELTYPE_3DO && textureType >= 0 &&
		static_cast<size_t>(textureType) < s.normalByType.size() && !s.normalByType[textureType].empty();
	shader->SetUniform("kt1ArtShading", ours ? 1 : 0);
	s.used = true;
	if (!ours)
		return;
	shader->SetUniform("kt1ArtEmissive", s.emissive);
	shader->SetUniform("kt1ArtEnv", s.env);
	glActiveTexture(GL_TEXTURE0 + NORMAL_UNIT);
	s.bound = CNamedTextures::Bind(s.normalByType[textureType]) || s.bound;
	glActiveTexture(GL_TEXTURE0);
}

void End(Shader::IProgramObject* shader) {
	if (!s.used || shader == nullptr)
		return;
	shader->SetUniform("kt1ArtShading", 0);
	s.used = false;
	if (!s.bound)
		return;
	glActiveTexture(GL_TEXTURE0 + NORMAL_UNIT);
	glBindTexture(GL_TEXTURE_2D, 0);
	glActiveTexture(GL_TEXTURE0);
	s.bound = false;
}

} // namespace KT1::UnitArtShade
