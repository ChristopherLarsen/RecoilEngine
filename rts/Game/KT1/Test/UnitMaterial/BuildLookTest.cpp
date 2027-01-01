/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free
// A Hadean unit rises from the fire while it is built (BuildLook.h, owner 2027-01-01).
#include <cmath>

#include "../KT1Test.h"
#include "Game/KT1/Core/UnitMaterial/BuildLook.h"
#include "Game/KT1/Core/UnitMaterial/PadLowering.h"

using namespace KT1::Core::UnitMaterial;

KT1_CASE("UNITMAT-RISE", "it starts wholly under the fire, only ever comes up and ends at its place") {
	for (const float top : {5.0f, 30.0f, 120.0f}) {
		KT1_CHECK(Sunk(0.0f, top, 0.0f) > top);
		KT1_CHECK(Sunk(1.0f, top, 0.0f) == 0.0f);
		float last = Sunk(0.0f, top, 0.0f);
		for (int i = 1; i <= 100; ++i) {
			const float sunk = Sunk(static_cast<float>(i) * 0.01f, top, 0.0f);
			KT1_CHECK(sunk < last && sunk >= 0.0f);
			last = sunk;
		}
	}
}

KT1_CASE("UNITMAT-RISE-FIRE", "the fire lies on the water for what floats, and on the ground otherwise") {
	KT1_CHECK(FireOver(12.0f, 30.0f) == 0.0f);
	KT1_CHECK(FireOver(-4.0f, 30.0f) == 4.0f);
	KT1_CHECK(FireOver(-60.0f, 30.0f) == 0.0f);   // deep on the sea floor: its own ground
	KT1_CHECK(Sunk(0.0f, 30.0f, 4.0f) < Sunk(0.0f, 30.0f, 0.0f));
}

KT1_CASE("UNITMAT-RISE-LAYER", "the shader's numbers: the look beside the share left, and the height of the fire on the model") {
	for (const float built : {0.0f, 0.25f, 0.5f, 0.999f}) {
		const float sunk = Sunk(built, 30.0f, 0.0f);
		const auto layer = RiseLayer(built, sunk, -1.0f, 30.0f, 0.0f);
		const int look = static_cast<int>(layer.remaining * 0.5f);   // as ModelVertProgGL4.glsl reads it
		KT1_CHECK_EQ(look, 1);
		KT1_CHECK(std::fabs(layer.remaining - 2.0f * static_cast<float>(look) - (1.0f - built)) < 1e-4f);
		if (built < 0.92f) KT1_CHECK(layer.base == sunk);
	}
	// a hull whose foot is under the water is whole when it is done
	KT1_CHECK(std::fabs(RiseLayer(0.9999f, 0.0f, -6.0f, 30.0f, 4.0f).base + 6.0f) < 0.1f);
	KT1_CHECK(RiseLayer(1.0f, 0.0f, 0.0f, 30.0f, 0.0f).remaining == 0.0f);
	KT1_CHECK(RiseLayer(0.5f, 0.0f, 0.0f, 0.0f, 0.0f).remaining == 0.0f);
	// today's scaffold stays below the looks' numbers
	KT1_CHECK(ConstructionLayer(0.0f, 0.0f, 30.0f).remaining <= 1.0f);
}

KT1_CASE("UNITMAT-RISE-JOIN", "the edge of the fire on the model is taken between the same two steps as the drawn place") {
	LiftRow row;
	row.Next(10, -20.0f);
	KT1_CHECK(row.from == -20.0f && row.lift == -20.0f);
	row.Next(11, -18.0f);
	KT1_CHECK(row.from == -20.0f && row.lift == -18.0f);
}

KT1_CASE("UNITMAT-POUR", "a poured unit's glowing edge goes from its foot past its top, and the shader reads look and share left") {
	KT1_CHECK(PourEdge(0.0f) <= 0.0f && PourEdge(0.95f) >= 1.0f);
	for (const float built : {0.0f, 0.4f, 0.99f}) {
		const auto layer = LookLayer(BuildLook::Pour, built, -2.0f, 30.0f);
		const int look = static_cast<int>(layer.remaining * 0.5f);
		KT1_CHECK_EQ(look, 2);
		KT1_CHECK(std::fabs(layer.remaining - 4.0f - (1.0f - built)) < 1e-4f);
		KT1_CHECK(std::fabs((30.0f - layer.base) * layer.inverseHeight - 1.0f) < 1e-4f && layer.base == -2.0f);
	}
	KT1_CHECK(LookLayer(BuildLook::Pour, 1.0f, 0.0f, 30.0f).remaining == 0.0f && LookLayer(BuildLook::Pour, 0.5f, 3.0f, 3.0f).remaining == 0.0f);
}

KT1_CASE("UNITMAT-FRAME", "the plates go from the foot past the top of every one, and the shader reads look and share left") {
	KT1_CHECK(PlateEdge(0.0f) < 0.0f && PlateEdge(1.0f) - 0.08f > 1.0f);   // 0.08: the disorder of the plates
	for (const float built : {0.0f, 0.4f, 0.99f}) {
		const auto layer = LookLayer(BuildLook::Frame, built, -2.0f, 30.0f);
		KT1_CHECK_EQ(static_cast<int>(layer.remaining * 0.5f), 4);
		KT1_CHECK(std::fabs(layer.remaining - 8.0f - (1.0f - built)) < 1e-4f);
	}
}
