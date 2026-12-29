/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS core: the unit and feature rows of the def tables and the set tables: the per def tables of fx_death_sets,
// fx_build_sets (with gamedata/dev_mode_lists.lua L.Faction), fx_blasts' giants and gfx_criteria_fx. No engine include.

#include "Game/KT1/Core/FxEvents/FxDefsPlan.h"

#include <algorithm>
#include <cctype>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/FxEvents/FxDefsText.h"

namespace KT1::Core::Fx {

namespace {

using DefsText::Find;
using DefsText::IndexOf;
using DefsText::Value;

bool Letter(char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; }
bool LetterOrDigit(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; }

// the eco code's last part (the Lua's "%-(%w+)$"); "": none
std::string_view LastPart(std::string_view code) {
	const size_t dash = code.rfind('-');
	if (dash == std::string_view::npos) return {};
	const std::string_view part = code.substr(dash + 1);
	return std::all_of(part.begin(), part.end(), LetterOrDigit) ? part : std::string_view();
}

// the name's first part when it is letters before a "_" (the Lua's "^(%a+)_"); "": none
std::string_view Prefix(std::string_view name) {
	size_t n = 0;
	while (n < name.size() && Letter(name[n])) ++n;
	return (n > 0 && n < name.size() && name[n] == '_') ? name.substr(0, n) : std::string_view();
}

// L.Faction of the development lists; "": no letter
std::string_view ListedLetter(const FxFacts& facts, const FxUnitFacts& unit) {
	if (Value(unit.params, "test_only") == "1") return {};
	const std::string* code = Find(unit.params, "eco_code");
	if (code != nullptr && *code != unit.name) {
		if (const std::string* letter = Find(facts.codeLetters, LastPart(*code))) return *letter;
	}
	return Value(facts.namePrefixes, Prefix(unit.name));
}

// fx_build_sets' own rule where the lists give nothing: the code's last part is a slot letter in capitals
std::string_view CodeLetter(const FxFacts& facts, const FxUnitFacts& unit) {
	const std::string_view last = LastPart(Value(unit.params, "eco_code"));
	for (const std::string& letter : facts.slotLetters) {
		if (last.size() == letter.size() && std::equal(last.begin(), last.end(), letter.begin(),
				[](char a, char b) { return a == std::toupper(static_cast<unsigned char>(b)); }))
			return letter;
	}
	return {};
}

// fx_death_sets: the death class, in the Lua's order
DeathKind KindOf(const FxUnitFacts& unit) {
	if (unit.canFly) return DeathKind::Air;
	if (unit.building || unit.immobile || !unit.canMove) return DeathKind::Structure;
	if (Value(unit.params, "command_unit") == "1") return DeathKind::Command;
	if (unit.minWaterDepth > 0) return unit.waterline > 0 ? DeathKind::Sub : DeathKind::Sea;
	return DeathKind::Mobile;
}

// one slot's effects, "name+name", in their order; a name the table does not know is left out (it would draw no random)
void SlotEffects(const FxCatalog& catalog, std::string_view names, BuildSlot& slot) {
	while (!names.empty()) {
		const size_t end = std::min(names.find('+'), names.size());
		const std::string_view name = names.substr(0, end);
		if (catalog.Known(name)) slot.effects.push_back(catalog.Ref(name));
		names.remove_prefix(std::min(end + 1, names.size()));
	}
}

} // namespace

uint8_t FxDefsPlan::BuildSlotOf(const FxUnitFacts& unit) const {
	const bool listed = !facts.codeLetters.empty() || !facts.namePrefixes.empty();
	std::string_view letter = listed ? ListedLetter(facts, unit) : std::string_view();
	if (letter.empty()) letter = CodeLetter(facts, unit);
	const int32_t at = IndexOf(facts.slotLetters, letter);
	return (at >= 0 && at < BUILD_SLOTS) ? static_cast<uint8_t>(at + 1) : 0;
}

SynUnitDef FxDefsPlan::Unit(const FxUnitFacts& unit) const {
	SynUnitDef out;
	out.deathKind = KindOf(unit);
	out.buildSlot = BuildSlotOf(unit);
	out.giant = !mods.frontend && Value(unit.params, "eco_tier") == config.blast.giant_tier;
	out.structure = unit.speed == 0 && !unit.canFly;
	out.deputy = Value(unit.params, "eco_code").starts_with("T3-LAND-DEPUTY");
	out.footprintRadius = unit.radius / config.criteria.map_unit;
	out.deathScript = DeathScriptOf(config.death, Value(unit.params, "eco_code"));
	// PARITY: lua/defaultexplosions.lua:682-684: the wreck of a unit with a death animation does not smoke. wreck_smoke "0": it has one,
	// but death_anim_s, which holds the wreck back, does not apply to it
	out.wreckSmokes = Value(unit.params, "death_anim_s").empty() && Value(unit.params, "wreck_smoke") != "0";
	out.deathAnimS = std::max(0.0f, DefsText::Number(Find(unit.params, "death_anim_s")).value_or(0.0f));
	return out;
}

SynFeatureDef FxDefsPlan::Feature(const FxTextMap& params) const {
	return {Value(params, "pm_unit_wreck") == "1"};
}

bool FxDefsPlan::Sets(FxDefs& defs) const {
	const bool whole = ResolveDeathPlan(config.death, defs.death);
	defs.deathSets.clear();
	for (const std::string& set : defs.death.sets)
		defs.deathSets.push_back(catalog.Ref(config.death.effect_prefix + set));
	for (BuildSlot& slot : defs.buildSlots)
		slot = {};
	for (const BuildSlotRow& row : config.build.slots) {
		if (row.slot < 1 || row.slot > BUILD_SLOTS) continue;
		BuildSlot& slot = defs.buildSlots[row.slot];
		slot = {};
		SlotEffects(catalog, row.effects, slot);
		slot.period = Rate::Every(row.period_s);
		slot.pool = row.pool;
		slot.sizePerExtent = row.size_per_extent;
		slot.sizeGrowth = row.size_growth;
	}
	defs.wreck = MakeWreckParams(config.wreck);
	defs.giantCore = catalog.Ref(config.blast.giant_core);
	return whole;
}

} // namespace KT1::Core::Fx
