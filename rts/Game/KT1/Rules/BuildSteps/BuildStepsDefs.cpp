/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 BuildSteps: what each unit def says, read once, as game_eco.lua reads it. A number that is not one whole valid
// number stops the engine with the def's and the key's name (an empty value is an absent one).

#include "BuildStepsSystem.h"

#include <cstdlib>
#include <string>

#include "Sim/Misc/GlobalConstants.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/Log/ILog.h"

namespace KT1::BuildSteps {

namespace {

const std::string* Text(const UnitDef& def, const char* key) {
	const auto it = def.customParams.find(key);
	return it == def.customParams.end() ? nullptr : &it->second;
}

bool Is(const UnitDef& def, const char* key, const char* value) {
	const std::string* text = Text(def, key);
	return text != nullptr && *text == value;
}

// the key's number; false: absent
bool Number(const UnitDef& def, const char* key, float& out) {
	const std::string* text = Text(def, key);
	if (text == nullptr || text->empty()) return false;
	char* end = nullptr;
	const float value = static_cast<float>(std::strtod(text->c_str(), &end));   // as the Lua's tonumber
	const bool read = end != text->c_str();
	while (read && (*end == ' ' || (*end >= '\t' && *end <= '\r'))) ++end;
	if (!read || *end != '\0') {
		LOG_L(L_FATAL, "[KT1] BuildSteps: unit def %s: customParams.%s is not a number: \"%s\"", def.name.c_str(), key,
			text->c_str());
		std::abort();
	}
	out = value;
	return true;
}

CB::DefFacts Read(const UnitDef& def) {
	CB::DefFacts d;
	d.builder = def.IsBuilderUnit() && def.buildSpeed > 0;
	d.factory = def.IsFactoryUnit() || Is(def, "plant", "1");
	d.command = Is(def, "command_unit", "1");
	d.canFly = def.canfly;
	d.capturable = !Is(def, "eco_capturable", "0") && def.capturable;
	d.reclaimable = !Is(def, "eco_reclaimable", "0");   // REQ ECO-019 v2 R1: the unit data's flag
	d.needsPoint = Is(def, "eco_needs_point", "1");
	d.needsHydrocarbon = Is(def, "eco_needs_hydrocarbon", "1");
	d.fine = Is(def, "supcom_footprint_squares", "1");
	d.buildSpeed = def.buildSpeed;
	d.buildDistance = def.buildDistance;
	d.buildTime = def.buildTime;
	d.metal = def.cost.metal;
	d.energy = def.cost.energy;
	d.xsize = def.xsize;
	d.zsize = def.zsize;
	d.side = def.kt1ReachSide;
	d.maxSpeed = def.speed;
	d.accel = def.maxAcc * GAME_SPEED * GAME_SPEED;   // elmos per frame squared to per second squared
	float gap = 0;
	d.hasGap = Number(def, "eco_fac_gap", gap);
	d.hasPad = Number(def, "eco_pad_free_fraction", d.padFree);
	Number(def, "eco_extra_hold", d.extraHold);
	d.hasClear = Number(def, "eco_clear_distance", d.clearDistance);
	Number(def, "eco_rolloff", d.rolloff);
	d.hasReclaimMult = Number(def, "reclaim_time_mult", d.reclaimMult);
	d.hasArm = Number(def, "work_arm_unfold_ticks", d.armUnfold);   // DS-000119
	return d;
}

} // namespace

std::vector<CB::DefFacts> ReadDefs() {
	const auto& all = unitDefHandler->GetUnitDefsVec();
	std::vector<CB::DefFacts> defs(all.size());
	for (const UnitDef& def : all) {
		if (def.id >= 0 && static_cast<size_t>(def.id) < defs.size()) defs[def.id] = Read(def);
	}
	return defs;
}

} // namespace KT1::BuildSteps
