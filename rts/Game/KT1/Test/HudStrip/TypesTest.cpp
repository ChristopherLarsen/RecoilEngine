/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/HudSelect/CarriedMarks.h"
#include "Game/KT1/Core/HudStrip/Types.h"

#include <numeric>

using namespace KT1::Core::HudStrip;

KT1_CASE("HUD-STRIP-PAGES", "all twelve types fit, then one tile is reserved for the chooser") {
	for (size_t n: {0, 1, 6, 12, 13, 40}) {
		KT1_CHECK(Shown(n) == (n > 12 ? 11 : n));
		KT1_CHECK(Overflow(n) == (n > 12));
	}
	KT1_CHECK(Key(6, false, true) == Key(6, false, false));
	KT1_CHECK(Key(6, true, true) != Key(6, true, false));
	KT1_CHECK(Key(6, true, true) != Key(7, true, true));
}

KT1_CASE("HUD-STRIP-TEMPLATE", "Save moves to the chooser on row two without taking a type tile, overflow always opens it") {
	for (size_t n = 0; n <= 40; ++n) {
		KT1_CHECK(NeedsPicker(n, false) == (n > 12));
		KT1_CHECK(NeedsPicker(n, true) == (n > 6));
		if (n >= 7 && n <= 12) KT1_CHECK(Shown(n) == n && !Overflow(n));
	}
}

KT1_CASE("HUD-STRIP-RIDER", "a passenger must still occupy its own tile and be aboard the same carrier at click time") {
	using KT1::Core::HudSelect::Aboard;
	const Aboard pressed{7, 12};
	KT1_CHECK(SameRider(pressed, pressed, {11, 12}));
	KT1_CHECK(!SameRider(pressed, pressed, {11}));
	KT1_CHECK(!SameRider(pressed, Aboard{7, 11}, {11, 12}));
	KT1_CHECK(!SameRider(pressed, Aboard{8, 12}, {12}));
}

KT1_CASE("HUD-STRIP-MARKS", "members share health and shield totals with independent idle and fuel marks") {
	Health h;
	h.Add(20, 80, false, true);
	h.Add(110, 100, true, false);
	h.Shield(90, 100, false);
	h.Shield(70, 100, true);
	KT1_CHECK(h.health == 120 && h.most == 180 && h.shield == 70 && h.shieldMost == 200);
	KT1_CHECK(h.up && h.idle && h.fuel);
}

KT1_CASE("HUD-STRIP-PICKS", "choices track type identity across deaths, not the previous cell number") {
	Picks picks;
	const auto first = Key(1, false, false), last = Key(15, true, true);
	picks.Toggle(first);
	picks.Toggle(last);
	picks.Keep({last, Key(19, false, false)});
	KT1_CHECK(!picks.Has(first) && picks.Has(last));
	picks.Toggle(last);
	KT1_CHECK(picks.kinds.empty());
	picks.Toggle(last);
	picks.Keep({});
	KT1_CHECK(picks.kinds.empty());
}

KT1_CASE("HUD-STRIP-SELECTION", "close on an external selection, keep on death until the last unit goes") {
	const auto alive = [](int u) { return u != 7; };
	const std::vector<int> initial{3, 5, 7};
	KT1_CHECK(SameSelection(initial, {5, 3}, alive));
	KT1_CHECK(!SameSelection(initial, {3}, alive));
	KT1_CHECK(!SameSelection(initial, {3, 5, 9}, alive));
	KT1_CHECK(!SameSelection(initial, {3, 5, 7, 9}, alive));
	KT1_CHECK(!SameSelection(initial, {}, alive));
}

KT1_CASE("HUD-STRIP-ROSTER", "a 1500-unit chooser survives reordering and death, rejects replacement or a changed group") {
	std::vector<int> initial(1500);
	std::iota(initial.begin(), initial.end(), 1);
	const auto alive = [](int id) { return id != 17; };
	auto now = initial;
	std::reverse(now.begin(), now.end());
	KT1_CHECK(SameSelection(initial, now, alive));
	std::erase(now, 17);
	KT1_CHECK(SameSelection(initial, now, alive));
	now.back() = 2000;
	KT1_CHECK(!SameSelection(initial, now, alive));
	KT1_CHECK(!SameSelection(initial, {1, 2, 3}, alive));
}
