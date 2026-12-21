/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move/AdjacentSlope.h, engine-free: the slope limit is the rise along a cell's edges (DS-000255, MOV-009 v10 R11).

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/AdjacentSlope.h"

#include <cmath>

using namespace KT1::Core::Move;

namespace {
const float LIMIT = 1.0f - std::cos(std::atan(0.75f)); // a rise of 0.75, as MoveDefHandler keeps it
constexpr float SIDE = 8.0f;

// a cell of the plane h = 100 + a i + b j
bool Blocked(float a, float b) { return TooSteep(AdjacentRise(100.0f, 100.0f + a, 100.0f + b, 100.0f + a + b), SIDE, LIMIT); }
}

KT1_CASE("MOVE-DS255-DIAGONAL", "a slope that runs diagonally is passable while each edge keeps to the limit") {
	// face normal rule: gradient 0.994, 1 - cos = 0.291 > 0.2, blocked; along each edge it is 0.703
	KT1_CHECK(1.0f - 1.0f / std::sqrt(1.0f + 2.0f * (5.625f / SIDE) * (5.625f / SIDE)) > LIMIT);
	KT1_CHECK(!Blocked(5.625f, 5.625f));
	KT1_CHECK(!Blocked(-5.625f, 5.625f));
	KT1_CHECK(Blocked(6.25f, 6.25f));
}

KT1_CASE("MOVE-DS255-LIMIT", "a rise equal to the limit is passable, one above it is not, in both directions and up or down") {
	KT1_CHECK(!Blocked(0.0f, 0.0f));
	KT1_CHECK(!Blocked(6.0f, 0.0f));
	KT1_CHECK(!Blocked(0.0f, -6.0f));
	KT1_CHECK(!Blocked(6.0f, 6.0f));
	KT1_CHECK(Blocked(6.0625f, 0.0f));
	KT1_CHECK(Blocked(0.0f, -6.0625f));
	// one raised corner touches two edges
	KT1_CHECK(TooSteep(AdjacentRise(0.0f, 0.0f, 0.0f, 6.5f), SIDE, LIMIT));
	KT1_CHECK(!TooSteep(AdjacentRise(0.0f, 0.0f, 0.0f, 5.9f), SIDE, LIMIT));
}

KT1_CASE("MOVE-DS255-NO-LIMIT", "a class whose limit is 90 degrees or more has no slope test") {
	KT1_CHECK(!TooSteep(1000.0f, SIDE, 1.0f));
	KT1_CHECK(!TooSteep(1000.0f, SIDE, 1.5f));
}
