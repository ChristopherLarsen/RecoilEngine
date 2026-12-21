/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Projectiles: EndKind - how a shot ended, for the effect layers that show at one kind of ending only (air-end-1221).
//   The engine's own flags tell the height ("air" starts 20 elmos up) and whether a unit was struck, and a layer's flags are
//   joined by "or", so each ending needs a flag of its own. PARITY: the original's impact kinds, one effect set each.
//   The water's endings are WaterHit's. Graphics only.

#ifndef KT1_CORE_PROJECTILES_END_KIND_H
#define KT1_CORE_PROJECTILES_END_KIND_H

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

constexpr bool IsShotDown(EndCause cause) { return cause == EndCause::ShotDown || cause == EndCause::Removed; }

// what an effect started by a layer of another one is told. A shot-down layer already chose its child, whose own layers are
// ordinary ones: told the same, a child would show nothing.
constexpr HitEnd ChildEnd(HitEnd parent) { return IsShotDown(parent.cause) ? HitEnd() : parent; }

// told: what the caller knows (Unknown: nothing)
constexpr EndCause ExplosionCause(EndCause told, bool struckSomething) {
	if (told == EndCause::ShotDown) return told;
	if (struckSomething) return EndCause::Struck;
	return told == EndCause::Unknown ? EndCause::InPlace : told;
}

// where the explosion is, by the surface the engine gives its height; None: a place without effects
enum class Place : unsigned char { None, Dry, Water, Under };

// a shot that runs out within the engine's band at the water surface met no water: it is over it or under it
constexpr Place PlaceOf(Place place, Struck struck, EndCause cause, float y) {
	if (place != Place::Water || struck != Struck::Nothing || cause != EndCause::InPlace) return place;
	return y < 0.0f ? Place::Under : Place::Dry;
}

constexpr float AIR_END_ALTITUDE = 4.0f;   // DESIGN: elmos over the ground, for an end of Unknown cause only

struct EndKind {
	bool airOpen = false;       // ran out in mid-air, nothing struck
	bool landOpen = false;      // the ground itself, nothing struck
	bool unitGround = false;    // a unit that stands or floats
	bool unitAir = false;       // a unit in the air
	bool feature = false;       // a wreck, tree or rock
	bool shot = false;          // an interceptor that met its shot, at any depth
	bool shotDown = false;      // shot down, at any depth
};

// ownShotDown: the look has layers for a shot shot down; without them its mid-air layers stand in
constexpr EndKind EndKindOf(Struck struck, EndCause cause, float altitude, Place place, bool ownShotDown) {
	EndKind k;
	if (IsShotDown(cause)) {
		k.shotDown = ownShotDown;
		k.airOpen = !ownShotDown;
		return k;
	}
	const bool open = struck == Struck::Nothing && place == Place::Dry;
	const bool inAir = cause == EndCause::InPlace || (cause == EndCause::Unknown && altitude >= AIR_END_ALTITUDE);
	const bool under = place == Place::Under;
	k.airOpen = open && inAir;
	k.landOpen = open && !inAir;
	k.unitGround = struck == Struck::GroundUnit && !under;
	k.unitAir = struck == Struck::AirUnit && !under;
	k.feature = struck == Struck::Feature && !under;
	k.shot = struck == Struck::Shot;
	return k;
}

} // namespace KT1::Core::Projectiles

#endif
