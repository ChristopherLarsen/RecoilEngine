/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Projectiles core: where a unit's hit volume and aim point sit (HIT-BOX, docs/parity/hit-detection.md in the game
// repo). PARITY: the original's collision box stands on the unit's position (bottom at CollisionOffsetY, top SizeY
// above it) and weapons aim at the box centre; an airborne aircraft's sphere is centred on the unit's position plus its
// sphere offset. The stock engine centres a unit's volume on the model's mid point and aims there, which sank boxes into
// the ground or floated them above it. A unit def with customParams.hit_mid ("x y z", elmos from the unit's position in
// its own frame) has its mid and aim point there; the game data puts the volume's centre on it. Engine-free.

#ifndef KT1_CORE_PROJECTILES_HITBOX_H
#define KT1_CORE_PROJECTILES_HITBOX_H

#include <cstdlib>
#include <string>

namespace KT1::Core::Projectiles {

// parse "x y z" into out; false (out untouched) unless all three are numbers
inline bool ParseHitMid(const std::string& s, float out[3]) {
	const char* p = s.c_str();
	float v[3];
	for (int i = 0; i < 3; ++i) {
		char* end = nullptr;
		v[i] = std::strtof(p, &end);
		if (end == p) return false;
		p = end;
	}
	while (*p == ' ' || *p == '\t') ++p;
	if (*p != '\0') return false;
	out[0] = v[0]; out[1] = v[1]; out[2] = v[2];
	return true;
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
