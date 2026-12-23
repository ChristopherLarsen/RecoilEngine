/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks: what each unit def says, read as eco_wrecks.lua reads it at load (its cost is not here: the Lua reads it at
// each death, and so does the world, WrecksWorld.cpp). A number that is not one whole valid number stops the engine with
// the def's and the key's name (an empty value is an absent one; the Lua took the default).

#include "WrecksSystem.h"
#include "WreckNames.h"
#include "Game/KT1/Core/Wrecks/DeathTiming.h"

#include <cstdlib>
#include <string>

#include "Sim/Features/FeatureDef.h"
#include "Sim/Features/FeatureDefHandler.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/Log/ILog.h"

namespace KT1::Wrecks {

namespace {

constexpr char FALLBACK_WRECK[] = "m2_wreck";   // DESIGN: the game's plain wreck feature (eco_wrecks.lua)

const std::string* Text(const UnitDef& def, const char* key) {
	const auto it = def.customParams.find(key);
	return it == def.customParams.end() ? nullptr : &it->second;
}

bool Is(const UnitDef& def, const char* key, const char* value) {
	const std::string* text = Text(def, key);
	return text != nullptr && *text == value;
}

// the key's number; unset: absent
std::optional<float> Number(const UnitDef& def, const char* key) {
	const std::string* text = Text(def, key);
	if (text == nullptr || text->empty()) return std::nullopt;
	char* end = nullptr;
	const float value = static_cast<float>(std::strtod(text->c_str(), &end));   // KT1 lint: allow double as the Lua's tonumber
	const bool read = end != text->c_str();
	while (read && (*end == ' ' || (*end >= '\t' && *end <= '\r'))) ++end;
	if (!read || *end != '\0') {
		LOG_L(L_FATAL, "[KT1] Wrecks: unit def %s: customParams.%s is not a number: \"%s\"", def.name.c_str(), key,
			text->c_str());
		std::abort();
	}
	return value;
}

// the feature def of exactly this name (Lua's FeatureDefNames: the engine's own lookup also takes other letter cases)
int FeatureOf(const std::string& name) {
	const FeatureDef* def = featureDefHandler->GetFeatureDef(name, false);
	return (def != nullptr && def->name == name) ? def->id : CW::NONE;
}

// the wreck drawn with the unit's model
int OwnWreck(const UnitDef& def) {
	const std::string name = OwnWreckName(def.modelName);
	return name.empty() ? CW::NONE : FeatureOf(name);
}

CW::DefFacts Read(const UnitDef& def, int fallback) {
	CW::DefFacts d;
	d.leaves = Text(def, "eco_code") != nullptr && !Is(def, "eco_leaves_wreck", "0");
	d.structure = !def.canmove;
	d.ship = Is(def, "eco_mode", "surface ship") || Is(def, "eco_mode", "submarine");
	d.naval = d.leaves && CW::Timing::Naval(*Text(def, "eco_code"));
	const std::string* mode = Text(def, "eco_mode");
	d.floats = mode != nullptr && CW::Timing::Floats(*mode);   // the unit script asks the same (UnitScriptDef.cpp)
	d.tier = Number(def, "eco_tier").value_or(1);
	d.massFactor = Number(def, "eco_wreck_mass");
	d.energyFactor = Number(def, "eco_wreck_energy");
	d.healthFactor = Number(def, "eco_wreck_health");
	d.overkill = Number(def, "eco_wreck_overkill");
	d.overkillAshore = Number(def, "eco_wreck_overkill_ashore");
	d.deathDelay = Number(def, "death_delay");
	d.deathAnimS = Number(def, "death_anim_s").value_or(0);   // death-wreck-timing (Mac fills the roster; 0: none)
	d.deathLandS = Number(def, "death_land_s").value_or(0);
	if (const std::string* list = Text(def, "death_variants")) d.deathVariants = CW::DeathVariants::Parse(*list);
	d.floorTouch = {Number(def, "death_floor_s").value_or(0), Number(def, "death_floor_per_mu").value_or(0)};
	d.sinkScale = CW::Timing::SinkScale(def.xsize, def.zsize);
	const std::string* placeholder = Text(def, "pm_wreck");
	const int pm = placeholder != nullptr ? FeatureOf(*placeholder) : CW::NONE;
	const int own = OwnWreck(def);
	d.ownModel = own != CW::NONE;
	d.wreck = own != CW::NONE ? own : (pm != CW::NONE ? pm : fallback);
	return d;
}

} // namespace

std::vector<CW::DefFacts> ReadDefs(bool& hasWreckFeature) {
	const int fallback = FeatureOf(FALLBACK_WRECK);
	hasWreckFeature = fallback != CW::NONE;
	const auto& all = unitDefHandler->GetUnitDefsVec();
	std::vector<CW::DefFacts> defs(all.size());
	for (const UnitDef& def : all) {
		if (def.id >= 0 && static_cast<size_t>(def.id) < defs.size()) defs[def.id] = Read(def, fallback);
	}
	return defs;
}

} // namespace KT1::Wrecks
