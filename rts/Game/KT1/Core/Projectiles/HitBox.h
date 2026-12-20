/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core: where a unit's hit volume and aim point sit (HIT-BOX, docs/parity/hit-detection.md in the game
// repo). PARITY: the original's collision box stands on the unit's position (bottom at CollisionOffsetY, top SizeY
// above it) and weapons aim at the box centre; an airborne aircraft's sphere is centred on the unit's position plus its
// sphere offset. The stock engine centres a unit's volume on the model's mid point and aims there, which sank boxes into
// the ground or floated them above it. A unit def with customParams.hit_mid ("x y z", elmos from the unit's position in
// its own frame) has its mid and aim point there; the game data puts the volume's centre on it.
// HIT-LAND: the original's aircraft goes back to its blueprint box when it lands and gets its sphere again when it takes
// off (AirUnit OnMotionVertEventChange). customParams.hit_land ("sx sy sz mx my mz", elmos) is that box's full size and
// its centre in the unit's frame; LandSwitch says which shape a state change asks for. The original also uses that box
// while the unit is being built and sets the sphere when it is finished (Unit OnStopBeingBuilt): BuildSwitch.
// HIT-QUAD: the original files every collision shape in its grid over the shape's whole bounding box, so a shot's line
// march finds any shape the line passes through. The quad field files a unit over its model radius around its position,
// so a volume larger than the model, or moved off it by hit_mid, could reach a quad the unit is not filed in and be
// missed by the projectile gather. QuadReach is the radius around the position that holds the whole volume. Engine-free.

#ifndef KT1_CORE_PROJECTILES_HITBOX_H
#define KT1_CORE_PROJECTILES_HITBOX_H

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

namespace KT1::Core::Projectiles {

// parse exactly N numbers separated by blanks into out; false (out untouched) otherwise
template<int N>
inline bool ParseFloats(const std::string& s, float out[N]) {
	const char* p = s.c_str();
	float v[N];
	for (int i = 0; i < N; ++i) {
		char* end = nullptr;
		v[i] = std::strtof(p, &end);
		if (end == p) return false;
		p = end;
	}
	while (*p == ' ' || *p == '\t') ++p;
	if (*p != '\0') return false;
	for (int i = 0; i < N; ++i) out[i] = v[i];
	return true;
}

// parse "x y z" into out; false (out untouched) unless all three are numbers
inline bool ParseHitMid(const std::string& s, float out[3]) { return ParseFloats<3>(s, out); }

// parse hit_land "sx sy sz mx my mz"; false (both untouched) unless all six are numbers and the sizes are positive
inline bool ParseHitLand(const std::string& s, float scales[3], float mid[3]) {
	float v[6];
	if (!ParseFloats<6>(s, v) || !(v[0] > 0.0f && v[1] > 0.0f && v[2] > 0.0f)) return false;
	for (int i = 0; i < 3; ++i) { scales[i] = v[i]; mid[i] = v[3 + i]; }
	return true;
}

// which shape an aircraft state change asks for: the landed box on touching down, the def's flight volume on leaving
// the ground, nothing otherwise
enum class LandShape { Keep, Box, Flight };
inline LandShape LandSwitch(bool wasLanded, bool landed) {
	if (landed == wasLanded) return LandShape::Keep;
	return landed ? LandShape::Box : LandShape::Flight;
}

// DS-000057: whether the Carry landing-cycle pass may set the volume itself. A def with hit_land has its landed box and
// flight sphere set by HitLand on the same edges (AirUnit OnMotionVertEventChange keeps the box while parked), so the
// Carry pass must leave it alone; other aircraft keep the Carry revert to the def volume
inline bool CarrySetsAirShape(bool hasHitLand) { return !hasHitLand; }

// which shape a build state change asks for: the box while the unit is being built (a new nanoframe, or a finished
// unit turned back into one), the def's flight volume when it is finished, nothing otherwise
inline LandShape BuildSwitch(bool wasBeingBuilt, bool beingBuilt) {
	if (beingBuilt == wasBeingBuilt) return LandShape::Keep;
	return beingBuilt ? LandShape::Box : LandShape::Flight;
}

// the radius around the unit's position that holds its whole hit volume: the volume's centre sits (cx, cy, cz) from the
// position (mid point plus volume offset, in the unit's frame, so the length holds under any rotation) and reaches
// boundingRadius past it; never less than the model radius the quad field used before
inline float QuadReach(float modelRadius, float boundingRadius, float cx, float cy, float cz) {
	return std::max(modelRadius, std::sqrt(cx * cx + cy * cy + cz * cz) + boundingRadius);
}

// the unit's mid point: hit_mid when the def gives a valid one, else the model's
template<class Vec, class Params>
inline Vec HitMid(Vec modelMid, const Params& params) {
	const auto it = params.find("hit_mid");
	float m[3];
	if (it == params.end() || !ParseHitMid(it->second, m)) return modelMid;
	modelMid.x = m[0];
	modelMid.y = m[1];
	modelMid.z = m[2];
	return modelMid;
}

} // namespace KT1::Core::Projectiles

#endif
