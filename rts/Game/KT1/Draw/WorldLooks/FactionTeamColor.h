/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 team colour strength by faction (audit-team-color-emissive-bloom, NEXT faction-teamcolor-strength).
// PARITY: the original's mesh shader blends team colour differently per faction, albedo = mix(base, tc * k, w):
//   UEF       w = mask,                k = 0.6
//   Aeon      w = saturate(mask * 2.5), k = mask * 0.4
//   Cybran    w = mask,                k = 1
//   Seraphim  w = mask,                k = N.V (the view-facing part of the surface)
// Our mask is texture 1 alpha. The faction is the unit name's code (a UEF, x Cybran, y Aeon, z Seraphim); any other
// keeps the plain blend. UnitArtShade.cpp sends it per texture type as kt1Faction, ModelFragProgGL4.glsl kt1ArtColor
// computes the same.

#ifndef KT1_FACTION_TEAM_COLOR_H
#define KT1_FACTION_TEAM_COLOR_H

#include <algorithm>
#include <string>

namespace KT1::FactionTeamColor {

enum Faction : int { None = 0, Uef = 1, Cybran = 2, Aeon = 3, Seraphim = 4 };

constexpr float UEF_SCALE = 0.6f;    // PARITY
constexpr float AEON_SCALE = 0.4f;   // PARITY
constexpr float AEON_MASK = 2.5f;    // PARITY

struct Blend { float weight, scale; };

inline Faction FromName(const std::string& name) {
	if (name.size() < 2 || name[name.size() - 2] != '_') return None;
	switch (name.back()) {
		case 'a': return Uef;
		case 'x': return Cybran;
		case 'y': return Aeon;
		case 'z': return Seraphim;
		default: return None;
	}
}

inline Blend Of(int faction, float mask, float ndotv) {
	mask = std::clamp(mask, 0.0f, 1.0f);
	switch (faction) {
		case Uef: return {mask, UEF_SCALE};
		case Aeon: return {std::clamp(mask * AEON_MASK, 0.0f, 1.0f), mask * AEON_SCALE};
		case Seraphim: return {mask, std::clamp(ndotv, 0.0f, 1.0f)};
		default: return {mask, 1.0f};
	}
}

} // namespace KT1::FactionTeamColor

#endif
