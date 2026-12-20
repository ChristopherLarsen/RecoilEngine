/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 landed-aircraft volume (HIT-LAND) and quad filing reach (HIT-QUAD) cases. The values are the original's T3 air
// superiority fighter: a 1 x 0.3 x 1 map unit box set 0.2 back (CollisionOffsetZ), and a 2.2 map unit sphere in flight
// (1 map unit = 8 elmos). Engine-free: the engine side (HitLand.cpp, QuadField.cpp) only applies these.

#include <cmath>
#include <string>

#include "Game/KT1/Core/Projectiles/HitBox.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Projectiles;

bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

// the 1D span of quads a radius around x covers, as CQuadField::GetQuads takes it on one axis (128-elmo quads)
constexpr float QUAD = 128.0f;
int QuadOf(float x) { return static_cast<int>(std::floor(x / QUAD)); }
bool Covers(float pos, float reach, int quad) { return QuadOf(pos - reach) <= quad && quad <= QuadOf(pos + reach); }
} // namespace

KT1_CASE("HIT-LAND-PARSE", "HIT-LAND: hit_land gives the landed box's size and centre; anything malformed is refused") {
	float s[3] = { -1, -1, -1 }, m[3] = { -1, -1, -1 };
	KT1_CHECK(ParseHitLand("8 2.4 8 0 1.2 -1.6", s, m));                  // PARITY:HIT-LAND UAA0303 box 1 x 0.3 x 1, offset Z -0.2
	KT1_CHECK(Near(s[0], 8.0f) && Near(s[1], 2.4f) && Near(s[2], 8.0f));
	KT1_CHECK(Near(m[0], 0.0f) && Near(m[1], 1.2f) && Near(m[2], -1.6f));  // box centre: SizeY / 2 up, 0.2 x 8 back
	for (const char* bad : { "", "8 2.4 8", "8 2.4 8 0 1.2", "8 2.4 8 0 1.2 -1.6 7", "8 2.4 x 0 1.2 -1.6",
	                         "0 2.4 8 0 1.2 -1.6", "8 -2.4 8 0 1.2 -1.6" }) {
		float a[3] = { 5, 5, 5 }, b[3] = { 6, 6, 6 };
		KT1_CHECK(!ParseHitLand(bad, a, b));
		KT1_CHECK(a[0] == 5 && a[1] == 5 && a[2] == 5 && b[0] == 6 && b[1] == 6 && b[2] == 6);
	}
}

KT1_CASE("HIT-LAND-SWITCH", "HIT-LAND: touching down asks for the box, leaving the ground for the flight volume, else nothing") {
	KT1_CHECK(LandSwitch(false, true) == LandShape::Box);     // PARITY:HIT-LAND new vertical state Bottom: RevertCollisionShape
	KT1_CHECK(LandSwitch(true, false) == LandShape::Flight);  // PARITY:HIT-LAND old state Bottom: the sphere again
	KT1_CHECK(LandSwitch(false, false) == LandShape::Keep);   // flying to landing, landing to flying: no change
	KT1_CHECK(LandSwitch(true, true) == LandShape::Keep);
}

KT1_CASE("HIT-LAND-SHAPES", "HIT-LAND: the landed box is far smaller than the flight sphere, so a landed fighter is a small target again") {
	float s[3], m[3];
	KT1_CHECK(ParseHitLand("8 2.4 8 0 1.2 -1.6", s, m));
	const float boxBound = 0.5f * std::sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
	const float sphere = 2.2f * 8.0f;                                       // PARITY:HIT-LAND UAA0303 SizeSphere 2.2
	KT1_CHECK(boxBound < 6.0f && sphere > 17.5f && sphere < 17.7f);
	KT1_CHECK(m[1] - s[1] / 2 > -1e-4f);                                     // the box's bottom sits on the unit's position
}

