/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// DESIGN (2026-12-24): T3-GATE-Z R4 and all seven Hadean deputy loadouts.
#include "../KT1Test.h"
#include "Game/KT1/Core/Move/MusterGate.h"
#include "Game/KT1/Core/Move/RaisedPlatform.h"
#include "Game/KT1/Core/Rally/DrivenExit.h"
#include "Game/KT1/Core/Rally/RallyCore.h"

#include <iterator>

using namespace KT1::Core;
namespace Bridge = KT1::Core::MusterGate::Hadean;

KT1_CASE("MOVE-HADEAN-PAD", "only the raised gate uses the R4 bridge, with level centre and clear approaches") {
	KT1_CHECK(Bridge::Markers(13.88f, 41.3f));
	KT1_CHECK(!Bridge::Markers(0.0f, 41.3f)); // R3
	KT1_CHECK(!Bridge::Markers(5.3065f, 41.3f)); // placeholder
	KT1_CHECK(!Bridge::Markers(13.88f, 28));
	KT1_CHECK(!MusterGate::Markers(13.88f, 41.3f));
	for (float sign: {-1.0f, 1.0f}) {
		KT1_CHECK_EQ(Bridge::Support(0, false).lift, 13.88f);
		KT1_CHECK_EQ(Bridge::Support(0, false).slope, 0);
		KT1_CHECK(std::abs(Bridge::Support(sign * 24.375f, false).lift - 6.94f) < 0.00001f);
		KT1_CHECK(Bridge::Support(sign * 24.375f, false).slope * sign > 0);
		KT1_CHECK_EQ(Bridge::Support(sign * Bridge::CLEAR, false).lift, 0);
		KT1_CHECK_EQ(Bridge::Support(sign * Bridge::CLEAR, false).slope, 0);
	}
}

KT1_RATE_CASE("MOVE-HADEAN-EXIT", "drive from the pad to flat ground without a pivot or a lateral step in every facing") {
	const float hz = testCase.StepsPerSecond();
	// DESIGN: use the movement settings of t3_land_deputy_z, in elmos per step.
	const Rally::DriveMotion speed{17.6f/hz, 17.6f/(hz*hz), 17.6f/(hz*hz), 27306.67f/hz};
	for (int facing = 0; facing < 4; ++facing) {
		float fx, fz;
		Rally::Forward(facing, fx, fz);
		const int heading = static_cast<short>(facing * 16384);
		const auto p = Rally::BridgeExit(facing, 340, 712, heading, speed, 100, int(hz/2));
		KT1_CHECK(!p.corner && p.h0 == p.h1 && p.h0 == heading);
		auto height = [&](float x, float z) {
			return Move::Lift(Bridge::QUADS, std::size(Bridge::QUADS), 340, 712, x, z, facing);
		};
		KT1_CHECK_EQ(height(340, 712), 13.88f);
		float last = 0, lastHeight = Bridge::HEIGHT;
		bool descended = false;
		for (int n = 0; n <= Rally::PlanFrames(p) + 1; ++n) {
			const auto a = Rally::PoseAt(p, n);
			const float z = (a.x - 340) * fx + (a.z - 712) * fz;
			KT1_CHECK_EQ((a.x - 340) * fz - (a.z - 712) * fx, 0);
			KT1_CHECK(z >= last);
			if (a.useHeading) KT1_CHECK_EQ(a.heading, heading);
			else KT1_CHECK(a.dz * fx == a.dx * fz && a.dx * fx + a.dz * fz > 0);
			const auto contact = Bridge::Support(z, true);
			KT1_CHECK(contact.lift <= lastHeight);
			lastHeight = contact.lift;
			if (z > 9 && z < 39 && contact.slope > 0) descended = true;
			for (const float delta: {-Bridge::HEEL, 0.0f, Bridge::TIP, std::clamp(Bridge::CREST - z, -Bridge::HEEL, Bridge::TIP)}) {
				const float ground = height(a.x + fx * delta, a.z + fz * delta);
				KT1_CHECK(contact.lift - delta * contact.slope + 0.00005f >= ground);
			}
			if (a.done) KT1_CHECK(z - 6.79f > 39.85f && contact.lift == 0 && contact.slope == 0);
			last = z;
		}
		KT1_CHECK(descended && last > 46.64f && Rally::PoseAt(p, Rally::PlanFrames(p) + 1).done);
	}
}
