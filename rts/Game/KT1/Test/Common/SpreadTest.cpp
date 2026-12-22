/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core tests: the random share on an effect layer's growth (fx-gaps-1227).

#include "Game/KT1/Core/Common/Spread.h"
#include "Game/KT1/Test/KT1Test.h"

KT1_CASE("FX-GROWTH-SPREAD", "a spread adds a random share; without one no random number is drawn") {
	int draws = 0;
	const auto half = [&draws] { ++draws; return 0.5f; };
	KT1_CHECK_EQ(KT1::Core::WithSpread(3.0f, 0.0f, half), 3.0f);
	KT1_CHECK_EQ(draws, 0);
	KT1_CHECK_EQ(KT1::Core::WithSpread(3.0f, 2.0f, half), 4.0f);
	KT1_CHECK_EQ(KT1::Core::WithSpread(-1.0f, -2.0f, half), -2.0f);
	KT1_CHECK_EQ(draws, 2);
}
