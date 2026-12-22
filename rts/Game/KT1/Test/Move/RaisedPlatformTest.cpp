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

KT1_CASE("MOVE-HATCHERY-DECK", "Hatchery follows the raised centre, bridged channels, side exits, clipped corners and both ramps at each facing") {
	// DESIGN: the three T1-FAC-LAND-X platform strips and R3 build pivot, elmos.
	const float q[] = {
		-11,-20,0, 11,-20,0, -11,-16,3.08f, 11,-16,3.08f,
		-11,-16,3.08f, 11,-16,3.08f, -11,14,3.08f, 11,14,3.08f,
		-11,14,3.08f, 11,14,3.08f, -11,20,0, 11,20,0,
	};
	constexpr float top = 3.20f;
	for (int facing = 0; facing < 4; ++facing) {
		const auto deck = [&](float x, float z) {
			for (int i = 0; i < facing; ++i) {
				const float prev = x;
				x = z;
				z = -prev;
			}
			return Lift(q, 36, 128, 64, x + 128, z + 64, facing, top);
		};
		KT1_CHECK_EQ(deck(0, 0), top);
		KT1_CHECK_EQ(deck(4, 4), top);
		KT1_CHECK_EQ(deck(5, 5), 3.08f);
		KT1_CHECK(std::fabs(deck(5.175f, 0) - 3.14f) < 0.00001f);
		KT1_CHECK_EQ(deck(0, -18), 1.54f);
		KT1_CHECK_EQ(deck(0, 17), 1.54f);
		KT1_CHECK_EQ(deck(0, 20), 0.0f);
		KT1_CHECK_EQ(deck(0, -20), 0.0f);
		for (const float sign: {-1.0f, 1.0f}) {
			KT1_CHECK_EQ(deck(sign * 8, 0), 3.08f);
			KT1_CHECK_EQ(deck(sign * 15.5f, 2.8f), 1.54f);
			KT1_CHECK_EQ(deck(sign * 15.5f, -18), 1.54f);
			KT1_CHECK_EQ(deck(sign * 17, 17), 0.0f);
			KT1_CHECK_EQ(deck(sign * 20, 0), 0.0f);
			KT1_CHECK_EQ(deck(sign * 27.24f, 0), 0.0f);
			float previous = top;
			for (int i = 0; i <= 320; ++i) {
				const float point = sign * i * 0.125f;
				const float y = deck(point, 0);
				KT1_CHECK(y <= previous && previous - y < 0.06f);
				previous = y;
			}
		}
	}
	KT1_CHECK_EQ(Lift(q, 36, 0, 0, 0, 0), 3.08f);
	KT1_CHECK_EQ(Lift(q, 36, 0, 0, 15, 0), 0.0f);
	KT1_CHECK_EQ(Lift(nullptr, 0, 0, 0, 0, 0, 0, top), 0.0f);
}

KT1_CASE("MOVE-HATCHERY-MODELS", "every Arachnid land factory has the Hatchery's deck and arm stops; no other factory has") {
	for (const char* model : {"t1_fac_land_x", "t2_fac_land_x", "t2_sfac_land_x", "t3_fac_land_x", "t3_sfac_land_x"}) KT1_CHECK(HatcheryModel(model));
	for (const char* model : {"", "t1_fac_land_a", "t2_fac_land_y", "t3_sfac_land_z", "t2_fac_air_x", "t3_fac_nav_x", "t3_fac_land_x2"}) KT1_CHECK(!HatcheryModel(model));
}

KT1_CASE("MOVE-HATCHERY-SUPPORT", "a crest supports the centre and the trailing contact stays on the ramp after the nose is clear") {
	KT1_CHECK_EQ(DeckSupport(3.2f, 3.08f, 3.08f, 3.08f, 3.08f, false), 3.2f);
	KT1_CHECK_EQ(DeckSupport(0, 0, 0, 1.5f, 1.5f, false), 0.75f);
	KT1_CHECK_EQ(DeckSupport(0, 0, 0, 1.5f, 1.5f, true), 1.5f);
	KT1_CHECK_EQ(DeckSupport(10, 10, 10, 10, 12, false), 11.0f);
	KT1_CHECK_EQ(DeckSupport(0, 0, 0, 0, 0, false), 0.0f);
}
