/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The light round a unit's picture. Run: python -I tools/engine/core_tests.py --tree rc-<yours> --only HUDKIT-PICTURE

#include "../KT1Test.h"

#include "Game/KT1/Core/HudKit/UnitPicture.h"

using namespace KT1::Core::HudKit::UnitPicture;

KT1_CASE("HUDKIT-PICTURE", "owner 2026-12-26: a faint white light round the unit's silhouette, no box; the unit itself is unchanged") {
	constexpr int SIDE = 256;
	std::vector<uint8_t> in(SIDE * SIDE * 4, 0);
	for (int y = 100; y < 156; ++y) for (int x = 100; x < 156; ++x) {   // a square "unit", (100, 60, 20)
		uint8_t* p = &in[(y * SIDE + x) * 4];
		p[0] = 100; p[1] = 60; p[2] = 20; p[3] = 255;
	}
	const auto out = WithGlow(in.data(), SIDE, SIDE);
	KT1_CHECK(out.width == 232 && out.height == 232);   // 12 px of the empty border cut on each side
	const auto at = [&](int x, int y) { return &out.rgba[((y - 12) * out.width + x - 12) * 4]; };
	KT1_CHECK(at(128, 128)[0] == 100 && at(128, 128)[1] == 60 && at(128, 128)[2] == 20 && at(128, 128)[3] == 255);
	const auto* near = at(98, 128);                     // 2 px outside: white, multiplied by its opacity, under half solid
	KT1_CHECK(near[3] > 40 && near[3] < 120 && near[0] == near[3] && near[1] == near[3] && near[2] == near[3]);
	KT1_CHECK(at(94, 128)[3] < near[3] && at(80, 128)[3] == 0 && at(12, 12)[3] == 0);   // fades out, no box
	KT1_CHECK(Is("../../unitpics/t1_pgen_a.png") && !Is("LuaUI/skin/img/hudicons.png"));
	KT1_CHECK(WithGlow(nullptr, 0, 0).rgba.empty());
}
