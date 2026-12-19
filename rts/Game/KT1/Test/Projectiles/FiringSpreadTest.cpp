/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 firing randomness cases (port 06-021): which weapons get an angular spray, and the conversion.

#include "Game/KT1/Core/Projectiles/FiringSpread.h"
#include "Game/KT1/Test/KT1Test.h"

#include <cmath>

namespace {
using namespace KT1::Core::Projectiles;
} // namespace

KT1_CASE("PRJ-FIRINGSPREAD-WHICH", "06-021: only a flat weapon with spread, no fixed radius and no stock spray") {
	KT1_CHECK(SpreadIsAngular(4.0f, false, 0.0f, 0.0f));
	KT1_CHECK(!SpreadIsAngular(0.0f, false, 0.0f, 0.0f));
	KT1_CHECK(!SpreadIsAngular(2.0f, true, 0.0f, 0.0f));
	KT1_CHECK(!SpreadIsAngular(2.0f, false, 5.0f, 0.0f));
	KT1_CHECK(!SpreadIsAngular(2.0f, false, 0.0f, 0.01f));
}

KT1_CASE("PRJ-FIRINGSPREAD-CONVERT", "06-021: spray = sin(deg) * sqrt(5); per-axis spread of the ball equals sin(deg)") {
	const float s = std::sin(4.0f * 3.14159265f / 180.0f);
	KT1_CHECK(std::fabs(SprayFromSpread(s) - s * 2.2360680f) < 1e-6f);
	KT1_CHECK(std::fabs(SprayFromSpread(s) / std::sqrt(5.0f) - s) < 1e-6f);
	KT1_CHECK_EQ(SprayFromSpread(-0.1f), 0.0f);
}

KT1_CASE("PRJ-SALVOSTOP-LOSS", "06-111: only a marked launcher without a target cuts its salvo") {
	KT1_CHECK(SalvoStops(true, false));
	KT1_CHECK(!SalvoStops(true, true));
	KT1_CHECK(!SalvoStops(false, false));
}

KT1_CASE("PRJ-MOVESPREAD-SWITCH", "06-108: the spray switches only when moving starts or stops; none without a moving spread") {
	bool was = false;
	KT1_CHECK(MoveSpreadStep(was, false, 0.1f, 0.3f) < 0.0f);
	KT1_CHECK_EQ(MoveSpreadStep(was, true, 0.1f, 0.3f), 0.3f);
	KT1_CHECK(was);
	KT1_CHECK(MoveSpreadStep(was, true, 0.1f, 0.3f) < 0.0f);   // still moving: a script value stays
	KT1_CHECK_EQ(MoveSpreadStep(was, false, 0.1f, 0.3f), 0.1f);
	bool none = false;
	KT1_CHECK(MoveSpreadStep(none, true, 0.1f, -1.0f) < 0.0f);
	KT1_CHECK(!none);
}

KT1_CASE("BAL-FR-DIRECT", "audit-weapon-ballistics G1: firing_randomness is the spread of a flat weapon; an explicit spread wins") {
	KT1_CHECK_EQ(SpreadDegrees(0.0f, 2.5f), 2.5f);
	KT1_CHECK_EQ(SpreadDegrees(4.0f, 2.5f), 4.0f);
	KT1_CHECK_EQ(SpreadDegrees(0.0f, 0.0f), 0.0f);
	KT1_CHECK(SpreadIsAngular(SpreadDegrees(0.0f, 2.5f), false, 0.0f, 0.0f));
	KT1_CHECK(!SpreadIsAngular(SpreadDegrees(0.0f, 2.5f), true, 0.0f, 0.0f));   // a high shell keeps its ground scatter
}

KT1_CASE("BAL-FR-MOVING", "audit-weapon-ballistics G2: firing_randomness_moving is the while-moving spray and switches with movement") {
	const float moving = SprayFromSpread(std::sin(SpreadDegrees(0.0f, 0.18f) * 3.14159265f / 180.0f));
	const float still = SprayFromSpread(std::sin(0.1f * 3.14159265f / 180.0f));
	bool was = false;
	KT1_CHECK_EQ(MoveSpreadStep(was, true, still, moving), moving);
	KT1_CHECK_EQ(MoveSpreadStep(was, false, still, moving), still);
	KT1_CHECK(moving > still);
}
