/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 WorldView: the cartographic view's toggle and its switch at the largest zoom (19-046).

#include "Game/KT1/Core/WorldView/CartoState.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::WorldView;

KT1_CASE("CARTO-TOGGLE", "the player's toggle wants the far view at any zoom, until toggled off") {
	constexpr float dMax = 1000.0f;
	CartoState s;
	KT1_CHECK(s.config.enter == 0.99f);
	KT1_CHECK(s.config.leave == 0.97f);
	KT1_CHECK(!s.on);
	s.UpdateAtMax(0.5f * dMax, dMax);
	KT1_CHECK(!s.Want(false));
	s.Toggle();
	KT1_CHECK(s.on);
	KT1_CHECK(s.Want(false));
	s.Toggle();
	KT1_CHECK(!s.on);
	KT1_CHECK(!s.Want(false));
}

KT1_CASE("CARTO-ATMAX", "the at-max switch enters at 99 percent, holds to 97 percent, and the player state wins below it") {
	constexpr float dMax = 1000.0f;
	CartoState s;
	s.UpdateAtMax(0.99f * dMax, dMax);
	KT1_CHECK(s.atMax);
	KT1_CHECK(s.Want(false));
	s.UpdateAtMax(0.98f * dMax, dMax);   // inside the band: holds
	KT1_CHECK(s.atMax);
	KT1_CHECK(s.Want(false));
	s.UpdateAtMax(0.96f * dMax, dMax);   // below the leave share: off
	KT1_CHECK(!s.atMax);
	KT1_CHECK(!s.Want(false));
	s.Toggle();                          // the player's state still wants it at half the far limit
	s.UpdateAtMax(0.5f * dMax, dMax);
	KT1_CHECK(!s.atMax);
	KT1_CHECK(s.Want(false));
}

KT1_CASE("CARTO-CONTROLLER", "a camera without a zoom range drops the automatic view but respects the manual choice") {
	CartoState s;
	KT1_CHECK(s.UpdateAtMax(1000, 1000));
	KT1_CHECK(!s.UpdateAtMax(-1, 0) && !s.Want());
	s.Toggle();
	KT1_CHECK(!s.UpdateAtMax(-1, 0) && s.Want());
}

KT1_CASE("CARTO-FORCE", "forced wants the far view with everything else off; unforced below the band does not") {
	constexpr float dMax = 1000.0f;
	CartoState s;
	KT1_CHECK(s.Want(true));
	s.UpdateAtMax(0.5f * dMax, dMax);
	KT1_CHECK(!s.atMax);
	KT1_CHECK(!s.Want(false));
	KT1_CHECK(s.Want(true));
}
