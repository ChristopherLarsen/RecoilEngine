/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 FxEvents: LoadFxDefs (FxDefsBuild.h): reads the facts file and the engine's defs and hands them to
// Core/FxEvents/FxDefsPlan.h. Def ids are visited in rising order, so effect names are resolved in the same order on
// every machine.

#include "Game/KT1/Rules/FxEvents/FxDefsBuild.h"

#include <vector>

#include "Game/GameSetup.h"
#include "Game/KT1/Core/FxEvents/FxDefsPlan.h"
#include "Lua/LuaParser.h"
#include "Lua/LuaSyncedRead.h"
#include "Rendering/Models/3DModel.hpp"
#include "Sim/Features/Feature.h"
#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureDefHandler.h"
#include "Sim/Projectiles/ExplosionGenerator.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "Sim/Weapons/WeaponDef.h"
#include "Sim/Weapons/WeaponDefHandler.h"
#include "System/FileSystem/VFSModes.h"
#include "System/Log/ILog.h"

namespace KT1::Fx {

namespace {

namespace CoreFx = Core::Fx;

constexpr const char* FACTS_FILE = "gamedata/kt1/fxfacts.lua";

std::vector<std::string> List(const LuaTable& table) {
	std::vector<std::string> out;
	const int n = table.GetLength();
	out.reserve(n);
	for (int i = 1; i <= n; ++i)
		out.push_back(table.GetString(i, ""));
	return out;
}

CoreFx::FxLookFacts ReadLook(const LuaTable& row) {
	CoreFx::FxLookFacts look;
	look.fxClass = row.GetString("class", "");
	const LuaTable gated = row.SubTable("gated");
	if (gated.IsValid()) {
		look.hasGated = true;
		look.leaves = gated.GetBool("leaves", false);
		look.gate = gated.GetFloat("gate", 0.0f);
		look.size = gated.GetFloat("size", 0.0f);
		look.sizePlus = gated.GetFloat("size_plus", 0.0f);
		look.life = gated.GetFloat("life", 0.0f);
		look.lifePlus = gated.GetFloat("life_plus", 0.0f);
		look.radius = gated.GetFloat("radius", 0.0f);
	}
	const LuaTable decal = row.SubTable("decal");
	if (decal.IsValid()) {
		look.hasDecal = true;
		look.decalSize = decal.GetFloat("size", 0.0f);
		look.decalLife = decal.GetFloat("life", 0.0f);
	}
	const LuaTable beam = row.SubTable("beam_scorch");
	if (beam.IsValid()) {
		look.hasBeamScorch = true;
		look.beamEveryS = beam.GetFloat("every_s", 0.0f);
		look.beamMove = beam.GetFloat("move", 0.0f);
		look.beamSize = beam.GetFloat("size", 0.0f);
		look.beamSizePlus = beam.GetFloat("plus", 0.0f);
		look.beamLifeTicks = beam.GetFloat("duration", 0.0f);
	}
	return look;
}

// "", or why the facts file gives no facts
std::string ReadFacts(CoreFx::FxFacts& facts) {
	// setup {true}: the parser needs its own Lua state; the look tables ask for the mod options as the gadgets do
	LuaParser parser(FACTS_FILE, SPRING_VFS_MOD_BASE, SPRING_VFS_ZIP, {true}, {true});
	parser.GetTable("Spring");
	parser.AddFunc("GetModOptions", LuaSyncedRead::GetModOptions);
	parser.EndTable();
	if (!parser.Execute()) return std::string(FACTS_FILE) + ": " + parser.GetErrorLog();
	const LuaTable root = parser.GetRoot();
	facts.effects = List(root.SubTable("effects"));
	facts.factions = List(root.SubTable("factions"));
	facts.blastClasses = List(root.SubTable("blast_classes"));
	facts.blastFamilies = List(root.SubTable("blast_families"));
	facts.noCore = List(root.SubTable("no_core"));
	facts.slotLetters = List(root.SubTable("slot_letters"));
	const std::pair<const char*, CoreFx::FxTextMap*> maps[] = {{"family_of_class", &facts.familyOfClass},
		{"death_of_weapon", &facts.deathOfWeapon}, {"tree_of_class", &facts.treeOfClass},
		{"code_letters", &facts.codeLetters}, {"name_prefixes", &facts.namePrefixes}};
	for (const auto& [key, map] : maps) {
		if (!CoreFx::ReadLines(List(root.SubTable(key)), *map))
			return std::string(FACTS_FILE) + ": " + key + ": a line is not 'key value'";
	}
	const LuaTable looks = root.SubTable("looks");
	for (int i = 1, n = looks.GetLength(); i <= n; ++i)
		facts.looks.push_back(ReadLook(looks.SubTable(i)));
	return {};
}

CoreFx::FxModOptions ModOptions() {
	const auto& options = CGameSetup::GetModOptions();
	const auto value = [&options](const char* name) {
		const auto found = options.find(name);
		return found == options.end() ? std::string() : std::string(found->second.c_str());
	};
	return CoreFx::ReadFxModOptions(value("frontend"), value("data"), value("crit_fx_off"));
}

// the id Spring.SpawnCEG would use for the name
int32_t EffectIdOf(void*, const std::string& name) {
	const unsigned int id = explGenHandler.LoadCustomGeneratorID(name.c_str());
	return id == CExplosionGeneratorHandler::EXPGEN_ID_INVALID ? CoreFx::NO_EFFECT : static_cast<int32_t>(id);
}

template<class Params> CoreFx::FxTextMap Copy(const Params& params) {
	CoreFx::FxTextMap out;
	for (const auto& [key, value] : params)
		out.emplace(key, value);
	return out;
}

void Weapons(CoreFx::FxDefsPlan& plan, CoreFx::FxDefs& defs, CoreFx::FxDrawDefs* draw) {
	const int count = static_cast<int>(weaponDefHandler->GetWeaponDefsVec().size());
	defs.weapons.assign(count, {});
	if (draw != nullptr) draw->weaponCount = count;
	for (int id = 0; id < count; ++id) {
		if (const WeaponDef* wd = weaponDefHandler->GetWeaponDefByID(id)) plan.NotePooled(Copy(wd->customParams));
	}
	for (int id = 0; id < count; ++id) {
		const WeaponDef* wd = weaponDefHandler->GetWeaponDefByID(id);
		if (wd == nullptr) continue;
		CoreFx::FxWeaponFacts facts;
		facts.name = wd->name;
		facts.type = wd->type;
		facts.params = Copy(wd->customParams);
		facts.damage = wd->damages.Get(0);
		facts.areaOfEffect = wd->damages.damageAreaOfEffect;
		facts.rgb[0] = wd->visuals.color.x;
		facts.rgb[1] = wd->visuals.color.y;
		facts.rgb[2] = wd->visuals.color.z;   // DESIGN: red, green, blue
		if (wd->type == "BeamLaser") {        // only a beam weapon gets a beam row (SampleWeapon's BeamFx)
			facts.thickness = wd->visuals.thickness;
			facts.coreThickness = wd->visuals.corethickness;
			facts.flareSize = wd->visuals.laserflaresize;
			facts.tileLength = wd->visuals.tilelength;
			facts.scrollSpeed = wd->visuals.scrollspeed;
			facts.pulseSpeed = wd->visuals.pulseSpeed;
			facts.beamDecay = wd->visuals.beamdecay;
			facts.lodCutoff = static_cast<float>(wd->visuals.lodDistance);
			facts.rgb2[0] = wd->visuals.color2.x;
			facts.rgb2[1] = wd->visuals.color2.y;
			facts.rgb2[2] = wd->visuals.color2.z;
			facts.largeBeam = wd->largeBeamLaser;
			facts.tex1 = wd->visuals.texNames[0];
		}
		defs.weapons[id] = plan.Weapon(facts);
		if (draw != nullptr) draw->weapons.emplace_back(id, plan.SampleWeapon(facts));
	}
}

void Units(const CoreFx::FxDefsPlan& plan, CoreFx::FxDefs& defs, CoreFx::FxDrawDefs* draw) {
	const int count = static_cast<int>(unitDefHandler->GetUnitDefsVec().size());
	defs.units.assign(count, {});
	if (draw != nullptr) draw->unitCount = count;
	for (int id = 0; id < count; ++id) {
		const UnitDef* ud = unitDefHandler->GetUnitDefByID(id);
		if (ud == nullptr) continue;
		CoreFx::FxUnitFacts facts;
		facts.name = ud->name;
		facts.params = Copy(ud->customParams);
		facts.canFly = ud->canfly;
		facts.building = ud->IsBuildingUnit();
		facts.immobile = ud->IsImmobileUnit();
		facts.canMove = ud->canmove;
		facts.minWaterDepth = ud->minWaterDepth;
		facts.waterline = ud->waterline;
		facts.speed = ud->speed;
		const S3DModel* model = ud->LoadModel();     // as UnitDefs[id].radius
		facts.radius = model != nullptr ? model->radius : 0.0f;
		facts.height = model != nullptr ? model->height : 0.0f;
		facts.buildDistance = ud->buildDistance;
		facts.xsize = ud->xsize;
		facts.zsize = ud->zsize;
		facts.builds = ud->IsBuilderUnit() || ud->buildSpeed > 0.0f;
		facts.canCloak = ud->canCloak;
		defs.units[id] = plan.Unit(facts);
		if (draw != nullptr) draw->units.emplace_back(id, plan.SampleUnit(facts));
	}
}

// the size as FeatureDefs[id].radius and .height give it
void FeatureSize(const FeatureDef& fd, CoreFx::FeatureDefFx& out) {
	const S3DModel* model = nullptr;
	if (fd.drawType == DRAWTYPE_MODEL) {
		model = fd.LoadModel();
	} else if (fd.drawType >= DRAWTYPE_TREE) {
		out.radius = TREE_RADIUS;
		out.height = TREE_RADIUS * 2.0f;   // DESIGN: LuaUtils::PushModelHeight, a tree without a model
	}
	if (model == nullptr) return;
	out.radius = model->radius;
	out.height = model->height;
}

void Features(const CoreFx::FxDefsPlan& plan, CoreFx::FxDefs& defs, CoreFx::FxDrawDefs* draw) {
	const int count = static_cast<int>(featureDefHandler->GetFeatureDefsVec().size());
	defs.features.assign(count, {});
	if (draw != nullptr) draw->featureCount = count;
	for (int id = 0; id < count; ++id) {
		const FeatureDef* fd = featureDefHandler->GetFeatureDefByID(id);
		if (fd == nullptr) continue;
		const CoreFx::FxTextMap params = Copy(fd->customParams);
		defs.features[id] = plan.Feature(params);
		if (draw == nullptr) continue;
		CoreFx::FeatureDefFx row = plan.SampleFeature(params, 0.0f, 0.0f);
		if (CoreFx::FeatureSampled(row)) FeatureSize(*fd, row);   // only these defs' features are drawn
		draw->features.emplace_back(id, row);
	}
}

} // namespace

std::string LoadFxDefs(const CoreFx::FxEventsConfig& config, CoreFx::FxDefs& defs, CoreFx::FxDrawDefs* draw) {
	defs = {};
	if (draw != nullptr) *draw = {};
	CoreFx::FxFacts facts;
	if (std::string why = ReadFacts(facts); !why.empty()) return why;
	if (std::string why = CoreFx::CheckFacts(facts, config); !why.empty()) return std::string(FACTS_FILE) + ": " + why;
	CoreFx::FxDefsPlan plan(config, facts, ModOptions(), {nullptr, &EffectIdOf});
	Weapons(plan, defs, draw);
	Units(plan, defs, draw);
	Features(plan, defs, draw);
	if (!plan.Sets(defs))
		LOG_L(L_WARNING, "[KT1] FxEvents: a death roster row names an unknown layer or class; the row is left out");
	const WeaponDef* scorch = weaponDefHandler->GetWeaponDef(config.blast.giant_scorch_weapon);
	defs.giantScorchWeapon = scorch != nullptr ? scorch->id : -1;
	return {};
}

} // namespace KT1::Fx
