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
