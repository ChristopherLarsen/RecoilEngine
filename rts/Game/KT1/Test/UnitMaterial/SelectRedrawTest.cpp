/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UNITDRAW D06b, engine-free: the selected units the brightness redraw draws. Run:
// python -I tools/engine/core_tests.py --tree rc-<yours> --only UNITMAT-

#include "../KT1Test.h"

#include "Game/KT1/Core/UnitMaterial/SelectRedraw.h"

using namespace KT1::Core::UnitMaterial;

KT1_CASE("UNITMAT-SELECT-PLAYER", "a player's selected unit is redrawn when it is a model, in sight, in view and not masked") {
	const SelectRedrawReader player{0, false};
	for (int bits = 0; bits < 16; bits++) {
		SelectRedrawUnit u;
		u.asIcon = (bits & 1) != 0;
		u.inLos = (bits & 2) != 0;
		u.inView = (bits & 4) != 0;
		u.drawMask = (bits & 8) != 0 ? 1u : 0u;
		KT1_CHECK(Redraws(u, player) == (bits == 14));   // DESIGN: in sight, in view, mask set, no icon
	}
}

KT1_CASE("UNITMAT-SELECT-READER", "a reader with no ally team needs full read and no sight; any set mask bit counts") {
	SelectRedrawUnit u;
	u.inView = true;
	u.drawMask = 128u;
	KT1_CHECK(Redraws(u, SelectRedrawReader{-1, true}));
	KT1_CHECK(!Redraws(u, SelectRedrawReader{-1, false}));
	KT1_CHECK(!Redraws(u, SelectRedrawReader{0, true}));   // an ally team reads by sight, full read or not
	u.inLos = true;
	KT1_CHECK(Redraws(u, SelectRedrawReader{3, false}));
}
