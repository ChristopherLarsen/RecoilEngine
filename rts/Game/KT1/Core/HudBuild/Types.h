/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Bulkhead stage 6: the types a builder's structures are sorted into, their fixed letters and the short cost. No engine include.

#pragma once

#include "../HudKit/UnitText.h"
#include "Game/KT1/Core/Ident/UnitIdent.h"

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace KT1::Core::HudBuild {

enum Group { FACTORIES, ECONOMY, DEFENCE, SENSORS, SUPPORT, SUPERS, SLOTS, SAVED, GROUPS };   // the upper line's order
// DESIGN (owner 2026-12-26, decision 2): fixed also when a type is hidden
inline constexpr std::string_view GROUP_KEYS = "qwertiyu";
inline constexpr std::array GROUP_LABEL{"Factories", "Economy", "Defence", "Sensors", "Support", "T4", "Upgrades", "Templates"};
inline constexpr std::array GROUP_ICON{"t-factory", "t-res1", "t-defence", "t-intel", "t-support", "t-t4", "upgrade", "t-tpl"};
// a submenu's letters, left to right and top to bottom; B leaves the mode
inline constexpr std::string_view ITEM_KEYS = "qwertyuiopasdfghjklzxcvnm";

// A building's group by its role, as the mock-up's list (docs/ui/concepts/src/build.py).
// Decision 6: omni sensor under Sensors, strategic defence and launcher under Defence, gate, air pad and station under Support.
inline std::optional<Group> GroupOfRole(const Ident::Unit& is) {
	using enum Ident::Role;
	if (is.Is(Ident::Domain::Naval, Sonar)) return SENSORS;
	if (!is.Building()) return std::nullopt;
	if (is.Factory()) return FACTORIES;
	switch (is.role) {
		case Generator: case Extractor: case Hydro: case EnergyStorage: case MassStorage: case Fabricator: return ECONOMY;
		case PointDefence: case AntiAir: case Torpedo: case Wall: case Shield: case Artillery: case MissileLauncher: case MissileDefence:
		case StrategicDefence: case StrategicLauncher: return DEFENCE;
		case Radar: case Sonar: case Jammer: case Omni: case Optics: return SENSORS;
		case AirPad: case EngineeringStation: case Gate: return SUPPORT;
		default: return std::nullopt;
	}
}
// superTier: the tier 4 tab. An unknown kind stays buildable, under Support.
inline Group GroupOf(const Ident::Unit& is, bool superTier) { return superTier ? SUPERS : GroupOfRole(is).value_or(SUPPORT); }

// a cell's cost: 250, 3.3k, 1.4M
inline std::string ShortCost(float v) {
	const auto one = [](float x, const char* unit) {
		auto out = HudKit::Fmt("%.1f", x);
		if (out.ends_with(".0")) out.resize(out.size() - 2);
		return out + unit;
	};
	if (v < 999.5f) return HudKit::Fmt("%.0f", v);
	if (v < 9950.0f) return one(v / 1000.0f, "k");
	if (v < 999500.0f) return HudKit::Fmt("%.0fk", v / 1000.0f);
	return one(v / 1000000.0f, "M");
}

} // namespace KT1::Core::HudBuild
