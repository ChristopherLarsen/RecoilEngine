/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
// DS-000131 (REQ WLK-001 v1 R4: a look tag never changes targeting): what a missile or torpedo defence takes a weapon's
// shot for. The weapon's own class decides (fx_design_class); fx_plain_class may name a look instead.

#include <string_view>

namespace KT1::Core::Defence {

struct MissileClass { bool rocket = false, torpedo = false; };

struct MissileClassInput {
	std::string_view designClass;   // fx_design_class: the class from the weapon's own values; empty in older unit data
	std::string_view plainClass;    // fx_plain_class, else fx_class: the same class, or the look that replaced it
	bool targetable = false;
	bool belowWaterOnly = false;
	bool notTactical = false;       // not_tactical: the original's projectile is no TACTICAL MISSILE
};

// DESIGN: older unit data has no fx_design_class; there the missile and torpedo look families stand for the class
constexpr std::string_view MISSILE_LOOKS = "tms_";
constexpr std::string_view TORPEDO_LOOKS = "trp_";

constexpr MissileClass ClassifyMissile(const MissileClassInput& in) {
	const bool own = !in.designClass.empty();
	const std::string_view name = own ? in.designClass : in.plainClass;
	const bool missile = name == "missile" || (!own && name.starts_with(MISSILE_LOOKS));
	const bool torpedo = name == "torpedo" || (!own && name.starts_with(TORPEDO_LOOKS));
	MissileClass out;
	// PARITY: the original's missile defences are restricted to TACTICAL MISSILE; air-to-air and gunship missiles pass them
	out.rocket = in.targetable || (missile && !in.belowWaterOnly && !in.notTactical);
	out.torpedo = !out.rocket && torpedo;   // REQ CMB-025 v1 R1
	return out;
}

} // namespace KT1::Core::Defence
