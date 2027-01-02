/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// KT1 team colour strength by faction (audit-team-color-emissive-bloom, NEXT faction-teamcolor-strength).
// PARITY: the original's mesh shader blends team colour differently per faction, albedo = mix(base, tc * k, w):
//   UEF       w = mask,                k = 0.6
//   Aeon      w = saturate(mask * 2.5), k = mask * 0.4
//   Cybran    w = mask,                k = 1
//   Seraphim  w = mask,                k = N.V (the view-facing part of the surface)
// Our mask is texture 1 alpha. The faction is the unit's race; a unit of none, and a commander,
// keep the plain blend. UnitArtShade.cpp sends it per texture type as kt1Faction, ModelFragProgGL4.glsl kt1ArtColor
// computes the same. The remembered ghosts (VisionOverlay/FogGL.cpp) draw with the game's shaders/art_unit.frag, whose
// plain blend GhostBlend rewrites.

#ifndef KT1_FACTION_TEAM_COLOR_H
#define KT1_FACTION_TEAM_COLOR_H

#include "Game/KT1/Core/Ident/UnitIdent.h"

#include <algorithm>
#include <string>

namespace KT1::FactionTeamColor {

enum Faction : int { None = 0, Uef = 1, Cybran = 2, Aeon = 3, Seraphim = 4 };

constexpr float UEF_SCALE = 0.6f;    // PARITY
constexpr float AEON_SCALE = 0.4f;   // PARITY
constexpr float AEON_MASK = 2.5f;    // PARITY

struct Blend { float weight, scale; };

inline Faction FromUnit(const Core::Ident::Unit& is) {
	if (is.Is(Core::Ident::Role::Commander)) return None;
	switch (is.race) {
		case Core::Ident::Race::Human: return Uef;
		case Core::Ident::Race::Arachnid: return Cybran;
		case Core::Ident::Race::Grey: return Aeon;
		case Core::Ident::Race::Hadean: return Seraphim;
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

// the plain team colour line of art_unit.frag, and Of in its place (N, V and t1 are that shader's own)
constexpr const char* PLAIN_BLEND = "vec3 albedo = mix(t1.rgb, teamColor.rgb, t1.a);";
constexpr const char* FACTION_BLEND = R"(float kt1TcW = t1.a, kt1TcK = 1.0;
	if (kt1Faction == 1) kt1TcK = 0.6;
	else if (kt1Faction == 3) { kt1TcW = clamp(t1.a * 2.5, 0.0, 1.0); kt1TcK = t1.a * 0.4; }
	else if (kt1Faction == 4) kt1TcK = clamp(dot(N, V), 0.0, 1.0);
	vec3 albedo = mix(t1.rgb, teamColor.rgb * kt1TcK, kt1TcW);)";

// false: the line was not found, and the source is unchanged. The caller declares "uniform int kt1Faction;".
inline bool GhostBlend(std::string& fragment) {
	const std::string plain = PLAIN_BLEND;
	const size_t at = fragment.find(plain);
	if (at == std::string::npos) return false;
	fragment.replace(at, plain.size(), FACTION_BLEND);
	return true;
}

} // namespace KT1::FactionTeamColor

#endif
