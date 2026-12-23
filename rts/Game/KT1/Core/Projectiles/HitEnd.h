/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Projectiles: HitEnd - what ended a shot, as plain types. The rules on it are in EndKind.h.
//   Apart from EndKind.h because the engine's projectile headers name these types and reach most sources.

#ifndef KT1_CORE_PROJECTILES_HIT_END_H
#define KT1_CORE_PROJECTILES_HIT_END_H

namespace KT1::Core::Projectiles {

enum class Struck : unsigned char { Nothing, GroundUnit, AirUnit, Feature, Shield, Shot };

// why a shot is gone. PARITY: the original goes by the cause: only a contact is a land or water impact, an end of life is an air
// impact at any height (an underwater one below the water), and a shot shot down draws a set of its own in place of an impact.
enum class EndCause : unsigned char {
	Unknown,     // not told: the effect is no shot's (a beam), or the shot was deleted without an explosion
	InPlace,     // its life or path ran out, or a rule burst it, with nothing struck
	Surface,     // met the ground or the water
	Struck,      // a unit, feature, shield or shot
	ShotDown,    // an interceptor or a beam ended it, and it explodes
	Removed,     // the defence rule shot it down: it goes without an explosion
};

// what an effect is told of the hit it shows, as a plain value: the struck object may be gone when the effect is drawn
struct HitEnd {
	Struck struck = Struck::Nothing;
	EndCause cause = EndCause::Unknown;
};

} // namespace KT1::Core::Projectiles

#endif
