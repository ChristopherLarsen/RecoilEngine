/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Move/BoxContact.h, engine-free: ground units touch by their collision boxes and push straight apart (DS-000253).

#include "../KT1Test.h"

#include "Game/KT1/Core/Move/BoxContact.h"

using namespace KT1::Core::Move;

namespace {
// a box 5.6 wide, 4 high, 8.8 long; heading +z unless given
ContactBox Tank(float x, float z, float fx = 0.0f, float fz = 1.0f, float y = 0.0f) { return {x, y, z, fx, fz, 2.8f, 2.0f, 4.4f}; }
bool Touch(const ContactBox& a, const ContactBox& b) { return BoxOverlap(a, b) >= BOX_CONTACT_MIN_PEN; }
bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
}

KT1_CASE("MOVE-DS253-BOX-CONTACT", "two ground units touch by their boxes: free side by side at 7, touching nose to tail at 8.5") {
	// the 8-elmo footprint circles touch at 7.0 and not at 8.5: both are the other way round for the boxes
	KT1_CHECK(!Touch(Tank(0, 0), Tank(7.0f, 0)));
	KT1_CHECK(Touch(Tank(0, 0), Tank(4.0f, 0)));
	KT1_CHECK(Touch(Tank(0, 0), Tank(0, 8.5f)));
	KT1_CHECK(!Touch(Tank(0, 0), Tank(0, 9.0f)));
	// one turned across the other: 4.4 + 2.8 = 7.2 on both axes
	KT1_CHECK(Touch(Tank(0, 0), Tank(7.0f, 0, 1.0f, 0.0f)));
	KT1_CHECK(!Touch(Tank(0, 0), Tank(7.3f, 0, 1.0f, 0.0f)));
	// a diagonal neighbour whose corner is off the other's side is free, though the bounding boxes overlap
	const float d = std::sqrt(0.5f);
	KT1_CHECK(!Touch(Tank(0, 0), Tank(6.0f, 6.0f, d, -d)));
	// one above the other
	KT1_CHECK(!Touch(Tank(0, 0), Tank(1.0f, 0, 0.0f, 1.0f, 4.5f)));
}

KT1_CASE("MOVE-DS253-BOX-OVERLAP", "the overlap is the smallest over the axes, a gap is negative, and the pair sees the same value") {
	KT1_CHECK(Near(BoxOverlap(Tank(0, 0), Tank(4.0f, 0)), 1.6f));
	KT1_CHECK(Near(BoxOverlap(Tank(0, 0), Tank(7.0f, 0)), -1.4f));
	KT1_CHECK(Near(BoxOverlap(Tank(0, 0), Tank(0, 8.5f)), 0.3f));
	const ContactBox a = Tank(1.0f, 2.0f, 0.6f, 0.8f), b = Tank(4.0f, 5.0f, 0.8f, -0.6f);
	KT1_CHECK_EQ(BoxOverlap(a, b), BoxOverlap(b, a));
}

KT1_CASE("MOVE-DS253-FAR", "the cheap test never refuses a pair that touches") {
	for (int i = 0; i < 24; i++) {
		for (int j = -24; j <= 24; j++) {
			const float x = i * 0.5f, z = j * 0.5f;
			const ContactBox a = Tank(0, 0), b = Tank(x, z, 0.6f, 0.8f);
			if (BoxOverlap(a, b) > -4.0f)
				KT1_CHECK(!BoxesFar(x, z, a.hx, a.hz, b.hx, b.hz, 4.0f * 1.5f));
		}
	}
	KT1_CHECK(BoxesFar(20.0f, 0.0f, 2.8f, 4.4f, 2.8f, 4.4f, 0.0f));
}

KT1_CASE("MOVE-PUSH-WEIGHT", "PARITY MO3a: weight is max health x body volume, half for hover: a T1 tank does not shove a T3 assault bot") {
	const float bot = BodyWeight(60, 5.6f, 5.6f, 7.2f, false), tank = BodyWeight(300, 5.6f, 4, 8.8f, false);   // UEL0106, UEL0201
	const float assault = BodyWeight(2400, 9.6f, 9.6f, 9.6f, false);                                          // UEL0303
	KT1_CHECK(std::fabs(bot - 26.46f) < 0.01f && std::fabs(tank - 115.5f) < 0.01f && std::fabs(assault - 4147.2f) < 0.1f);
	KT1_CHECK(tank / (tank + assault) < 0.1f && bot / (bot + tank) > 0.1f);
	KT1_CHECK(Near(BodyWeight(300, 5.6f, 4, 8.8f, true) * 2.0f, tank));
}

KT1_CASE("MOVE-DS253-PUSH", "the push is split by mass and runs along the line between the centres, never sideways") {
	float x = 0.0f, z = 0.0f;
	PushDirection(3.0f, 4.0f, true, x, z);
	KT1_CHECK(Near(x, 0.6f) && Near(z, 0.8f));
	PushDirection(0.0f, 0.0f, true, x, z);
	KT1_CHECK(x == 1.0f && z == 0.0f);
	PushDirection(0.0f, 0.0f, false, x, z);
	KT1_CHECK(x == -1.0f && z == 0.0f);

	// equal masses, 8.8 long, standing: half of 4.4 over a tick of three frames
	KT1_CHECK(Near(BoxPushStep(1.0f, 8.8f, 0.0f, 0.8f, 10.0f, 10.0f, 3.0f), 4.4f / 3.0f * 0.5f));
	// a penetration above half the side counts whole; the owner's step is added, at most its top speed
	KT1_CHECK(Near(BoxPushStep(6.0f, 8.8f, 0.5f, 0.8f, 10.0f, 10.0f, 3.0f), (2.0f + 0.5f) * 0.5f));
	KT1_CHECK(Near(BoxPushStep(6.0f, 8.8f, 9.0f, 0.8f, 10.0f, 10.0f, 3.0f), (2.0f + 0.8f) * 0.5f));
	// three times the mass takes a quarter, the light one three quarters
	const float heavy = BoxPushStep(1.0f, 9.0f, 0.0f, 0.8f, 30.0f, 10.0f, 3.0f);
	const float light = BoxPushStep(1.0f, 9.0f, 0.0f, 0.8f, 10.0f, 30.0f, 3.0f);
	KT1_CHECK(Near(heavy, 1.5f * 0.25f) && Near(light, 1.5f * 0.75f));
	KT1_CHECK_EQ(BoxPushStep(0.0005f, 8.8f, 1.0f, 1.0f, 10.0f, 10.0f, 3.0f), 0.0f);
	KT1_CHECK_EQ(BoxPushStep(-1.0f, 8.8f, 1.0f, 1.0f, 10.0f, 10.0f, 3.0f), 0.0f);
}
