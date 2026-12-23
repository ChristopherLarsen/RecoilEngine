/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 aim point cases (port 06-072): the target_pieces list, the water filter and the synced pick.

#include "Game/KT1/Core/Projectiles/AimBones.h"
#include "Game/KT1/Test/KT1Test.h"

#include <array>

namespace {
using namespace KT1::Core::Projectiles;
} // namespace

KT1_CASE("AIM-BONES-SPLIT", "06-072: target_pieces splits on commas, trims spaces, drops empty names") {
	const auto v = SplitAimPieces(" turret, hull ,,  sail");
	KT1_CHECK_EQ(v.size(), size_t(3));
	KT1_CHECK(v[0] == "turret" && v[1] == "hull" && v[2] == "sail");
	KT1_CHECK(SplitAimPieces("").empty());
	KT1_CHECK(SplitAimPieces(" , ").empty());
}

KT1_CASE("AIM-BONES-WATER", "06-072: a water weapon picks only below-water pieces, others only above") {
	const std::array<float, 4> ys{ 12.0f, -3.0f, 0.0f, -8.0f };
	for (uint32_t r = 0; r < 16; ++r) {
		const int a = PickAimPiece(ys, false, r);
		KT1_CHECK(a == 0 || a == 2);
		const int b = PickAimPiece(ys, true, r);
		KT1_CHECK(b == 1 || b == 3);
	}
}

KT1_CASE("AIM-BONES-PICK", "06-072: the draw spreads over every suiting piece; none suits gives the stock aim point") {
	const std::array<float, 3> ys{ 5.0f, 6.0f, 7.0f };
	KT1_CHECK_EQ(PickAimPiece(ys, false, 0u), 0);
	KT1_CHECK_EQ(PickAimPiece(ys, false, 1u), 1);
	KT1_CHECK_EQ(PickAimPiece(ys, false, 5u), 2);
	KT1_CHECK_EQ(PickAimPiece(ys, true, 7u), -1);
	KT1_CHECK_EQ(PickAimPiece(std::span<const float>{}, false, 3u), -1);
}

KT1_CASE("AIM-BONES-POINT", "V18: \"@x;y;z\" is a point by shares of the model's extent; anything else is a piece name") {
	float f[3];
	KT1_CHECK(ParseAimPoint("@0;0.85;-1", f));
	KT1_CHECK(f[0] == 0.0f && f[1] == 0.85f && f[2] == -1.0f);
	for (const char* bad : {"turret1", "", "@", "@1;2", "@0;0;0;0", "@0;x;0", "@0;1.5;0", "@0;0.5;0 ", "@nan;0;0"})
		KT1_CHECK(!ParseAimPoint(bad, f));
	const auto v = SplitAimPieces("turret1, @0;0.5;0, @-0.5;0.5;0");
	KT1_CHECK_EQ(v.size(), size_t(3));
	KT1_CHECK(v[1] == "@0;0.5;0" && ParseAimPoint(v[2], f));
}

KT1_CASE("AIM-BONES-AXIS", "V18: a share is taken on its own side of the origin, so a point below it stays below") {
	KT1_CHECK_EQ(AimPointAxis(0.5f, -4.0f, 10.0f), 5.0f);
	KT1_CHECK_EQ(AimPointAxis(-0.5f, -4.0f, 10.0f), -2.0f);
	KT1_CHECK_EQ(AimPointAxis(0.0f, -4.0f, 10.0f), 0.0f);
	const std::array<float, 2> ys{ AimPointAxis(0.5f, -4.0f, 10.0f), AimPointAxis(-0.5f, -4.0f, 10.0f) };
	KT1_CHECK_EQ(PickAimPiece(ys, true, 0u), 1);
}
