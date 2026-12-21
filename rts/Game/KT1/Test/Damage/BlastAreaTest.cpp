/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Damage/BlastArea.h (DS-000092), engine-free: the cube around a wide blast. Fixture values are invented (DESIGN).

#include "../KT1Test.h"

#include "Game/KT1/Core/Damage/BlastArea.h"

#include <cmath>

using namespace KT1::Core::Damage;

KT1_CASE("HIT-AREA-CUBE", "a wide blast reaches a target on the diagonal from outside its sphere") {
	const float pos[3] = {0, 0, 0}, half[3] = {10, 10, 10};
	// radius 100: the cube reaches 70.7 each way. The box's near corner is at (70, 70, 70), 121 out: outside the sphere
	const float corner[3] = {80, 80, 80};
	KT1_CHECK(BlastCubeTouches(pos, 100.0f, corner, half));
	const float past[3] = {80, 80, 81};      // one axis clear of the cube is enough to miss it
	KT1_CHECK(!BlastCubeTouches(pos, 100.0f, past, half));
	const float straight[3] = {105, 0, 0};   // in the sphere (95 out) but not in the cube: left to the sphere test
	KT1_CHECK(!BlastCubeTouches(pos, 100.0f, straight, half));
	const float mirrored[3] = {-80, 80, -80};
	KT1_CHECK(BlastCubeTouches(pos, 100.0f, mirrored, half));
}

KT1_CASE("HIT-AREA-CUBE-SMALL", "a blast of 3 map units or less has no cube") {
	const float pos[3] = {0, 0, 0}, half[3] = {10, 10, 10}, close[3] = {5, 5, 5};
	KT1_CHECK(!BlastCubeTouches(pos, 24.0f, close, half));
	KT1_CHECK(BlastCubeTouches(pos, 24.5f, close, half));
	KT1_CHECK(BlastGatherRadius(24.0f) == 24.0f);
	KT1_CHECK(BlastGatherBounds(24.0f) == 1.0f);
}

KT1_CASE("HIT-AREA-CUBE-GATHER", "the gather reaches every target the cube takes") {
	const float r = 100.0f, h = 10.0f, bounding = h;   // a sphere target: its upright box corner is past its radius
	const float pos[3] = {0, 0, 0}, half[3] = {h, h, h};
	const float d = r * BLAST_CUBE_HALF + h - 0.01f;
	const float corner[3] = {d, d, d};
	KT1_CHECK(BlastCubeTouches(pos, r, corner, half));
	KT1_CHECK(d * std::sqrt(3.0f) < BlastGatherRadius(r) + bounding * BlastGatherBounds(r));
}

KT1_CASE("HIT-AREA-UPRIGHT", "a turned box is measured by the upright box around it") {
	KT1_CHECK(UprightHalf(1, 0, 0, 30, 5, 10) == 30.0f);
	KT1_CHECK(UprightHalf(0, 0, -1, 30, 5, 10) == 10.0f);   // a quarter turn: the depth faces this axis
	const float s = std::sqrt(0.5f);
	KT1_CHECK(std::fabs(UprightHalf(s, 0, s, 30, 5, 10) - 40.0f * s) < 1e-3f);
}
