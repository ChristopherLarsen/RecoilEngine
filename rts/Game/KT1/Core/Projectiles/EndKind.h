/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Projectiles: EndKind - how a shot ended, for the effect layers that show at one kind of ending only (air-end-1221).
//   The engine's own flags tell the height ("air" starts 20 elmos up) and whether a unit was struck, and a layer's flags are
//   joined by "or", so each ending needs a flag of its own. PARITY: the original's impact kinds, one effect set each.
//   The water's endings are WaterHit's. Graphics only.

#ifndef KT1_CORE_PROJECTILES_END_KIND_H
#define KT1_CORE_PROJECTILES_END_KIND_H

namespace KT1::Core::Projectiles {

enum class Struck { Nothing, GroundUnit, AirUnit, Feature, Shield, Shot };

constexpr float AIR_END_ALTITUDE = 4.0f;   // DESIGN: elmos over the ground; a ground hit ends on the ground itself

struct EndKind {
	bool airOpen = false;       // ran out in mid-air, nothing struck
	bool landOpen = false;      // the ground itself, nothing struck
	bool unitGround = false;    // a unit that stands or floats
	bool unitAir = false;       // a unit in the air
	bool feature = false;       // a wreck, tree or rock
	bool shot = false;          // an interceptor that met its shot, at any depth
};

// dry: neither on nor under the water, by the surface the engine gives the explosion's height; under: under the water
constexpr EndKind EndKindOf(Struck struck, float altitude, bool dry, bool under) {
	EndKind k;
	k.airOpen = struck == Struck::Nothing && dry && altitude >= AIR_END_ALTITUDE;
	k.landOpen = struck == Struck::Nothing && dry && altitude < AIR_END_ALTITUDE;
	k.unitGround = struck == Struck::GroundUnit && !under;
	k.unitAir = struck == Struck::AirUnit && !under;
	k.feature = struck == Struck::Feature && !under;
	k.shot = struck == Struck::Shot;
	return k;
}

} // namespace KT1::Core::Projectiles

#endif