KT1_CASE("HIT-QUAD-MISS", "HIT-QUAD: a volume wider than the model is filed over all the quads it reaches") {
	// a flying fighter at x = 120 with a 5-elmo model radius: filed by model radius it sits in quad 0 only, but its
	// 17.6-elmo sphere reaches x = 137.6, into quad 1, where a shot at x = 134 gathers (its step reaches 4 elmos)
	const float pos = 120.0f, model = 5.0f, sphere = 2.2f * 8.0f;          // PARITY:HIT-LAND UAA0303 SizeSphere 2.2
	const float shot = 134.0f, step = 4.0f;
	KT1_CHECK(std::fabs(shot - pos) < sphere);                              // the shot is inside the sphere
	KT1_CHECK(!Covers(pos, model, QuadOf(shot)));                           // the old filing: missed
	KT1_CHECK(QuadOf(shot - step) == 1 && QuadOf(shot + step) == 1);        // the gather looks in quad 1 only
	const float reach = QuadReach(model, sphere, 0.0f, 0.0f, 0.0f);
	KT1_CHECK(Near(reach, sphere));
	KT1_CHECK(Covers(pos, reach, QuadOf(shot)));                            // the new filing: found
}

KT1_CASE("HIT-QUAD-OFFSET", "HIT-QUAD: a volume moved off the position (hit_mid, volume offset) widens the reach by that distance") {
	// a 40-elmo wide box (half diagonal about 20.8) centred 30 elmos ahead of a unit with a 10-elmo model radius
	const float bound = 0.5f * std::sqrt(40.0f * 40.0f + 8.0f * 8.0f + 8.0f * 8.0f);
	const float reach = QuadReach(10.0f, bound, 0.0f, 0.0f, 30.0f);
	KT1_CHECK(Near(reach, 30.0f + bound));
	const float reachTilted = QuadReach(10.0f, bound, 18.0f, 0.0f, 24.0f);  // the same 30 elmos, rotated
	KT1_CHECK(Near(reach, reachTilted));
	KT1_CHECK(Near(QuadReach(10.0f, 3.0f, 0.0f, 2.0f, 0.0f), 10.0f));      // never below the model radius
	// every point of the volume lies within the reach: the far corner and the far face of the box
	KT1_CHECK(30.0f + 20.0f <= reach && std::sqrt(50.0f * 50.0f + 4.0f * 4.0f + 4.0f * 4.0f) <= reach + 1e-3f);
}

KT1_CASE("HIT-LAND-BUILD", "HIT-LAND: a unit being built has the landed box; finishing it gives the flight volume") {
	KT1_CHECK(BuildSwitch(false, true) == LandShape::Box);     // PARITY:HIT-LAND a new nanoframe keeps its blueprint box
	KT1_CHECK(BuildSwitch(true, false) == LandShape::Flight);  // PARITY:HIT-LAND Unit OnStopBeingBuilt sets the sphere
	KT1_CHECK(BuildSwitch(false, false) == LandShape::Keep);   // created finished (spawned): the def volume from the start
	KT1_CHECK(BuildSwitch(true, true) == LandShape::Keep);
	// a fighter finished on its factory pad is still landed, and takes off later: the flight volume stays
	KT1_CHECK(BuildSwitch(true, false) == LandShape::Flight && LandSwitch(true, false) == LandShape::Flight);
}

KT1_CASE("HIT-DS57-CARRY-KEEPS-LANDED-BOX", "HIT-LAND: the Carry landing pass leaves a hit_land aircraft's landed box in place") {
	// PARITY:HIT-LAND AirUnit OnMotionVertEventChange: Bottom reverts to the box and only leaving Bottom sets the sphere,
	// so after touchdown nothing else may put the flight sphere back while the aircraft is parked
	KT1_CHECK(!CarrySetsAirShape(true));
	KT1_CHECK(LandSwitch(false, true) == LandShape::Box);    // HitLand installs the box on touchdown
	KT1_CHECK(LandSwitch(true, true) == LandShape::Keep);    // and nothing changes it while landed
	KT1_CHECK(LandSwitch(true, false) == LandShape::Flight); // the sphere returns only on take-off
	KT1_CHECK(CarrySetsAirShape(false));                      // control: an aircraft without hit_land keeps the Carry revert
}
