/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 shots ahead cases (SHOT-AHEAD): what a hit put near a later shot sends that shot back to its own full test.

#include <limits>

#include "Game/KT1/Core/Projectiles/ShotsAhead.h"
#include "Game/KT1/Test/KT1Test.h"

using KT1::Core::Projectiles::PlacedNear;

KT1_CASE("SHOT-AHEAD-NEAR", "a shot near something newly placed is tested again, a far one is not") {
	PlacedNear p;
	p.Begin();
	KT1_CHECK(!p.Any(0.0f, 0.0f, 1000.0f));
	p.Note(100.0f, 0.0f, 10.0f);
	KT1_CHECK(p.Any(100.0f, 0.0f, 1.0f));
	KT1_CHECK(p.Any(70.0f, 0.0f, 20.0f));    // they touch
	KT1_CHECK(!p.Any(50.0f, 0.0f, 20.0f));
	KT1_CHECK(!p.Any(100.0f, 50.0f, 20.0f));
}

KT1_CASE("SHOT-AHEAD-WATCH", "nothing is noted outside the shots' turns, and each step starts empty") {
	PlacedNear p;
	p.Note(0.0f, 0.0f, 10.0f);
	KT1_CHECK(!p.Any(0.0f, 0.0f, 1.0f) && !p.Watching());
	p.Begin();
	p.Note(0.0f, 0.0f, 10.0f);
	p.End();
	KT1_CHECK(p.Any(0.0f, 0.0f, 1.0f));
	p.Begin();
	KT1_CHECK(!p.Any(0.0f, 0.0f, 1.0f) && p.Watching());
}

KT1_CASE("SHOT-AHEAD-MANY", "past the most changes every shot is tested; the same change twice counts once, a wider one is kept") {
	PlacedNear p;
	p.Begin();
	for (size_t i = 0; i < 10 * PlacedNear::MOST; ++i)
		p.Note(5.0f, 5.0f, 1.0f);
	KT1_CHECK(!p.Any(9000.0f, 9000.0f, 1.0f));
	p.Note(5.0f, 5.0f, 100.0f);
	KT1_CHECK(p.Any(80.0f, 5.0f, 1.0f));
	for (size_t i = 0; i < PlacedNear::MOST; ++i)
		p.Note(float(i), 0.0f, 1.0f);
	KT1_CHECK(p.Any(9000.0f, 9000.0f, 1.0f));
}

KT1_CASE("SHOT-AHEAD-NAN", "a place that is no number counts as near") {
	PlacedNear p;
	p.Begin();
	p.Note(std::numeric_limits<float>::quiet_NaN(), 0.0f, 1.0f);
	KT1_CHECK(p.Any(9000.0f, 9000.0f, 1.0f));
}

KT1_CASE("SHOT-AHEAD-LISTS", "what was listed near a shot holds until something leaves the field, and again the next step") {
	PlacedNear p;
	p.Shuffled();   // outside the turns: nobody holds a list
	p.Begin();
	KT1_CHECK(p.ListsHold());
	p.Note(0.0f, 0.0f, 10.0f);
	KT1_CHECK(p.ListsHold());   // a move is told apart by place
	p.Shuffled();
	KT1_CHECK(!p.ListsHold() && !p.Any(500.0f, 0.0f, 1.0f));
	p.End();
	p.Begin();
	KT1_CHECK(p.ListsHold());
}
