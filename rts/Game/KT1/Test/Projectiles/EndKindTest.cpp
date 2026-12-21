/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core tests: how a shot ended, for its effect layers (air-end-1221).

#include "Game/KT1/Core/Projectiles/EndKind.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Projectiles;

namespace {
int Count(const EndKind& k) { return k.airOpen + k.landOpen + k.unitGround + k.unitAir + k.feature + k.shot + k.shotDown; }
constexpr float HEIGHTS[] = {-5.0f, 0.0f, 1.0f, AIR_END_ALTITUDE, 20.0f, 500.0f};
} // namespace

KT1_CASE("END-KIND-AIR", "a shot that runs out ends in the air at any height, one that meets the ground at none; without a cause the height tells") {
	for (const float altitude : HEIGHTS) {
		const EndKind out = EndKindOf(Struck::Nothing, EndCause::InPlace, altitude, Place::Dry, false);
		KT1_CHECK(out.airOpen && Count(out) == 1);
		const EndKind met = EndKindOf(Struck::Nothing, EndCause::Surface, altitude, Place::Dry, false);
		KT1_CHECK(met.landOpen && Count(met) == 1);
		const EndKind untold = EndKindOf(Struck::Nothing, EndCause::Unknown, altitude, Place::Dry, false);
		KT1_CHECK(untold.airOpen == (altitude >= AIR_END_ALTITUDE) && Count(untold) == 1);
	}
}

KT1_CASE("END-KIND-UNIT", "a unit in the air, one on the ground and a wreck are told apart at any height") {
	for (const float altitude : HEIGHTS) {
		const EndKind ground = EndKindOf(Struck::GroundUnit, EndCause::Struck, altitude, Place::Dry, false);
		KT1_CHECK(ground.unitGround && Count(ground) == 1);
		const EndKind air = EndKindOf(Struck::AirUnit, EndCause::Struck, altitude, Place::Dry, false);
		KT1_CHECK(air.unitAir && Count(air) == 1);
		const EndKind wreck = EndKindOf(Struck::Feature, EndCause::Struck, altitude, Place::Dry, false);
		KT1_CHECK(wreck.feature && Count(wreck) == 1);
	}
	KT1_CHECK(EndKindOf(Struck::GroundUnit, EndCause::Struck, 30.0f, Place::Water, false).unitGround);   // a ship at the waterline
}

KT1_CASE("END-KIND-WATER", "on and under the water only the water's own kinds show, but for a ship and a met shot") {
	for (const Place place : {Place::Water, Place::Under, Place::None})
		KT1_CHECK(Count(EndKindOf(Struck::Nothing, EndCause::Surface, 50.0f, place, false)) == 0);
	for (const Struck struck : {Struck::GroundUnit, Struck::AirUnit, Struck::Feature})
		KT1_CHECK(Count(EndKindOf(struck, EndCause::Struck, 50.0f, Place::Under, false)) == 0);
}

KT1_CASE("END-KIND-WATERLINE", "a shot that runs out at the water surface is over it or under it; a real contact stays on it") {
	KT1_CHECK(PlaceOf(Place::Water, Struck::Nothing, EndCause::InPlace, 1.0f) == Place::Dry);
	KT1_CHECK(PlaceOf(Place::Water, Struck::Nothing, EndCause::InPlace, 0.0f) == Place::Dry);
	KT1_CHECK(PlaceOf(Place::Water, Struck::Nothing, EndCause::InPlace, -1.0f) == Place::Under);
	KT1_CHECK(PlaceOf(Place::Water, Struck::Nothing, EndCause::Surface, 1.0f) == Place::Water);
	KT1_CHECK(PlaceOf(Place::Water, Struck::Nothing, EndCause::Unknown, 1.0f) == Place::Water);
	KT1_CHECK(PlaceOf(Place::Water, Struck::GroundUnit, EndCause::Struck, 1.0f) == Place::Water);
	for (const Place place : {Place::None, Place::Dry, Place::Under})
		KT1_CHECK(PlaceOf(place, Struck::Nothing, EndCause::InPlace, -1.0f) == place);
}

KT1_CASE("END-KIND-SHOT", "an interceptor that meets its shot is no air end, above and under the water; a shield hit is none of these") {
	for (const Place place : {Place::Dry, Place::Under}) {
		const EndKind k = EndKindOf(Struck::Shot, EndCause::Struck, 200.0f, place, true);
		KT1_CHECK(k.shot && Count(k) == 1);
	}
	KT1_CHECK(Count(EndKindOf(Struck::Shield, EndCause::Struck, 200.0f, Place::Dry, false)) == 0);
}

KT1_CASE("END-KIND-SHOTDOWN", "a shot shot down shows its own layers alone at any height and depth, or its mid-air ones where the look has none") {
	for (const EndCause cause : {EndCause::ShotDown, EndCause::Removed})
		for (const Place place : {Place::Dry, Place::Water, Place::Under})
			for (const float altitude : HEIGHTS) {
				const EndKind own = EndKindOf(Struck::Nothing, cause, altitude, place, true);
				KT1_CHECK(own.shotDown && Count(own) == 1);
				const EndKind none = EndKindOf(Struck::Nothing, cause, altitude, place, false);
				KT1_CHECK(none.airOpen && Count(none) == 1);
			}
	KT1_CHECK(!EndKindOf(Struck::Nothing, EndCause::InPlace, 200.0f, Place::Dry, true).shotDown);
}

KT1_CASE("END-KIND-CAUSE", "an explosion's cause: shot down before what was struck, that before a surface, and an untold one is an end in place") {
	KT1_CHECK(ExplosionCause(EndCause::Unknown, false) == EndCause::InPlace);
	KT1_CHECK(ExplosionCause(EndCause::Unknown, true) == EndCause::Struck);
	KT1_CHECK(ExplosionCause(EndCause::Surface, false) == EndCause::Surface);
	KT1_CHECK(ExplosionCause(EndCause::Surface, true) == EndCause::Struck);
	KT1_CHECK(ExplosionCause(EndCause::ShotDown, true) == EndCause::ShotDown);   // struck: its own weapon
	KT1_CHECK(ExplosionCause(EndCause::ShotDown, false) == EndCause::ShotDown);
}

KT1_CASE("END-KIND-CHILD", "a delayed child effect is told its parent's hit; a shot-down layer's child is told none, so its ordinary layers show") {
	const HitEnd unit = ChildEnd({Struck::AirUnit, EndCause::Struck});
	KT1_CHECK(unit.struck == Struck::AirUnit && unit.cause == EndCause::Struck);
	const HitEnd open = ChildEnd({Struck::Nothing, EndCause::InPlace});
	KT1_CHECK(open.struck == Struck::Nothing && open.cause == EndCause::InPlace);
	for (const EndCause cause : {EndCause::ShotDown, EndCause::Removed}) {
		const HitEnd down = ChildEnd({Struck::Shot, cause});
		KT1_CHECK(down.struck == Struck::Nothing && down.cause == EndCause::Unknown);
	}
}
