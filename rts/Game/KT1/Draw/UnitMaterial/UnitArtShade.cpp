/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UNITDRAW D06b: UnitArtShade.h. Which texture batches are ours is Core/UnitMaterial/ArtTable.h (the unit shader
// gadget's def pass); a batch whose definitions disagree keeps the stock shading and is logged.

#include "UnitArtShade.h"
#include "NormalTexture.h"

#include <algorithm>
#include <cstdlib>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "Game/GameSetup.h"
#include "Game/KT1/Core/UnitMaterial/ArtTable.h"
#include "Game/KT1/Draw/WorldLooks/FactionTeamColor.h"
#include "Game/KT1/Draw/UnitMaterial/UnitMaterialValues.h"
#include "Rendering/GL/myGL.h"
#include "Rendering/GlobalRendering.h"
#include "Rendering/Models/3DModel.hpp"
#include "Rendering/Models/IModelParser.h"
#include "Rendering/Shaders/Shader.h"
#include "Rendering/Textures/NamedTextures.h"
#include "Rendering/Units/KT1PlainShadow.h"
#include "Sim/Misc/GlobalSynced.h"      // KT1 lint: allow draw-sim-include the step number, read only
#include "Sim/Units/Unit.h" // KT1 lint: allow draw-sim-include reads the draw unit and its local model
#include "Sim/Units/UnitDef.h"          // KT1 lint: allow draw-sim-include the table is made from the unit definitions, once
#include "Sim/Units/UnitDefHandler.h"   // KT1 lint: allow draw-sim-include the table is made from the unit definitions, once
#include "Sim/Units/UnitHandler.h"      // KT1 lint: allow draw-sim-include a product's factory, read only
#include "System/Log/ILog.h"

namespace KT1::UnitArtShade {
namespace {

namespace UM = Core::UnitMaterial;

struct State {
	std::vector<float> modelScales;
	std::vector<uint8_t> lowers;              // by definition id: a Hadean factory, which lowers its products onto the pad
	std::vector<uint8_t> race;                // by definition id: FactionTeamColor::Faction
	RaceLooks looks{};                        // by that race
	std::vector<UM::LiftRow> lifts;           // by unit id; each unit is uploaded by one thread
	std::vector<std::string> normalByType;    // by texture type; empty: the stock shading
	std::vector<int> factionByType;           // by texture type: FactionTeamColor::Faction of its definitions
	std::vector<int> defs;                    // the definitions of those types
	std::vector<uint8_t> shadedDef;           // by definition id
	std::vector<uint8_t> plainBefore;         // their plain-shadow flags before we set them, in the order of defs
	float emissive = 0.0f, env = 0.0f;
	bool made = false, on = false, bound = false, used = false;
	bool seen = false;                        // the hooked loop ran since the last SetOn
	bool shading = false;                     // on and the loop runs: Shades answers and plain shadows are set
	bool construction = false;
};
State s;

std::string Param(const UnitDef& def, const std::string& key) {
	const auto it = def.customParams.find(key);
	return (it != def.customParams.end()) ? it->second : std::string();
}

// our definitions' shadows in the instanced pass in the plain form (their texture 2 alpha is metalness, which the stock
// shadow pass cuts out); switched off, each flag goes back to what it was
void SetShading(bool shading) {
	if (shading == s.shading) return;
	s.shading = shading;
	if (shading) s.plainBefore.clear();
	for (size_t i = 0; i < s.defs.size(); i++) {
		const int id = s.defs[i];
		if (shading) s.plainBefore.push_back(KT1PlainShadow::Is(id) ? 1 : 0);
		KT1PlainShadow::Set(id, shading || (i < s.plainBefore.size() && s.plainBefore[i] != 0));
	}
}

void Make() {
	const KT1::UnitMaterial::UnitMaterialConfig config;      // the defaults: art_unit's values
	s.emissive = config.emissive_gain;
	s.env = config.env_amount;
	const auto& options = CGameSetup::GetModOptions();
	if (const auto at = options.find("art_env"); at != options.end()) {   // not a number: the default, as the Lua
		char* end = nullptr;
		const float value = std::strtof(at->second.c_str(), &end);
		if (end != at->second.c_str() && *end == 0) s.env = value;
	}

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
	std::vector<std::pair<int, int>> types;      // definition id, texture type
	for (const UM::ArtDef& d : defs) types.emplace_back(d.defId, d.textureType);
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
		const auto normal = KT1::UnitMaterial::ResolveNormalTexture(t.normalMap);
		const auto* map = normal.empty() ? nullptr : CNamedTextures::GetInfo(normal, true);
		if (map == nullptr || map->id == 0) {      // a failed load leaves an entry with no texture
			LOG_L(L_WARNING, "[KT1] UnitMaterial shading: no normal map %s", t.normalMap.c_str());
			continue;
		}
		if (static_cast<size_t>(t.textureType) >= s.normalByType.size())
			s.normalByType.resize(t.textureType + 1);
		s.normalByType[t.textureType] = normal;
		shaded++;
	}
	s.factionByType.assign(s.normalByType.size(), 0);
	for (const UnitDef& def : unitDefHandler->GetUnitDefsVec()) {   // the definitions of a type share one model
		if (def.id <= 0) continue;
		for (const auto& [id, type] : types)
			if (id == def.id && type >= 0 && static_cast<size_t>(type) < s.factionByType.size())
				s.factionByType[type] = FactionTeamColor::FromUnit(def.ident);
	}
	for (const auto& [id, type] : types) {
		if (type < 0 || static_cast<size_t>(type) >= s.normalByType.size() || s.normalByType[type].empty()) continue;
		if (static_cast<size_t>(id) >= s.shadedDef.size()) s.shadedDef.resize(id + 1, 0);
		s.shadedDef[id] = 1;
		s.defs.push_back(id);
	}
	if (shaded > 0) {
		LOG("[KT1] UnitMaterial shading in the engine: %d texture type(s), %d definition(s)", shaded, static_cast<int>(s.defs.size()));
	} else {
		LOG_L(L_WARNING, "[KT1] UnitMaterial shading: no texture type to shade");
	}
	s.made = true;
}

} // namespace

void SetOn(bool on) {
	s.construction = false;
	if (on && !s.made && unitDefHandler != nullptr)
		Make();
	s.on = on && s.made;
	SetShading(s.on && s.seen);
	s.seen = false;
}

void SetConstruction(bool on) { s.construction = on; }
void SetBuildLooks(const RaceLooks& looks) { s.looks = looks; }

UM::BuildLook BuildLookOfDef(int unitDefID) {
	if (!s.construction || !Shades(unitDefID) || static_cast<size_t>(unitDefID) >= s.race.size()) return UM::BuildLook::Scaffold;
	return s.looks[s.race[unitDefID]];
}

UM::BuildLook BuildLookOf(const CUnit* unit) {
	return unit->beingBuilt ? BuildLookOfDef(unit->unitDef->id) : UM::BuildLook::Scaffold;
}

UM::BuildLayer BuildLayerOf(const CUnit* unit) {
	const auto* model = unit->model;
	if (!unit->beingBuilt || model == nullptr) return {};
	const UM::BuildLook look = BuildLookOf(unit);
	if (look == UM::BuildLook::Pour || look == UM::BuildLook::Blocks || look == UM::BuildLook::Frame)
		return UM::LookLayer(look, unit->buildProgress, model->mins.y, model->maxs.y);
	if (look != UM::BuildLook::Rise)
		return UM::ConstructionLayer(unit->buildProgress, model->mins.y, model->CalcDrawHeight());
	const float top = model->maxs.y, fire = UM::FireOver(unit->pos.y, top);
	float sunk = UM::Sunk(unit->buildProgress, top, fire);
	// the place drawn between the two steps (PadLiftOf), so the edge of the fire does not tremble on the model
	if (const auto id = static_cast<size_t>(unit->id); id < s.lifts.size() && s.lifts[id].frame == gs->frameNum)
		sunk = -(s.lifts[id].from + (s.lifts[id].lift - s.lifts[id].from) * std::clamp(globalRendering->timeOffset, 0.0f, 1.0f));
	return UM::RiseLayer(unit->buildProgress, sunk, model->mins.y, top, fire);
}

void InitModelScales() {
	s.modelScales.assign(unitDefHandler->NumUnitDefs() + 1, 1.0f);
	s.lowers.assign(unitDefHandler->NumUnitDefs() + 1, 0);
	s.race.assign(unitDefHandler->NumUnitDefs() + 1, 0);
	s.lifts.assign(unitHandler.MaxUnits(), {});
	for (const UnitDef& def : unitDefHandler->GetUnitDefsVec()) {
		if (def.id <= 0) continue;
		s.modelScales[def.id] = UM::CommanderScale(Param(def, "art_model"));
		s.race[def.id] = static_cast<uint8_t>(FactionTeamColor::FromUnit(def.ident));
		s.lowers[def.id] = def.IsFactoryUnit() && def.IsImmobileUnit() && def.ident.race == Core::Ident::Race::Hadean;
	}
}

float ModelScale(const CUnit* unit) {
	const auto id = static_cast<size_t>(unit->unitDef->id);
	return id < s.modelScales.size() ? s.modelScales[id] : 1.0f;
}

UM::LiftSamples PadLiftOf(const CUnit* unit) {
	const auto id = static_cast<size_t>(unit->id);
	if (id >= s.lifts.size()) return {};
	UM::LiftRow& row = s.lifts[id];
	if (!unit->beingBuilt) return row.lift == 0.0f ? UM::LiftSamples{} : row.Next(gs->frameNum, 0.0f);
	if (unit->model != nullptr && BuildLookOf(unit) == UM::BuildLook::Rise) {
		const float top = unit->model->maxs.y;
		return row.Next(gs->frameNum, -UM::Sunk(unit->buildProgress, top, UM::FireOver(unit->pos.y, top)));
	}
	if (unit->unitDef->IsImmobileUnit()) return {};
	const CUnit* factory = unit->exitFactoryId >= 0 ? unitHandler.GetUnit(unit->exitFactoryId) : nullptr;
	if (factory == nullptr || unit->model == nullptr) return {};
	const auto def = static_cast<size_t>(factory->unitDef->id);
	if (def >= s.lowers.size() || s.lowers[def] == 0) return {};
	const float seconds = unit->buildTime / std::max(factory->unitDef->buildSpeed, 0.01f);
	return row.Next(gs->frameNum, UM::PadLift(unit->buildProgress, unit->model->height, seconds));
}

// Legacy and Lua-material draws work in the unit's local coordinate frame.
void DrawLocalModel(const CUnit* unit) {
	const float scale = ModelScale(unit);
	if (scale == 1.0f) {
		unit->localModel.Draw();
		return;
	}
	glPushMatrix();
	glScalef(scale, scale, scale);
	unit->localModel.Draw();
	glPopMatrix();
}

void Reset() {
	SetShading(false);
	s = State();
}

bool Shades(int unitDefID) {
	return s.shading && unitDefID >= 0 && static_cast<size_t>(unitDefID) < s.shadedDef.size() && s.shadedDef[unitDefID] != 0;
}

void Seen() { s.seen = true; }

bool BindType(Shader::IProgramObject* shader, int modelType, int textureType) {
	if (!s.on || shader == nullptr)
		return false;
	const bool ours = modelType != MODELTYPE_3DO && textureType >= 0 &&
		static_cast<size_t>(textureType) < s.normalByType.size() && !s.normalByType[textureType].empty();
	shader->SetUniform("kt1ArtShading", ours ? (s.construction ? 2 : 1) : 0);
	s.used = true;
	if (!ours)
		return false;
	shader->SetUniform("kt1ArtEmissive", s.emissive);
	shader->SetUniform("kt1ArtEnv", s.env);
	shader->SetUniform("kt1Faction", static_cast<size_t>(textureType) < s.factionByType.size() ? s.factionByType[textureType] : 0);
	glActiveTexture(GL_TEXTURE0 + NORMAL_UNIT);
	s.bound = CNamedTextures::Bind(s.normalByType[textureType]) || s.bound;
	glActiveTexture(GL_TEXTURE0);
	return true;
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
