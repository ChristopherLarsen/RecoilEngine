/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move RaisedPlatform: deck lift and the platform pick (03-056).

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/RaisedPlatform.h"

using namespace KT1::Core::Move;

KT1_CASE("MOVE-PLATFORM-CONTACT", "03-056 deliberate deck height must not turn a grounded unit airborne") {
	const float ground = 10.0f;
	const float deck = ground + 4.0f;
	KT1_CHECK_EQ(deck - ContactLift(deck, ground, false), ground);
	KT1_CHECK_EQ(ContactLift(4.0f, -8.0f, true), 4.0f);
	KT1_CHECK_EQ(ContactLift(-6.0f, -8.0f, false), 2.0f);
	KT1_CHECK_EQ(ContactLift(9.0f, ground, false), 0.0f);
}

KT1_CASE("MOVE-PLATFORM-FACING", "03-056 the raised exit and its cross slope follow all four build facings") {
	const float exit[] = {-2, 4, 2, 2, 4, 6, -2, 8, 0, 2, 8, 0};
	// Local (+1,+6) has height 2.5. Its opposite side has height 1.5.
	KT1_CHECK_EQ(Lift(exit, 12, 50, 100, 51, 106, 0), 2.5f);
	KT1_CHECK_EQ(Lift(exit, 12, 50, 100, 56, 99, 1), 2.5f);
	KT1_CHECK_EQ(Lift(exit, 12, 50, 100, 49, 94, 2), 2.5f);
	KT1_CHECK_EQ(Lift(exit, 12, 50, 100, 44, 101, 3), 2.5f);
	KT1_CHECK_EQ(Lift(exit, 12, 50, 100, 44, 99, 3), 1.5f);
	KT1_CHECK_EQ(Lift(exit, 12, 50, 100, 51, 106, 1), 0.0f);
}

KT1_CASE("MOVE-RAISED-PLATFORM", "a flat deck lifts its centre by the deck height and nothing outside; a ramp lifts midway and nothing at the low edge, the first of two overlapping quads wins; the pick takes the nearest immobile, alive owner with quads and none when there is none") {
	// flat deck at owner (100, 100): every vertex at height 4.02
	const float deck[] = {-8.0f, -12.0f, 4.02f, 8.0f, -12.0f, 4.02f, -8.0f, 14.0f, 4.02f, 8.0f, 14.0f, 4.02f};
	KT1_CHECK_EQ(Lift(deck, 12, 100.0f, 100.0f, 100.0f, 100.0f), 4.02f);
	KT1_CHECK_EQ(Lift(deck, 12, 100.0f, 100.0f, 120.0f, 100.0f), 0.0f);

	// ramp at owner (100, 100): height runs 0 at the left edge to 8.04 at the right edge
	const float ramp[] = {-10.0f, -10.0f, 0.0f, 10.0f, -10.0f, 8.04f, -10.0f, 10.0f, 0.0f, 10.0f, 10.0f, 8.04f};
	KT1_CHECK_EQ(Lift(ramp, 12, 100.0f, 100.0f, 100.0f, 100.0f), 4.02f);
	KT1_CHECK_EQ(Lift(ramp, 12, 100.0f, 100.0f, 90.0f, 100.0f), 0.0f);

	// overlapping quads: the first containing quad wins (the flat deck over the taller one behind it)
	const float decks[] = {-8.0f, -12.0f, 4.02f, 8.0f, -12.0f, 4.02f, -8.0f, 14.0f, 4.02f, 8.0f, 14.0f, 4.02f,
	                       -8.0f, -12.0f, 9.0f, 8.0f, -12.0f, 9.0f, -8.0f, 14.0f, 9.0f, 8.0f, 14.0f, 9.0f};
	KT1_CHECK_EQ(Lift(decks, 24, 100.0f, 100.0f, 100.0f, 100.0f), 4.02f);

	// pick: nearer mobile, dead and quads-less candidates are skipped; the farther good one wins
	const Cand cands[] = {
		{1.0f, 0.0f, 0.0f, true, false, true},
		{0.0f, 0.0f, 0.0f, false, true, true},
		{0.5f, 0.0f, 0.0f, false, false, false},
		{10.0f, 3.0f, 4.0f, false, false, true},
	};
	KT1_CHECK_EQ(Pick(cands, 4), 3);
	KT1_CHECK_EQ(Pick(cands, 3), -1);
	KT1_CHECK_EQ(Pick(nullptr, 0), -1);
}
