/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 EFFECTS core: the effect names of the def tables (fx_core.lua's name table, Fx.Name, pooled names and its tier-down
// of a large hit below scale 1) and the checks of the facts file. No engine include.

#include "Game/KT1/Core/FxEvents/FxDefsPlan.h"

#include <algorithm>
#include <array>
#include <utility>

#include "Game/KT1/Core/FxEvents/FxDefsText.h"

namespace KT1::Core::Fx {

namespace {

constexpr size_t LIBRARY_WORDS = 5;                  // DESIGN: a library line: name, faction, class, scale, part
constexpr std::string_view LOW_SCALE = "m";          // DESIGN: fx_core.lua TIER_DOWN: a large hit is drawn at this tier

std::vector<std::string_view> Words(std::string_view line) {
	std::vector<std::string_view> words;
	while (!line.empty()) {
		const size_t end = std::min(line.find(' '), line.size());
		if (end > 0) words.push_back(line.substr(0, end));
		line.remove_prefix(std::min(end + 1, line.size()));
	}
	return words;
}

// the name with `suffix` at its end replaced (the Lua's gsub "suffix$"); else the name
std::string Swap(const std::string& name, std::string_view suffix, std::string_view with) {
	if (!name.ends_with(suffix)) return name;
	return name.substr(0, name.size() - suffix.size()) + std::string(with);
}

std::string Size(const char* what, size_t found, size_t expected) {
	if (found == expected) return {};
	return std::string(what) + ": " + std::to_string(found) + " names, expected " + std::to_string(expected);
}

} // namespace

bool ReadLines(const std::vector<std::string>& lines, FxTextMap& out) {
	bool good = true;
	for (const std::string& line : lines) {
		const size_t space = line.find(' ');
		if (space == std::string::npos) {
			good = false;
			continue;
		}
		out[line.substr(0, space)] = line.substr(space + 1);
	}
	return good;
}

std::string CheckFacts(const FxFacts& facts, const FxEventsConfig& config) {
	if (facts.effects.empty()) return "effects: no effect names";
	const std::array<std::string, 4> sizes = {
		Size("factions", facts.factions.size(), static_cast<size_t>(Faction::Count)),
		Size("blast_classes", facts.blastClasses.size(), static_cast<size_t>(BlastClass::ExperimentalDeath)),
		Size("blast_families", facts.blastFamilies.size(), static_cast<size_t>(BlastFamily::Flame)),
		Size("slot_letters", facts.slotLetters.size(), static_cast<size_t>(BUILD_SLOTS))};
	for (const std::string& wrong : sizes)
		if (!wrong.empty()) return wrong;
	for (const auto& [fxClass, tree] : facts.treeOfClass)
		if (tree != "nuk_dq" && tree != "nuk_dp" && tree != "nuk_dz" && tree != "cls_a" && tree != "stm_dh")
			return "tree_of_class: unknown script tree '" + tree + "' of " + fxClass;
	for (const BlastCoreRow& row : config.blast.cores)
		if (DefsText::IndexOf(facts.blastClasses, row.blast_class) < 0)
			return "blast.cores: unknown blast class '" + row.blast_class + "'";
	return {};
}

FxModOptions ReadFxModOptions(std::string_view frontend, std::string_view data, std::string_view critFxOff) {
	return {frontend == "1", data == "design", critFxOff == "1"};
}

std::string LibraryName(std::string_view faction, std::string_view fxClass, std::string_view scale, std::string_view part) {
	std::string name = "sp_";
	name.append(faction).append("_").append(fxClass).append("_").append(scale).append("_").append(part);
	return name;
}

FxCatalog::FxCatalog(const std::vector<std::string>& lines, FxEffectIds effectIds) : ids(effectIds) {
	for (const std::string& line : lines) {
		const std::vector<std::string_view> w = Words(line);
		if (w.empty()) continue;
		std::string name(w[0]);
		std::string below = name;
		if (w.size() == LIBRARY_WORDS) {
			const std::string_view faction = w[1], fxClass = w[2], scale = w[3], part = w[4];
			// a variant's name loses its variant here, as in the Lua (the entry's class is the base class)
			if ((part == "hit" || part == "hitcore") && (scale == "l" || scale == "xl"))
				below = LibraryName(faction, fxClass, LOW_SCALE, part);
		}
		const auto [entry, added] = knownNames.emplace(std::move(name), std::move(below));   // the first entry of a name counts
		if (added && w.size() != LIBRARY_WORDS) ownNames.insert(entry->first);
	}
}

void FxCatalog::Pool(const FxTextMap& weaponParams) {
	if (DefsText::Value(weaponParams, "fx_pooled") != "1") return;
	for (const std::string_view key : {std::string_view("fx_muzzle"), std::string_view("fx_hit")}) {
		const std::string* name = DefsText::Find(weaponParams, key);
		if (name == nullptr) continue;
		pooledNames.insert(*name);
		pooledNames.insert(Swap(*name, "_hit", "_hitcore"));
	}
	if (const std::string* hit = DefsText::Find(weaponParams, "fx_hit")) pooledNames.insert(Swap(*hit, "_hit", "_confirm"));
}

EffectRef FxCatalog::Ref(std::string_view name) const {
	EffectRef ref;
	ref.pooled = pooledNames.find(name) != pooledNames.end();
	const auto found = knownNames.find(name);
	if (found == knownNames.end() || ids.id == nullptr) return ref;
	ref.effect = ids.id(ids.ctx, found->first);
	// the lower tier's name is asked for as it is, known or not (the Lua spawns it without looking it up)
	ref.lowEffect = found->second == found->first ? ref.effect : ids.id(ids.ctx, found->second);
	return ref;
}

EffectRef FxCatalog::OwnUnitSet(std::string_view hit) const {
	if (!hit.ends_with("_hit")) return {};
	const std::string name = Swap(std::string(hit), "_hit", "_confirm");
	return ownNames.contains(name) ? Ref(name) : EffectRef{};
}

EffectRef FxCatalog::OwnShieldSet(std::string_view hit) const {
	if (!hit.ends_with("_hit")) return {};
	const std::string name = Swap(std::string(hit), "_hit", "_shield");
	return Known(name) ? Ref(name) : EffectRef{};
}

EffectRef FxCatalog::OwnHit(std::string_view hit) const {
	return hit.ends_with("_hit") && ownNames.contains(hit) ? Ref(hit) : EffectRef{};
}

} // namespace KT1::Core::Fx
