/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 highlight shoulder: bright paint in the sun keeps its colour instead of clipping to white.

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Draw/WorldLooks/HighlightShoulder.h"

namespace HS = KT1::HighlightShoulder;

KT1_CASE("HSHOULDER-LOW", "lit colour up to the knee is unchanged") {
	for (float p : {0.0f, 0.1f, 0.35f, 0.59f, 0.6f}) KT1_CHECK_EQ(HS::Peak(p), p);
}

KT1_CASE("HSHOULDER-TOP", "it rises all the way to white, is never brighter than the lit colour and never passes 1") {
	float last = HS::Peak(HS::KNEE);
	for (int i = 1; i <= 220; i++) {
		const float p = HS::KNEE + 0.01f * i, out = HS::Peak(p);
		KT1_CHECK(out > last);
		KT1_CHECK(out <= p);
		KT1_CHECK(out <= 1.0001f);
		last = out;
	}
	KT1_CHECK(std::fabs(HS::Peak(HS::WHITE) - 1.0f) <= 0.0001f);
	KT1_CHECK(std::fabs(HS::Peak(9.0f) - 1.0f) <= 0.0001f);
}

KT1_CASE("HSHOULDER-SAND", "sand paint on a flat roof stays sand: red below white, blue well below red") {
	const float red = 0.85f * 1.73f, blue = 0.62f * 1.68f;   // paint times the light of a flat roof on Satan's Crossing
	KT1_CHECK(red > 1.0f);                                    // clipped before
	KT1_CHECK(HS::Peak(red) < 0.95f);
	KT1_CHECK(blue * HS::Peak(red) / red < 0.70f);
}
