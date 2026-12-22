/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// death-wreck-timing: when the wreck of a dying unit appears

#include "Game/KT1/Core/Wrecks/DeathTiming.h"
#include "Game/KT1/Test/KT1Test.h"

#include <cmath>

using namespace KT1::Core::Wrecks::Timing;

KT1_CASE("WRECK-TIME-ANIM", "on land the wreck waits for a death animation longer than the delay; 0 means none") {
	KT1_CHECK_EQ(LandSeconds(0.2f, 0.0f), 0.2f);
	KT1_CHECK_EQ(LandSeconds(0.2f, 3.5f), 3.5f);
	KT1_CHECK_EQ(LandSeconds(1.0f, 0.5f), 1.0f);
}

KT1_CASE("WRECK-TIME-SINK", "a sinking unit waits 4 ticks per unit of scale (2 to 7), then falls from rest to the sea floor") {
	// PARITY: Sinker_script.lua Start (WaitTicks) and StartSinking, Sinker_proj.bp SinkSpeed 0.05
	const auto near = [](float a, float b) { return std::abs(a - b) < 0.001f; };
	KT1_CHECK_EQ(SinkScale(4, 4), 2.0f);        // an original 2x2 blueprint
	KT1_CHECK(near(SinkSeconds(SinkScale(2, 2), 0, 0, 0.5f), 0.8f));     // small: clamps up to 2; already on the floor
	KT1_CHECK(near(SinkSeconds(SinkScale(10, 6), 0, 0, 0.5f), 1.6f));    // scale 4
	KT1_CHECK(near(SinkSeconds(SinkScale(40, 20), 0, 0, 0.5f), 2.8f));   // large: clamps down to 7
	KT1_CHECK(near(SinkSeconds(4, 10, 0, 0.5f), 21.6f));    // 10 map units deep: 20 s of fall
	KT1_CHECK(near(SinkSeconds(4, 2.5f, 0, 0.5f), 11.6f));  // a quarter of the depth: half the fall
}

KT1_CASE("WRECK-TIME-SINK-RANDOM", "the two draws: up to 0.5 s before it starts, and the pull 0.03 to 0.07") {
	const auto near = [](float a, float b) { return std::abs(a - b) < 0.001f; };
	KT1_CHECK(near(SinkSeconds(4, 0, 1, 0.5f), 2.1f));
	KT1_CHECK(near(SinkSeconds(4, 10, 0, 0), 1.6f + 25.8199f));   // the weakest pull
	KT1_CHECK(near(SinkSeconds(4, 10, 0, 1), 1.6f + 16.9031f));   // the strongest
}

KT1_CASE("WRECK-TIME-DEPTH", "the depth counts from the hull, at most from the surface") {
	KT1_CHECK_EQ(SinkDepth(0, -80), 10.0f);
	KT1_CHECK_EQ(SinkDepth(6, -80), 10.0f);     // a waterline above the surface adds nothing
	KT1_CHECK_EQ(SinkDepth(-16, -80), 8.0f);    // a dived submarine has less to go
	KT1_CHECK_EQ(SinkDepth(0, 5), 0.0f);
}

KT1_CASE("WRECK-TIME-NAVAL", "a naval unit is known by its code") {
	KT1_CHECK(Naval("T2-NAV-DEST-X") && Naval("T4-NAV-MEGA-A"));
	KT1_CHECK(!Naval("T1-HOVER-TANK-A") && !Naval("T1-LAND-TANK-A") && !Naval(""));
	KT1_CHECK_EQ(LandAnimSeconds(21.7f, true), 0.0f);
	KT1_CHECK_EQ(LandAnimSeconds(3.5f, false), 3.5f);
	KT1_CHECK(!Naval("T1-FAC-NAV-Z") && !Naval("T3-SFAC-NAV-Z"));   // a shipyard is a structure
	KT1_CHECK_EQ(LandAnimSeconds(21.7f, true, 3.0f), 3.0f);          // a naval unit's own land clip
	KT1_CHECK_EQ(LandAnimSeconds(3.5f, false, 0.0f, true), 0.0f);    // killed in flight
}

KT1_CASE("WRECK-TIME-SEA", "a ship with a death animation leaves its wreck when it ends; others at the sea floor") {
	KT1_CHECK_EQ(SeaSeconds(16.0f, 0.0f, true), 16.0f);
	KT1_CHECK_EQ(SeaSeconds(16.0f, 9.0f, true), 9.0f);
	KT1_CHECK_EQ(SeaSeconds(16.0f, 9.0f, false), 16.0f);   // a non-naval unit over water sinks without its animation
}

KT1_CASE("WRECK-TIME-FLOOR", "a ship's death animation ends when its hull touches the sea floor; in deep water at its own end") {
	// PARITY: Unit.lua SeabedWatcher, with the path of UES0103 (T1-NAV-FRIG-A): touches at 11.9, 13.8 and 17 s, 23.333 s long
	const auto near = [](float a, float b) { return std::abs(a - b) < 0.5f; };
	const FloorTouch frigate{9.8f, 0.75f};
	KT1_CHECK(near(ClipSeconds(23.333f, frigate, 2.5f), 11.9f));
	KT1_CHECK(near(ClipSeconds(23.333f, frigate, 5), 13.8f));
	KT1_CHECK(near(ClipSeconds(23.333f, frigate, 10), 17.0f));
	KT1_CHECK_EQ(ClipSeconds(23.333f, frigate, 40), 23.333f);         // the clip ends first
	KT1_CHECK_EQ(ClipSeconds(23.333f, FloorTouch{}, 2.5f), 23.333f);   // no path known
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

KT1_CASE("WRK-DEATH-FLOATS", "a hover and a floating-amphibious unit sink over water as a ship does; a walker, a tracked unit and an aircraft do not") {
	KT1_CHECK(Floats("hover") && Floats("floating amphibious"));
	for (const char* mode : {"land", "amphibious", "surface ship", "submarine", "aircraft", ""}) KT1_CHECK(!Floats(mode));
}
