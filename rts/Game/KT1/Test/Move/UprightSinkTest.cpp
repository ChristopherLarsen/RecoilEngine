/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move/UprightSink.h, engine-free (recheck 03-076/078).

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Core/Move/UprightSink.h"

using namespace KT1::Core::Move;

namespace {
	bool Near(float a, float b) { return std::fabs(a - b) <= 0.001f; }
	constexpr float SHARE = 0.24f;   // PARITY: the engine default for supcom_upright_sink (near the original's quarter)
}

KT1_CASE("UPRIGHT-SINK-DROP", "an upright or sink-lower unit drops by the share of the corner spread; flat ground drops nothing") {
	KT1_CHECK(Near(UprightSinkDrop(false, true, false, SHARE, 10.0f, 14.0f), 0.96f));
	KT1_CHECK(Near(UprightSinkDrop(false, false, true, SHARE, 10.0f, 14.0f), 0.96f));
	KT1_CHECK(Near(UprightSinkDrop(false, true, false, SHARE, 10.0f, 10.0f), 0.0f));
}

KT1_CASE("UPRIGHT-SINK-SKIP", "a tilting unit and a hover unit never sink") {
	KT1_CHECK(Near(UprightSinkDrop(false, false, false, SHARE, 10.0f, 14.0f), 0.0f));
	KT1_CHECK(Near(UprightSinkDrop(true, true, true, SHARE, 10.0f, 14.0f), 0.0f));
}
