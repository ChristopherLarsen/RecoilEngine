/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// DRAWHOST-SUN-*: how a ground layer's relief catches the sun, kept in the alpha of its colour.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "Game/KT1/Core/DrawHost/SunRelief.h"
#include "Game/KT1/Test/KT1Test.h"

namespace SR = KT1::Core::DrawHost::SunRelief;

KT1_CASE("DRAWHOST-SUN-BAKE", "the alpha gives the same light as the normal, also between texels, and the colour is untouched") {
	const float sun[3] = {0.4f, 0.8f, 0.4472136f};
	std::vector<uint8_t> normal, colour;
	for (int i = 0; i < 256; ++i) {
		const uint8_t n[4] = {static_cast<uint8_t>(90 + i * 7 % 70), static_cast<uint8_t>(100 + i * 13 % 60), static_cast<uint8_t>(200 + i % 55), 255};
		normal.insert(normal.end(), n, n + 4);
		for (int c = 0; c < 4; ++c) colour.push_back(static_cast<uint8_t>(i + c));
	}
	const auto r = SR::Bake(colour.data(), normal.data(), 256, sun);
	const auto Back = [&](int i) { return r.low + colour[4 * i + 3] / 255.0f * r.span; };
	float worst = 0.0f, between = 0.0f;
	bool kept = true;
	for (int i = 0; i < 256; ++i) {
		worst = std::max(worst, std::abs(Back(i) - SR::Dot(&normal[4 * i], sun)));
		for (int c = 0; c < 3; ++c) kept = kept && colour[4 * i + c] == static_cast<uint8_t>(i + c);
		if (i == 0) continue;
		float mid = 0.0f;   // of the normals read halfway between two texels
		const float axis[3] = {sun[0], sun[2], sun[1]};
		for (int c = 0; c < 3; ++c) mid += ((normal[4 * i + c] + normal[4 * i - 4 + c]) / 2.0f / 255.0f * 2.0f - 1.0f) * axis[c];
		between = std::max(between, std::abs((Back(i) + Back(i - 1)) / 2.0f - mid));
	}
	KT1_CHECK(kept);
	KT1_CHECK(worst <= r.span / 510.0f + 1e-5f);
	KT1_CHECK(between <= r.span / 510.0f + 1e-5f);
	KT1_CHECK(r.span < 1.0f);   // finer than over -1 to 1
}

KT1_CASE("DRAWHOST-SUN-FLAT", "a layer without relief gives one value; no texels give no change") {
	const float sun[3] = {0.0f, 1.0f, 0.0f};
	std::vector<uint8_t> normal(16, 255), colour(16, 7);
	const auto r = SR::Bake(colour.data(), normal.data(), 4, sun);
	KT1_CHECK(std::abs(r.low + colour[3] / 255.0f * r.span - 1.0f) < 1e-4f);
	KT1_CHECK_EQ(int(colour[0]), 7);
	KT1_CHECK(SR::Bake(nullptr, nullptr, 0, sun).span > 0.0f);
}
