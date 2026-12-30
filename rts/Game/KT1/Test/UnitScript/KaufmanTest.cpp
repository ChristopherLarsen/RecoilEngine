/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "Game/KT1/Core/UnitScript/Kaufman.h"
#include "Game/KT1/Test/KT1Test.h"

#include <cmath>

namespace K = KT1::Core::UnitScript::Kaufman;
namespace {
struct Vec {
	float x, y, z;
	Vec operator+(Vec v) const { return {x + v.x, y + v.y, z + v.z}; }
	Vec operator-(Vec v) const { return {x - v.x, y - v.y, z - v.z}; }
	Vec operator*(float f) const { return {x * f, y * f, z * f}; }
};

constexpr Vec PIVOT{0, 5.64f, -7.86f};
constexpr Vec BOW{0, 0, 1}, SIDE{1, 0, 0};
constexpr float REACH = 1.176f;
}

KT1_CASE("UNITSCRIPT-KAUFMAN-TRAVEL", "the fore slide stays inside its crosshead and the aft cradle stays on its bearings") {
	// DESIGN: 12-sided crosshead inradius > 0.282, tube radius 0.09.
	KT1_CHECK(K::FORE_STROKE > 0 && std::hypot(K::FORE_STROKE, 0.09f) < 0.282f);
	KT1_CHECK(K::AFT_STROKE > 0 && K::AFT_STROKE < 0.104f); // clearance to turntable at full elevation
}

KT1_CASE("UNITSCRIPT-KAUFMAN-SECTORS", "forward fire clears the rim and aerial only when high enough") {
	for (float reach : {REACH, REACH - K::AFT_STROKE}) {
		for (float slope : {0.0f, 0.5f, 0.7f, 0.84f, 1.5f}) {
			const Vec d{0, slope, 1};
			const Vec p = PIVOT + d * (reach / std::sqrt(1 + slope * slope));
			KT1_CHECK_EQ(K::Blocked(p, d, SIDE, d), slope < 0.84f);
		}
		for (float sign : {-1.0f, 1.0f}) {
			const Vec d{sign * 0.9f, 0, 1};
			const Vec side{1, 0, -sign * 0.9f};
			const float length = std::sqrt(1.81f);
			KT1_CHECK(!K::Blocked(PIVOT + d * (reach / length), d, side * (1 / length), d));
		}
		for (Vec d : {Vec{0,0,-1}, Vec{0,1,0}, Vec{1,0,0}, Vec{-1,0,0}})
			KT1_CHECK(!K::HitsStack(PIVOT + d * reach, d));
	}
}

KT1_CASE("UNITSCRIPT-KAUFMAN-SLEW", "a clear lead point cannot excuse a blocked barrel or vice versa") {
	const Vec p = PIVOT + BOW * REACH;
	KT1_CHECK(K::Blocked(p, BOW, SIDE, SIDE));
	KT1_CHECK(K::Blocked(p, SIDE, BOW, BOW));
	for (float x : {-1.31f, 1.31f}) {
		const Vec edge{x, 5.64f, -7};
		KT1_CHECK(!K::HitsStack(edge, BOW));
		KT1_CHECK(K::Blocked(edge, BOW, SIDE, BOW));
	}
}
