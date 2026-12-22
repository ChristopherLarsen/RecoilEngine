/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EconomyRules: what each unit def says, read as eco_tech.lua, eco_adjacency.lua, bld_reasons.lua, eco_upgrade.lua
// and eco_cancel.lua read it at load. A number that is not one whole valid number stops the engine, on, with the def's
// and the key's name; in check mode, which never stops a run, it is counted as a difference and read as the default (an
// empty value is an absent one; the Lua took the default, none, or raised).

#include "EconomyRulesSystem.h"

#include <cstdlib>
#include <string>

#include "Game/KT1/Host/Check.h"
#include "Sim/Units/UnitDef.h"
#include "Sim/Units/UnitDefHandler.h"
#include "System/Log/ILog.h"

namespace KT1::EconomyRules {

namespace {

const std::string* Text(const UnitDef& def, const char* key) {
	const auto it = def.customParams.find(key);
	return it == def.customParams.end() ? nullptr : &it->second;
}

std::optional<std::string> Word(const UnitDef& def, const char* key) {
	const std::string* text = Text(def, key);
	if (text == nullptr) return std::nullopt;
	return *text;
}

// the key's number; nothing: absent
std::optional<float> MaybeNumber(const UnitDef& def, const char* key) {
	const std::string* text = Text(def, key);
	if (text == nullptr || text->empty()) return std::nullopt;
	char* end = nullptr;
	const float value = static_cast<float>(std::strtod(text->c_str(), &end));   // KT1 lint: allow double as the Lua's tonumber
	const bool read = end != text->c_str();
	while (read && (*end == ' ' || (*end >= '\t' && *end <= '\r'))) ++end;
	if (!read || *end != '\0') {
		const std::string fault = "unit def " + def.name + ": customParams." + key + " is not a number: \"" + *text + "\"";
		if (Check::InCheck(NAME)) {
			Check::Add(NAME, 1, 1, fault.c_str());
			return std::nullopt;
		}
		LOG_L(L_FATAL, "[KT1] EconomyRules: %s", fault.c_str());
		std::abort();
	}
	return value;
}

// the key's number, else the fallback
float Number(const UnitDef& def, const char* key, float fallback) { return MaybeNumber(def, key).value_or(fallback); }

bool Is(const UnitDef& def, const char* key, const char* value) {
	const std::string* text = Text(def, key);
	return text != nullptr && *text == value;
}

CR::Upgrade::DefInput UpgradeOf(const UnitDef& def) {
	CR::Upgrade::DefInput in;
	in.name = def.name;
	in.upgradeTo = Word(def, "eco_upgrade_to");
	in.supportTo = Word(def, "eco_support_to");
	in.plant = Is(def, "plant", "1");
	in.immediateUpgrade = Is(def, "eco_immediate_upgrade", "1");
	in.queueUnbuilt = Is(def, "ord_queue_unbuilt", "1");
	in.differential = Is(def, "eco_upgrade_differential", "1");
	in.enhanceWork = MaybeNumber(def, "eco_enhance_work");
	in.enhanceUpkeep = MaybeNumber(def, "eco_enhance_upkeep_energy");
	in.extractor = Is(def, "eco_needs_point", "1");
	in.buildDistance = def.buildDistance;
	in.buildTime = def.buildTime;
	in.metal = def.cost.metal;
	in.energy = def.cost.energy;
	return in;
}

// `list` is comma separated; a code is of a family when it continues it with '-'
bool FamilyIn(const std::string& code, const std::string& list) {
	for (size_t from = 0; from < list.size();) {
		size_t to = list.find(',', from);
		if (to == std::string::npos) to = list.size();
		const size_t n = to - from;
		if (n > 0 && code.compare(0, n, list, from, n) == 0 && (code.size() == n || code[n] == '-')) return true;
		from = to + 1;
	}
	return false;
}

CR::Cancel::DefInput CancelOf(const UnitDef& def, const KT1::Core::EconomyRules::EconomyRulesConfig& config) {
	CR::Cancel::DefInput in;
	in.builder = def.IsBuilderUnit() && def.buildSpeed > 0;
	in.factory = def.IsFactoryUnit();
	in.canMove = def.canmove;
	in.metal = def.cost.metal;
	in.energy = def.cost.energy;
	in.buildTime = def.buildTime;   // DS-000028
	// port 02-110: both values are seconds of the unit's own build time
	const std::string* code = Text(def, "eco_code");
	if (def.buildTime > 0 && code != nullptr && FamilyIn(*code, config.fast_decay_families)) {
		in.fastBelow = config.fast_decay_work / def.buildTime;
		in.fastPerSecond = config.fast_decay_rate / def.buildTime;
	}
	return in;
}

std::string CodeOf(const UnitDef& def) {
	const std::string* code = Text(def, "eco_code");
	return code != nullptr ? *code : def.name;
}

CR::Tech::DefInput TechOf(const UnitDef& def) {
	CR::Tech::DefInput in;
	in.code = CodeOf(def);
	in.role = Word(def, "tech_role");
	in.domain = Word(def, "tech_domain");
	in.factory = def.IsFactoryUnit();
	in.tier = Number(def, Text(def, "tier") != nullptr ? "tier" : "eco_tier", 1.0f);
	in.mobile = !def.IsImmobileUnit();
	return in;
}

CR::Adjacency::BySize SizesOf(const UnitDef& def, const char* key) {
	const std::string* text = Text(def, key);
	return CR::Adjacency::ReadSizes(text != nullptr ? text->c_str() : nullptr);
}

CR::Adjacency::DefInput AdjacencyOf(const UnitDef& def) {
	CR::Adjacency::DefInput in;
	in.code = CodeOf(def);
	in.gives.energy = SizesOf(def, "adj_energy_production");
	in.gives.mass = SizesOf(def, "adj_mass_production");
	in.gives.upkeep = SizesOf(def, "adj_upkeep_energy");
	in.gives.buildEnergy = SizesOf(def, "adj_build_energy");
	in.gives.buildMass = SizesOf(def, "adj_build_mass");
	in.gives.reload = SizesOf(def, "adj_reload");
	in.gives.reloadArtillery = Number(def, "adj_reload_artillery", 0.0f);
	in.gives.weaponEnergy = SizesOf(def, "adj_weapon_energy");
	const bool fixed = def.IsImmobileUnit();
	// 09-003: stations spend build power on nearby work without a build menu.
	// DS-000160: a structure pays for its own upgrade (PARITY:FAF EnergyBuildBuffCheck: any structure that builds)
	in.builds = fixed && (def.IsBuilderUnit() || Text(def, "spc_silo_kind") != nullptr || Text(def, "eco_upgrade_to") != nullptr);
	in.armed = fixed && !def.weapons.empty();
	const std::string* classes = Text(def, "target_classes");
	in.artillery = in.armed && classes != nullptr && CR::Adjacency::IsArtillery(*classes, Text(def, "spc_silo_kind") != nullptr);
	in.productionEnergy = Number(def, "eco_production_energy", 0.0f);
	in.productionMass = Number(def, "eco_production_mass", 0.0f);
	in.upkeepEnergy = Number(def, "eco_upkeep_energy", 0.0f);
	const std::string* energy = Text(def, "adj_gets_energy");
	const std::string* mass = Text(def, "adj_gets_mass");
	in.getsEnergy = energy == nullptr || *energy != "0";
	in.getsMass = mass == nullptr || *mass != "0";
	in.width = Number(def, "adj_w", 1.0f);
	in.depth = Number(def, "adj_d", 1.0f);
	const std::string* size = Text(def, "adj_size");
	in.size = CR::Adjacency::ReadSizeClass(size != nullptr ? size->c_str() : nullptr);
	return in;
}

// the build options that name a def, in the order Lua's UnitDefs[def].buildOptions lists them
std::vector<int> OptionsOf(const UnitDef& def) {
	std::vector<int> out;
	const auto& ids = unitDefHandler->GetUnitDefIDs();
	for (const auto& option : def.buildOptions) {
		const auto it = ids.find(option.second);
		if (it != ids.end()) out.push_back(it->second);
	}
	return out;
}

// `read` of every def, by def id
template<class T, class F> std::vector<T> ByDef(F&& read) {
	const auto& all = unitDefHandler->GetUnitDefsVec();
	std::vector<T> out(all.size());
	for (const UnitDef& def : all) {
		if (def.id >= 0 && static_cast<size_t>(def.id) < out.size()) out[def.id] = read(def);
	}
	return out;
}

} // namespace

std::vector<CR::Tech::DefInput> ReadTechDefs() { return ByDef<CR::Tech::DefInput>(TechOf); }

std::vector<CR::Adjacency::DefInput> ReadAdjacencyDefs() { return ByDef<CR::Adjacency::DefInput>(AdjacencyOf); }

std::vector<std::vector<int>> ReadBuildOptions() { return ByDef<std::vector<int>>(OptionsOf); }

std::vector<CR::Upgrade::DefInput> ReadUpgradeDefs() {
	std::vector<CR::Upgrade::DefInput> out = ByDef<CR::Upgrade::DefInput>(UpgradeOf);
	// listed: in a buildOptions, so a builder can fresh-build it; an upgrade target that is not
	// listed is upgrade-only (its only way in is the upgrade that makes it)
	for (const UnitDef& def : unitDefHandler->GetUnitDefsVec()) {
		for (const int option : OptionsOf(def)) {
			if (option >= 0 && static_cast<size_t>(option) < out.size()) out[static_cast<size_t>(option)].listed = true;
		}
	}
	return out;
}

std::vector<CR::Cancel::DefInput> ReadCancelDefs(const KT1::Core::EconomyRules::EconomyRulesConfig& config) {
	return ByDef<CR::Cancel::DefInput>([&config](const UnitDef& def) { return CancelOf(def, config); });
}

} // namespace KT1::EconomyRules
