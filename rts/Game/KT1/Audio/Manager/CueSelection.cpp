// SPDX-FileCopyrightText: 2026 Christopher Larsen
// SPDX-License-Identifier: GPL-2.0-or-later
// KT1 engine-free
#include "CueSelection.h"

#include <algorithm>
#include <array>
#include <utility>

namespace KT1::Audio {
namespace {

using namespace std::string_view_literals;

// Released snd_manager.lua CueLookup categories and fallbacks.
constexpr std::array abilities{
	"dock"sv, "undock"sv, "cargo_load"sv, "cargo_unload"sv, "launch_tactical"sv, "launch_strategic"sv,
	"silo_ready"sv, "jam_on"sv, "jam_off"sv, "sacrifice"sv, "carrier_launch"sv, "carrier_land"sv,
	"fuel_low"sv, "fuel_empty"sv, "refuel"sv, "repair"sv, "capture_start"sv, "capture_stall"sv,
	"capture_complete"sv, "capture_stop"sv, "capture_fail"sv, "dive"sv, "surface"sv,
	"enhance_start"sv, "enhance_end"sv, "enhance_fail"sv, "teleport_start"sv, "teleport_end"sv, "teleport_fail"sv,
	"reclaim_start"sv, "reclaim_stop"sv,
};
constexpr std::array builderEvents{"build_start"sv, "build_end"sv, "build_tick"sv, "build_loop"sv};

struct NamedCue {
	std::string_view event;
	std::string_view family;
	std::string_view name;
};

constexpr std::array namedCues{
	NamedCue{"ack_select", "ack_", "select"}, NamedCue{"ack_ok", "ack_", "move"},
	NamedCue{"ack_build", "ack_", "build"}, NamedCue{"ack_cant", "ack_", "cant"},
	NamedCue{"alert_attack", "alert", "unit_under_attack"}, NamedCue{"alert_commander", "alert", "commander_under_attack"},
	NamedCue{"alert_complete", "alert", "construction_complete"}, NamedCue{"alert_resource", "alert", "material_low"},
	NamedCue{"alert_lost", "alert", "commander_lost"}, NamedCue{"alert_victory", "alert", "victory"},
	NamedCue{"alert_defeat", "alert", "defeat"}, NamedCue{"alert_missile", "alert", "missile_launch_detected"},
	NamedCue{"alert_unit_lost", "alert", "unit_lost"}, NamedCue{"alert_base", "alert", "base_under_attack"},
	NamedCue{"alert_nuke", "alert", "nuclear_launch_detected"}, NamedCue{"alert_strategic", "alert", "missile_launch_detected"},
	NamedCue{"alert_intercept", "alert", "launch_intercepted"},
	NamedCue{"alert_energy_low", "alert", "energy_low"}, NamedCue{"alert_storage_full", "alert", "storage_full"},
	NamedCue{"alert_unit_cap", "alert", "unit_cap"}, NamedCue{"alert_mass_low", "alert", "material_low"},
	NamedCue{"alert_mass_empty", "alert", "material_empty"}, NamedCue{"alert_experimental", "alert", "experimental_unit_sighted"},
	NamedCue{"alert_shot_ready", "alert", "shot_ready"},
	NamedCue{"nuke_blast", "world", "nuke"},
};

constexpr std::array aliases{
	std::pair{"build_tick"sv, "build_loop"sv}, std::pair{"move_start"sv, "engine_start"sv},
	std::pair{"move_stop"sv, "engine_stop"sv}, std::pair{"move_loop"sv, "fly_loop"sv},
	// a layer's own sound, else the plain one's
	std::pair{"move_start_water"sv, "engine_start"sv}, std::pair{"move_start_sub"sv, "engine_start"sv},
	std::pair{"move_start_land"sv, "engine_start"sv}, std::pair{"move_stop_water"sv, "engine_stop"sv},
	std::pair{"move_stop_sub"sv, "engine_stop"sv}, std::pair{"move_stop_land"sv, "engine_stop"sv},
	std::pair{"move_loop_water"sv, "fly_loop"sv}, std::pair{"move_loop_sub"sv, "fly_loop"sv},
	std::pair{"move_loop_land"sv, "fly_loop"sv},
	// the death moments sound the family's death; the explosion beside it keeps its own
	std::pair{"death_killed"sv, "death"sv}, std::pair{"death_killed_hover"sv, "death"sv},
	std::pair{"death_killed_land"sv, "death"sv}, std::pair{"death_destroyed"sv, "death"sv},
	// a working building: its own loop, else the older rows
	std::pair{"active_loop"sv, "operate_loop"sv}, std::pair{"active_loop"sv, "sweep_loop"sv},
};

struct FireKind {
	std::string_view variant;
	std::array<std::string_view, 4> fallbacks;
};

constexpr std::array fireKinds{
	FireKind{"light", {"medium", "flak", "heavy"}}, FireKind{"medium", {"light", "heavy", "shell"}},
	FireKind{"heavy", {"shell", "medium", "light"}}, FireKind{"beam", {"heavy", "medium"}},
	FireKind{"missile", {"bomb", "torpedo", "heavy", "medium"}}, FireKind{"torpedo", {"missile", "heavy", "medium"}},
	FireKind{"flak", {"light", "medium", "heavy"}}, FireKind{"shell", {"heavy", "medium", "light"}},
	FireKind{"bomb", {"light", "heavy", "medium"}}, FireKind{"rail", {"light", "medium", "flak"}},
};
constexpr std::array allFireKinds{"light"sv, "medium"sv, "heavy"sv, "beam"sv, "missile"sv, "shell"sv, "flak"sv, "bomb"sv, "torpedo"sv, "rail"sv};

const FireKind* FindFireKind(std::string_view variant)
{
	const auto found = std::find_if(fireKinds.begin(), fireKinds.end(), [variant](const auto& kind) {
		return kind.variant == variant;
	});
	return found == fireKinds.end() ? nullptr : &*found;
}

// "<event>_<kind>" for the weapon's kind, then its nearest kinds, then any
std::vector<std::string> KindNames(std::string_view event, std::string_view variant)
{
	const FireKind* kind = FindFireKind(variant);
	if (kind == nullptr)
		kind = FindFireKind("medium");
	std::vector<std::string> names;
	names.reserve(1 + kind->fallbacks.size() + allFireKinds.size());
	const auto append = [&names, event](std::string_view value) {
		if (!value.empty())
			names.push_back(std::string(event) + "_" + std::string(value));
	};
	append(kind->variant);
	for (const auto fallback : kind->fallbacks)
		append(fallback);
	for (const auto fallback : allFireKinds)
		append(fallback);
	return names;
}

std::string_view ImpactKind(std::string_view variant)
{
	if (variant == "rail")
		return "medium";
	return FindFireKind(variant) != nullptr ? variant : "light";
}

constexpr std::string_view WATER_SUFFIX = "_water";   // the suffix a water fire carries on its variant

std::string_view StripWater(std::string_view variant)
{
	return variant.ends_with(WATER_SUFFIX) ? variant.substr(0, variant.size() - WATER_SUFFIX.size()) : variant;
}

// the sounds of a weapon beside its shot; a shot's own sound never stands in for them
bool IsWeaponSound(std::string_view event)
{
	constexpr std::array kinds{"weapon_charge"sv, "barrel_start"sv, "barrel_loop"sv, "barrel_stop"sv,
		"beam_start"sv, "beam_loop"sv, "beam_stop"sv};
	return std::find(kinds.begin(), kinds.end(), event) != kinds.end();
}

std::optional<std::string_view> OtherSize(std::optional<std::string_view> size)
{
	if (size == "s" || size == "c")
		return "l";
	if (size == "l")
		return "s";
	return std::nullopt;
}

std::optional<CueSelection> PickKey(const CueMap& cues, std::string_view key, const RandomIndex& chooseIndex)
{
	const auto found = cues.find(key);
	if (found == cues.end() || found->second.empty())
		return std::nullopt;
	const auto& list = found->second;
	const auto index = list.size() == 1 ? std::optional<std::size_t>(0) : chooseIndex(list.size());
	const auto item = index && *index < list.size() ? std::optional<std::string>(list[*index]) : std::nullopt;
	return CueSelection{item, found->first};
}

std::optional<CueSelection> Lookup(const CueMap& cues, std::string_view event,
	const CueClass& classification, std::optional<std::string_view> faction,
	std::optional<std::string_view> variant, std::optional<std::string_view> weaponSize, const RandomIndex& chooseIndex)
{
	if (cues.empty())
		return std::nullopt;
	auto family = classification.family;
	auto size = classification.size;
	std::string voiceFamily;
	std::vector<std::string> names{std::string(event)};
	for (const auto& [from, to] : aliases)
		if (from == event)
			names.emplace_back(to);

	if (event == "fire_underwater") {
		// DESIGN (port 23-001): underwater fire resolves like fire, with the torpedo kind first
		names = KindNames("fire", "torpedo");
	} else if (event == "fire") {
		const auto v = variant.value_or("medium");
		const auto base = StripWater(v);
		names = KindNames("fire", base);
		if (base.size() != v.size() && !base.empty())
			names.insert(names.begin(), "fire_" + std::string(v));   // its water fire, where the data has one
	} else if (event == "impact") {
		const auto kind = ImpactKind(StripWater(variant.value_or("light")));
		const bool blast = kind == "bomb" || kind == "shell";
		family = "impact";
		names = {"impact_" + std::string(kind)};
		if (blast)
			names.emplace_back("impact_heavy");
		names.emplace_back("impact_shell");
		names.emplace_back("impact_light");
		size = weaponSize ? *weaponSize : blast || kind == "heavy" || kind == "missile" ? "l"sv : "s"sv;
	} else if (event == "impact_unit" || event == "impact_water") {
		// sounds over the plain impact, so that one never stands in for them
		family = "impact";
		names = {std::string(event) + "_" + std::string(ImpactKind(StripWater(variant.value_or("light")))), std::string(event)};
		size = weaponSize.value_or("s");
	} else if (IsWeaponSound(event)) {
		const std::string v(variant.value_or("medium"));
		const auto base = StripWater(v);
		names = KindNames(event, base);
		if (base.size() != v.size())
			names.insert(names.begin(), std::string(event) + "_" + v);
		if (event == "barrel_loop")
			names.emplace_back("turret_turn");
	} else if (std::find(abilities.begin(), abilities.end(), event) != abilities.end()) {
		family = "ability";
		size.reset();
	} else if (event == "sonar_ping") {
		family = "intel_sonar";   // 12-053: the cue id is <faction>.intel_sonar.ping.s
		names = {"ping"};
		size = "s";
	} else if (event.substr(0, 3) == "ui_") {
		family = "ui";
		names = {std::string(event.substr(3))};
		size.reset();
		faction = "shared";
	} else {
		const auto named = std::find_if(namedCues.begin(), namedCues.end(), [event](const auto& cue) { return cue.event == event; });
		if (named != namedCues.end()) {
			family = named->family;
			if (family == "ack_") {
				voiceFamily = "ack_";
				voiceFamily += classification.voiceKind.value_or("land");
				family = voiceFamily;
			}
			names = {std::string(named->name)};
			size.reset();
			if (family == "ack_structure" && named->name != "select" && named->name != "cant")
				names.emplace_back("select");
		}
	}

	if (!family || !faction)
		return std::nullopt;

	const bool engineerFallback = family != "engineer"
		&& std::find(builderEvents.begin(), builderEvents.end(), event) != builderEvents.end();
	const std::array families{*family, "engineer"sv};
	const std::array factions{*faction, "human"sv, "shared"sv};
	const std::array sizes{size, OtherSize(size)};
	std::string key;
	for (std::size_t i = 0; i < (engineerFallback ? families.size() : 1); ++i) {
		for (const auto candidateFaction : factions) {
			key = candidateFaction;
			key += '.';
			key += families[i];
			key += '.';
			const auto eventStart = key.size();
			for (const auto& name : names) {
				key.resize(eventStart);
				key += name;
				const auto suffixStart = key.size();
				for (std::size_t j = 0; j < (sizes[1] ? sizes.size() : 1); ++j) {
					key.resize(suffixStart);
					if (sizes[j]) {
						key += '.';
						key += *sizes[j];
					}
					if (auto selected = PickKey(cues, key, chooseIndex))
						return selected;
				}
			}
		}
	}
	return std::nullopt;
}

// the plain explosion of a unit whose family has none of its own (lua/defaultexplosions.lua: by the unit's size)
std::string_view WorldExplosion(std::optional<std::string_view> size, std::optional<std::string_view> variant)
{
	const bool structure = variant == "structure";
	if (size == "c" || (structure && size != "s"))
		return "explosion_huge";
	if (structure)
		return "explosion_medium";
	return size == "l" || (!size && variant == "big") ? "explosion_large" : "explosion_small";
}

} // namespace

std::optional<CueSelection> SelectMappedCue(const CueMap& cues, const CueOverrides& overrides,
	const CueQuery& query, const RandomIndex& chooseIndex)
{
	auto selected = query.directKey ? PickKey(cues, *query.directKey, chooseIndex) : std::nullopt;
	if (!selected || !selected->item)
		selected = Lookup(cues, query.event, query.classification, query.faction, query.variant, query.weaponSize, chooseIndex);
	if (!selected && query.event == "death_explosion")
		selected = Lookup(cues, WorldExplosion(query.classification.size, query.variant), {"world"sv, {}, {}}, query.faction, {}, {}, chooseIndex);
	if (!selected || !query.unitName)
		return selected;

	const auto unit = overrides.find(*query.unitName);
	if (unit == overrides.end())
		return selected;
	const auto alternate = unit->second.find(selected->key);
	if (alternate != unit->second.end()) {
		if (auto overridden = PickKey(cues, alternate->second, chooseIndex))
			return overridden;
	}
	return selected;
}

} // namespace KT1::Audio
