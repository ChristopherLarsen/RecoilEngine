/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// death-wreck-timing: when the wreck of a dying unit appears

#include "Game/KT1/Core/Wrecks/DeathTiming.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Wrecks::Timing;

KT1_CASE("WRECK-TIME-ANIM", "on land the wreck waits for a death animation longer than the delay; 0 means none") {
	KT1_CHECK_EQ(LandSeconds(0.2f, 0.0f), 0.2f);
	KT1_CHECK_EQ(LandSeconds(0.2f, 3.5f), 3.5f);
	KT1_CHECK_EQ(LandSeconds(1.0f, 0.5f), 1.0f);
}

KT1_CASE("WRECK-TIME-SINK", "a sinking unit reaches the sea floor in 4 s per unit of scale, scale clamped to 2-7") {
	KT1_CHECK_EQ(SinkScale(4, 4), 2.0f);        // an original 2x2 blueprint
	KT1_CHECK_EQ(SinkSeconds(SinkScale(2, 2)), 8.0f);    // small: clamps up to 2
	KT1_CHECK_EQ(SinkSeconds(SinkScale(10, 6)), 16.0f);  // scale 4
	KT1_CHECK_EQ(SinkSeconds(SinkScale(40, 20)), 28.0f); // large: clamps down to 7
}

KT1_CASE("WRECK-TIME-SEA", "a ship with a death animation leaves its wreck when it ends; others at the sea floor") {
	KT1_CHECK_EQ(SeaSeconds(16.0f, 0.0f, true), 16.0f);
	KT1_CHECK_EQ(SeaSeconds(16.0f, 9.0f, true), 9.0f);
	KT1_CHECK_EQ(SeaSeconds(16.0f, 9.0f, false), 16.0f);   // a non-naval unit over water sinks without its animation
}
