/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The light round a unit's picture. Run: python -I tools/engine/core_tests.py --tree rc-<yours> --only HUDKIT-PICTURE

#include "../KT1Test.h"

#include "Game/KT1/Core/HudKit/UnitPicture.h"

using namespace KT1::Core::HudKit::UnitPicture;

KT1_CASE("HUDKIT-PICTURE", "owner 2026-12-26: a faint white light round the unit's silhouette, no box; a bright unit itself is unchanged") {
	constexpr int SIDE = 256;
	std::vector<uint8_t> in(SIDE * SIDE * 4, 0);
	for (int y = 100; y < 156; ++y) for (int x = 100; x < 156; ++x) {   // a square "unit", (200, 160, 120)
		uint8_t* p = &in[(y * SIDE + x) * 4];
		p[0] = 200; p[1] = 160; p[2] = 120; p[3] = 255;
	}
	const auto out = WithGlow(in.data(), SIDE, SIDE);
	KT1_CHECK(out.width == 72 && out.height == 72);   // the unit's 56 px and 8 px for its light on each side
	const auto at = [&](int x, int y) { return &out.rgba[((y - 92) * out.width + x - 92) * 4]; };
	KT1_CHECK(at(128, 128)[0] == 200 && at(128, 128)[1] == 160 && at(128, 128)[2] == 120 && at(128, 128)[3] == 255);
	const auto* near = at(98, 128);                     // 2 px outside: white, multiplied by its opacity, under half solid
	KT1_CHECK(near[3] > 40 && near[3] < 120 && near[0] == near[3] && near[1] == near[3] && near[2] == near[3]);
	KT1_CHECK(at(94, 128)[3] < near[3] && at(92, 92)[3] < 12);   // fades out, no box
	KT1_CHECK(Is("../../unitpics/t1_pgen_a.png") && !Is("LuaUI/skin/img/hudicons.png"));
	KT1_CHECK(WithGlow(nullptr, 0, 0).rgba.empty());
}

KT1_CASE("HUDKIT-PICTURE-LEVEL", "owner 2026-12-31 (playtest 1290, 38): dark pictures are brightened by their own brightness, bright ones stay, none burns out") {
	constexpr int SIDE = 64;
	const auto unit = [](int r, int g, int b, int spot) {          // a unit of one colour with a lighter fiftieth
		std::vector<uint8_t> in(SIDE * SIDE * 4, 0);
		for (int y = 12; y < 52; ++y) for (int x = 12; x < 52; ++x) {
			uint8_t* p = &in[(y * SIDE + x) * 4];
			const bool light = y == 12 && x < 44;
			p[0] = light ? spot : r; p[1] = light ? spot : g; p[2] = light ? spot : b; p[3] = 255;
		}
		return in;
	};
	const auto shown = [](const std::vector<uint8_t>& in) {        // the middle and the lighter part
		const auto out = WithGlow(in.data(), SIDE, SIDE);
		const auto at = [&](int x, int y) { return &out.rgba[(y * out.width + x) * 4]; };
		const auto* m = at(out.width / 2, out.height / 2);
		return std::array<float, 2>{Luminance(m[0], m[1], m[2]), static_cast<float>(at(10, 2)[0])};
	};
	KT1_CHECK(Measure(unit(150, 150, 150, 230).data(), SIDE, SIDE).None());
	const auto dark = shown(unit(70, 65, 60, 180)), black = shown(unit(25, 25, 25, 250)), bright = shown(unit(180, 180, 180, 240));
	KT1_CHECK(dark[0] > 100 && dark[0] < 125);                      // brought to the common brightness
	KT1_CHECK(black[0] > 60 && black[0] < dark[0]);                 // lifted, and still the darker of the two
	KT1_CHECK(dark[1] < 246 && black[1] < 256 && bright[0] == 180 && bright[1] == 240);
	float last = 0.0f;
	for (int v = 2; v < 250; v += 8) {                              // a brighter picture never comes out darker than a darker one
		const float now = shown(unit(v, v, v, v))[0];
		KT1_CHECK(now >= last - 1.5f);
		last = now;
	}
	const std::vector<uint8_t> empty(SIDE * SIDE * 4, 0);
	KT1_CHECK(WithGlow(empty.data(), SIDE, SIDE).width == SIDE);
}
