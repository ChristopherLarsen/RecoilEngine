/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
#include "../KT1Test.h"
#include "Game/KT1/Core/Move/MusterGate.h"
#include "Game/KT1/Core/Move/RaisedPlatform.h"
#include "Game/KT1/Core/Rally/RallyCore.h"

#include <iterator>

using namespace KT1::Core;

KT1_CASE("MOVE-MUSTER-BUILD", "only the raised R3 pad and matching exit activate the gate profile") {
	KT1_CHECK(MusterGate::Markers(4.46f, 28));
	KT1_CHECK(!MusterGate::Markers(7.515f, 47.2f));
	KT1_CHECK(!MusterGate::Markers(0, 28));
	KT1_CHECK(!MusterGate::Markers(4.46f, 47.2f));
	KT1_CHECK_EQ(MusterGate::Support(0).lift, 4.46f);
	KT1_CHECK_EQ(MusterGate::Support(20).lift, 2.23f);
	KT1_CHECK_EQ(MusterGate::Support(40).lift, 0);
	KT1_CHECK_EQ(MusterGate::Support(40).slope, 0);
	for (float x: {-26.61f, 26.61f}) {
		KT1_CHECK_EQ(Move::Lift(MusterGate::QUADS, std::size(MusterGate::QUADS), 0, 0, x, 0), 4.46f);
		KT1_CHECK_EQ(Move::Lift(MusterGate::QUADS, std::size(MusterGate::QUADS), 0, 0, x, 21), 0);
	}
}

KT1_CASE("MOVE-MUSTER-EXIT", "all default exits and the explicit rally keep the rigid sole above the ramp") {
	for (int facing = 0; facing < 4; ++facing) {
		float fx, fz;
		Rally::Forward(facing, fx, fz);
		for (bool rally: {false, true}) {
			Rally::GroundExitFacts f{};
			f.facing = facing;
			f.facXsize = f.facZsize = 7;
			f.unitXsize = f.unitZsize = 2;
			Rally::RallyOrder destination{};
			destination.z = 120;
			if (rally) f.rally = {&destination, 1};
			std::vector<Rally::ExitOrder> orders;
			Rally::GroundExit(f, orders);
			KT1_CHECK_EQ(orders.size(), 2u);
			float x = 0, z = 0;
			for (const auto& leg: orders) {
				for (int step = 0; step <= 400; ++step) {
					const float wx = x + (leg.order.x - x) * step / 400;
					const float wz = z + (leg.order.z - z) * step / 400;
					const float localZ = wx * fx + wz * fz;
					const auto pose = MusterGate::Support(localZ);
					const float center = Move::Lift(MusterGate::QUADS, std::size(MusterGate::QUADS), 0, 0, wx, wz, facing);
					KT1_CHECK(std::abs(center - MusterGate::Height(localZ)) < 0.00001f);
					for (float delta: {-4.6f, 0.0f, 4.6f, std::clamp(12.0f - localZ, -4.6f, 4.6f)}) {
						const float floor = Move::Lift(MusterGate::QUADS, std::size(MusterGate::QUADS), 0, 0, wx + fx * delta, wz + fz * delta, facing);
						KT1_CHECK(pose.lift - delta * pose.slope + 0.00001f >= floor);
					}
				}
				x = leg.order.x;
				z = leg.order.z;
				if (rally) break;
			}
			KT1_CHECK_EQ(x * fx + z * fz, 40);
		}
	}
}
