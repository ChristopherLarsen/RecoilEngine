/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Builders WorkTarget: a player's repair, capture or reclaim of a unit that drives away (OR9b).

#include "Game/KT1/Core/Builders/WorkTarget.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::Builders;

KT1_CASE("BLDR-WORK-REPAIR-DRIVES", "a repair of a driving unit ends at the order and on arrival, not during the walk") {
	WorkTargetFacts f;
	f.first = true;
	KT1_CHECK(NextWorkStep(WorkOn::Repair, f) == WorkStep::Go);        // it stands
	f.refused = true;
	KT1_CHECK(NextWorkStep(WorkOn::Repair, f) == WorkStep::End);       // it drives at the order
	f.first = false;
	f.walking = f.shifted = true;
	KT1_CHECK(NextWorkStep(WorkOn::Repair, f) == WorkStep::Keep);      // on the way: to where it stood
	f.walking = false;
	KT1_CHECK(NextWorkStep(WorkOn::Repair, f) == WorkStep::End);       // there, and it drives
	f.refused = false;
	KT1_CHECK(NextWorkStep(WorkOn::Repair, f) == WorkStep::Go);        // there, and it stands elsewhere
}

KT1_CASE("BLDR-WORK-CAPTURE-DRIVES", "a capture walks once and ends past 10 map units") {
	WorkTargetFacts f;
	f.first = true;
	f.gap = 40;
	KT1_CHECK(NextWorkStep(WorkOn::Capture, f) == WorkStep::Go);       // far at the order: the walk
	f.first = false;
	f.walking = f.shifted = true;
	KT1_CHECK(NextWorkStep(WorkOn::Capture, f) == WorkStep::Keep);
	f.walking = false;
	KT1_CHECK(NextWorkStep(WorkOn::Capture, f) == WorkStep::End);
	f.gap = 10;
	KT1_CHECK(NextWorkStep(WorkOn::Capture, f) == WorkStep::Go);       // at the limit it still goes on
	f.shifted = false;
	f.gap = 40;
	KT1_CHECK(NextWorkStep(WorkOn::Capture, f) == WorkStep::Go);       // pushed off its walk, the target still there
	f.working = f.inReach = true;
	f.gap = 1;
	KT1_CHECK(NextWorkStep(WorkOn::Capture, f) == WorkStep::Go);
	f.inReach = false;
	f.shifted = true;
	f.gap = 10;
	KT1_CHECK(NextWorkStep(WorkOn::Capture, f) == WorkStep::Keep);     // it does not walk after it
	f.gap = 10.5f;
	KT1_CHECK(NextWorkStep(WorkOn::Capture, f) == WorkStep::End);
}

KT1_CASE("BLDR-WORK-RECLAIM-DRIVES", "a reclaim of a unit ends once the unit is past the build reach") {
	WorkTargetFacts f;
	f.first = true;
	KT1_CHECK(NextWorkStep(WorkOn::Reclaim, f) == WorkStep::Go);
	f.first = false;
	f.shifted = f.inReach = true;
	KT1_CHECK(NextWorkStep(WorkOn::Reclaim, f) == WorkStep::Go);       // it drives within reach
	f.inReach = false;
	KT1_CHECK(NextWorkStep(WorkOn::Reclaim, f) == WorkStep::End);
	f.walking = true;
	KT1_CHECK(NextWorkStep(WorkOn::Reclaim, f) == WorkStep::Keep);
}

// PARITY:faf-re CUnitRepairTask.cpp:514-541: the dot of the nose and the way to the target over 0.95 (18.2 degrees)
KT1_CASE("BLDR-STATION-REACH", "a builder that cannot move ends an order on something past its reach; one that can walks there, and sites are checked when given") {
	KT1_CHECK(EndsOutOfReach(false, false, true, true));
	KT1_CHECK(!EndsOutOfReach(false, false, true, false));   // in its circle: it works
	KT1_CHECK(!EndsOutOfReach(true, false, true, true));
	KT1_CHECK(!EndsOutOfReach(false, true, true, true));
	KT1_CHECK(!EndsOutOfReach(false, false, false, true));   // no work order
}

KT1_CASE("BLDR-FACE-REPAIR", "a unit that must face its repair starts it within 18 degrees of its nose, not at 19") {
	KT1_CHECK(Faces(0, 1, 0, 40));
	KT1_CHECK(Faces(0, 1, 12.36f, 38.04f));      // 18 degrees
	KT1_CHECK(Faces(0, 1, -12.36f, 38.04f));
	KT1_CHECK(!Faces(0, 1, 13.02f, 37.82f));     // 19 degrees
	KT1_CHECK(!Faces(0, 1, 40, 0));
	KT1_CHECK(!Faces(0, 1, 0, -40));             // straight behind
	KT1_CHECK(Faces(0, 0.5f, 0, 40));            // on a slope the nose is short seen from above
	KT1_CHECK(Faces(0, 1, 0, 0));                // on the spot itself: nothing to turn to
}
