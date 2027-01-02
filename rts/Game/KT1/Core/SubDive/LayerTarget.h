/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#pragma once
// KT1 N1, engine-free. Parity (faf-re, read for reference): the original judges a weapon's targets by the target's layer now
// (FireTargetLayerCaps), and its attack task ends once the attacker can no longer attack the target (CUnitAttackTargetTask).

namespace KT1::Core::SubDive {

// the category bits a submarine carries: surface on the Water layer, underwater on the Sub layer
constexpr unsigned int SubLayerCategory(unsigned int cat, unsigned int surface, unsigned int under, bool dived) {
	return (cat & ~(surface | under)) | (dived ? under : surface);
}

// the category bits an aircraft carries (DS-000112): surface while it stands landed, its def's own in the air. A def without the
// air category (a decoy) keeps its bits
constexpr unsigned int AirLayerCategory(unsigned int cat, unsigned int defCat, unsigned int air, unsigned int surface, bool landed) {
	if ((defCat & air) == 0) return cat;
	return (cat & ~(air | surface)) | (landed ? surface : (defCat & (air | surface)));
}

// whether a weapon can attack the target on its layer now: its target categories, and no under-water target for a
// weapon above the water that is not a water weapon. LOS, range and aim are judged elsewhere.
constexpr bool LayerAllows(unsigned int targetCat, unsigned int onlyCat, bool waterWeapon, bool ownerUnder, bool targetUnder) {
	if ((targetCat & onlyCat) == 0) return false;
	return waterWeapon || ownerUnder || !targetUnder;
}

// Whether a weapon of a ship that dives has any target in the ship's layer now: dived, only a weapon for under water (a torpedo) and one
// that fires from there (a submarine's missiles) do, the same targets as at the surface. PARITY: the original's weapons name their targets
// per layer of the shooter, and the deck guns and anti-air racks name none for Sub
constexpr bool ShooterLayerHasTargets(bool down, bool waterWeapon, bool fireSubmersed) { return !down || waterWeapon || fireSubmersed; }

// DS-000162 (PARITY:faf-re UnitWeapon::CanAttackTarget, a ground target needs the Land or Water layer): a weapon that takes
// aircraft only cannot fire at a point on the ground
// PARITY:DS-000198 (UnitWeapon::CanAttackTarget, CannotAttackGround): noGround, the weapon takes no point on the ground whatever
// its categories are (an anti-air gun that also reaches landed aircraft)
constexpr bool GroundPointAllowed(unsigned int onlyCat, unsigned int air, bool noGround) {
	return !noGround && (onlyCat == 0 || (onlyCat & ~air) != 0);
}

// PARITY:DS-000198 (TargetRestrictOnlyAllow = AIR): such an anti-air gun takes aircraft only, in flight or landed. defCat: the
// target's own categories, which a landed aircraft keeps. A weapon with no air target (a torpedo) is not meant
constexpr bool AircraftOnlyAllows(unsigned int defCat, unsigned int onlyCat, unsigned int air, bool noGround) {
	return !noGround || (onlyCat & air) == 0 || (defCat & air) != 0;
}

// PARITY (DAA0206_unit.bp FireTargetLayerCapsTable: the Air row has no Air, the Land and Water rows have it): such a unit takes an
// aircraft in flight only while it is down itself. The categories as they are now: a landed aircraft carries surface (DS-000112).
constexpr bool ShooterLayerTakesAir(bool airOnlyWhenDown, unsigned int ownerCat, unsigned int targetCat, unsigned int air) {
	return !airOnlyWhenDown || (targetCat & air) == 0 || (ownerCat & air) == 0;
}

// whether a unit may take an Attack order on a ground point: a weapon the order uses can fire there. A unit with no such
// weapon at all (it explodes itself) is judged elsewhere
template<class Weapons, class Uses, class Takes>
bool GroundOrderAllowed(const Weapons& weapons, Uses uses, Takes takes) {
	bool any = false;
	for (const auto& w : weapons) {
		if (!uses(w)) continue;
		if (takes(w)) return true;
		any = true;
	}
	return !any;
}

// shooter-layer cap (original: FireTargetLayerCapsTable): a weapon flagged no-fire-on-seabed cannot attack while its owner is on
// the Seabed layer (the amphibious tanks' guns; only the torpedo fires from there).
constexpr bool SeabedFireBlocked(bool noFireOnSeabed, bool ownerOnSeabed) {
	return noFireOnSeabed && ownerOnSeabed;
}

// PARITY: no torpedo launcher of a ground or naval unit has Land among the layers it fires from: a destroyer that walked ashore
// and an amphibious tank on the beach hold their torpedoes. Aircraft are not asked.
constexpr bool LandTorpedoBlocked(bool torpedo, bool ownerOnLand) {
	return torpedo && ownerOnLand;
}

} // namespace KT1::Core::SubDive
