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

// shooter-layer cap (original: FireTargetLayerCapsTable): a weapon flagged no-fire-on-seabed cannot attack while its owner is on
// the Seabed layer (the amphibious tanks' guns; only the torpedo fires from there).
constexpr bool SeabedFireBlocked(bool noFireOnSeabed, bool ownerOnSeabed) {
	return noFireOnSeabed && ownerOnSeabed;
}

} // namespace KT1::Core::SubDive
