/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 teleport pad cases (the owner 2027-01-02).

#include <cmath>

#include "Game/KT1/Core/Abilities/TeleportPad.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Abilities;
const Pad PAD{11.6f, 0.25f, 2.0f, {}};
const auto ANY = [](int32_t, float, float) { return true; };

KT1_CASE("TELE-PAD-DISC", "the centre decides, edge included; the bottom may stand up to the clearance over the top") {
	KT1_CHECK(OnDisc(PAD, 0, 0, 0.25f));
	KT1_CHECK(OnDisc(PAD, 11.5f, 0, 0.25f));
	KT1_CHECK(!OnDisc(PAD, 11.7f, 0, 0.25f));
	KT1_CHECK(!OnDisc(PAD, 9, 9, 0.25f));       // inside the square round it, outside the circle
	KT1_CHECK(OnDisc(PAD, 0, 0, 2.25f));
	KT1_CHECK(!OnDisc(PAD, 0, 0, 2.3f));        // an aircraft over it
	KT1_CHECK(OnDisc(PAD, 0, 0, -0.5f));
}

KT1_CASE("TELE-PAD-LIGHTS", "five lights at 5, 30, 50, 70 and 95 percent") {
	KT1_CHECK_EQ(LightsOn(0), 0);
	KT1_CHECK_EQ(LightsOn(0.049f), 0);
	KT1_CHECK_EQ(LightsOn(0.05f), 1);
	KT1_CHECK_EQ(LightsOn(0.30f), 2);
	KT1_CHECK_EQ(LightsOn(0.69f), 3);
	KT1_CHECK_EQ(LightsOn(0.70f), 4);
	KT1_CHECK_EQ(LightsOn(0.94f), 4);
	KT1_CHECK_EQ(LightsOn(1), 5);
}

KT1_CASE("TELE-PAD-FORMATION", "on open ground a group keeps its formation, also where it stood closer than its footprints") {
	const auto l = PadLandings({{7, -5, 0, 4}, {3, 5, 0, 4}, {9, 0, 3, 4}}, 1000, 2000, ANY);
	KT1_CHECK_EQ(l.size(), size_t(3));
	KT1_CHECK_EQ(l[0].id, 9);                   // the nearest to the centre first
	KT1_CHECK_EQ(l[1].id, 3);                   // then the lower id
	KT1_CHECK_EQ(l[1].x, 1005.0f);
	KT1_CHECK_EQ(l[2].x, 995.0f);
	KT1_CHECK_EQ(l[0].z, 2003.0f);
}

KT1_CASE("TELE-PAD-SHUFFLE", "where some can not stand they move aside, and none ends on another") {
	const auto free = [](int32_t, float x, float) { return x >= 100; };
	const auto l = PadLandings({{1, -8, 0, 4}, {2, 0, 0, 4}, {3, 8, 0, 4}}, 100, 100, free);
	KT1_CHECK_EQ(l.size(), size_t(3));
	for (size_t a = 0; a < l.size(); ++a) {
		KT1_CHECK(l[a].x >= 100);
		for (size_t b = a + 1; b < l.size(); ++b) KT1_CHECK(std::hypot(l[a].x - l[b].x, l[a].z - l[b].z) >= 7.99f);
	}
}

KT1_CASE("TELE-PAD-NOWHERE", "one without a place to stand stays, the others go") {
	const auto l = PadLandings({{1, 0, 0, 4}, {2, 8, 0, 4}}, 100, 100, [](int32_t id, float, float) { return id == 2; });
	KT1_CHECK_EQ(l.size(), size_t(1));
	KT1_CHECK_EQ(l[0].id, 2);
}
}
