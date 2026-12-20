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

KT1_CASE("DEATH-MOTION-STRETCH", "a unit with no death clip plays its built-in fall or sink over the whole hold, never frozen") {
	KT1_CHECK_EQ(MotionSeconds(0.2f, LandSeconds(0.2f, 3.5f)), 3.5f);   // land: the 0.2 s fall stretches to death_anim_s
	KT1_CHECK_EQ(MotionSeconds(0.2f, LandSeconds(0.2f, 0.0f)), 0.2f);   // no death_anim_s: as before
	KT1_CHECK_EQ(MotionSeconds(16.0f, SeaSeconds(16.0f, 30.0f, true)), 30.0f);   // a ship sinks over its 30 s, no wait
	KT1_CHECK_EQ(MotionSeconds(2.0f, 1.0f), 2.0f);   // a hold shorter than the delay never shortens the motion
}

KT1_CASE("DEATH-MOTION-STRUCTURE", "a scriptless structure with a death animation length stays until its wreck") {
	KT1_CHECK(HoldsStructure(false, true, 3.0f));
	KT1_CHECK(!HoldsStructure(false, true, 0.0f));   // no length: removed at once, as before
	KT1_CHECK(!HoldsStructure(true, true, 3.0f));    // an animated script has its own death
	KT1_CHECK(!HoldsStructure(false, false, 3.0f));  // a mobile unit
	// its wreck is due when the motion ends: the book's land time and the motion agree
	KT1_CHECK_EQ(MotionSeconds(0.2f, 4.0f), LandSeconds(0.2f, 4.0f));
}
