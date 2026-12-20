/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Targeting: a slaved weapon picks a target outside its arc, as the original's CAiAttackerImpl.

#include "Game/KT1/Core/Targeting/SlavedAcquire.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Targeting;
}

KT1_CASE("TGT-SLAVED-ACQUIRE", "a slaved weapon on a mobile unit keeps a target outside its arc; others do not") {
	KT1_CHECK(AcceptsArc(false, true, true));     // in arc: any weapon
	KT1_CHECK(AcceptsArc(true, true, false));     // slaved, mobile: the body turns to it
	KT1_CHECK(!AcceptsArc(false, true, false));   // not slaved: outside its arc
	KT1_CHECK(!AcceptsArc(true, false, false));   // a structure cannot turn
}
