/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: foot planting (Core/UnitScript/FootPlant.h) and the footfall camera shake it steps with
// (Draw/FxBuild CriteriaState/AddShake, as in Test/FxBuild/CriteriaTest.cpp FXC-SHAKE).

#include <cmath>

#include "Game/KT1/Core/UnitScript/FootPlant.h"
#include "Game/KT1/Draw/FxBuild/CriteriaLogic.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::UnitScript;
using namespace KT1::FxBuild;

namespace {

bool Near(float a, float b, float within = 0.001f) { return std::fabs(a - b) <= within; }

} // namespace

KT1_CASE("UNITSCRIPT-07", "foot planting: a bent leg already on the ground needs no roll at hip or knee") {
	const FootPlantDelta d = FootPlant({0, 20, 0}, {5, 12, 0}, {10, 0, 0}, 0.0f, -2.1f, true, 0.0f, 1.0f);
	KT1_CHECK(Near(d.hipDelta, 0.0f) && Near(d.kneeDelta, 0.0f));
}

KT1_CASE("UNITSCRIPT-08", "foot planting: MaxFootFall caps the fall, so ground far below plants no further than the cap") {
	const FootPoint hip{0, 20, 0}, knee{5, 12, 0}, foot{10, 0, 0};
	const FootPlantDelta far = FootPlant(hip, knee, foot, -100.0f, -2.1f, true, 0.0f, 1.0f);
	const FootPlantDelta atCap = FootPlant(hip, knee, foot, -2.1f, -2.1f, true, 0.0f, 1.0f);
	KT1_CHECK(far.hipDelta != 0.0f || far.kneeDelta != 0.0f);   // the cap still plants, just no further
	KT1_CHECK_EQ(far.hipDelta, atCap.hipDelta);
	KT1_CHECK_EQ(far.kneeDelta, atCap.kneeDelta);
}

KT1_CASE("UNITSCRIPT-09", "foot planting: with the foot ahead, straight legs roll the knee the mirrored way, bent the other") {
	const FootPoint hip{0, 20, 0}, knee{0, 12, 4}, foot{0, 0, 12};   // the foot ahead of the hip along +z
	const FootPlantDelta straight = FootPlant(hip, knee, foot, -10.0f, -2.0f, true, 0.0f, 1.0f);
	const FootPlantDelta bent = FootPlant(hip, knee, foot, -10.0f, -2.0f, false, 0.0f, 1.0f);
	KT1_CHECK_EQ(straight.hipDelta, bent.hipDelta);   // the thigh half is the same either way
	KT1_CHECK(bent.kneeDelta > straight.kneeDelta);   // the shin halves roll opposite ways: fold forward vs mirrored
}

KT1_CASE("UNITSCRIPT-10", "a footfall shake: reach 21 / strength 0.32 / time 0.26 shakes 1.28 elmos at the foot, none past reach or at reach 0") {
	const ShakeConfig c;
	CriteriaState s;
	CriteriaEnv env;
	AddShake(s, env, {0, 0, 0}, 21.0f, 0.32f, 0.26f, 1.0f);
	KT1_CHECK_EQ(s.shake.shakes.size(), size_t(1));
	KT1_CHECK(Near(s.shake.shakes[0].reach, 21.0f) && Near(s.shake.shakes[0].strength, 0.32f) &&
		Near(s.shake.shakes[0].time, 0.26f));
	KT1_CHECK(Near(ShakeAmp(c, s.shake.shakes[0], 0.0f, 0.0f), 1.28f));       // 0.32 x 4 elmos per strength
	KT1_CHECK(Near(ShakeAmp(c, s.shake.shakes[0], 168.0f, 0.0f), 0.0f));       // 21 map units x 8 elmos
	KT1_CHECK(Near(ShakeAmp(c, s.shake.shakes[0], 200.0f, 0.0f), 0.0f));
	CriteriaState none;
	AddShake(none, env, {0, 0, 0}, 0.0f, 0.32f, 0.26f, 1.0f);
	KT1_CHECK(none.shake.shakes.empty() && none.stats.shakes == 0u);           // reach 0: no shake
	CriteriaEnv off;
	off.shakeOn = false;
	AddShake(none, off, {0, 0, 0}, 21.0f, 0.32f, 0.26f, 1.0f);
	KT1_CHECK(none.shake.shakes.empty());                                      // the shake switch gates inside
}

KT1_CASE("UNITSCRIPT-11", "foot planting: a knee above the hip still pitches by the drop's magnitude, as the original") {
	// hip y20, knee y25 (above the hip), foot at 0, target 2 below the foot: half the gap (1) on a thigh of
	// length sqrt(50) and drop |20-25| = 5, so the hip roll is acos(5/sqrt(50)) - acos(6/sqrt(50))
	const FootPlantDelta d = FootPlant({0, 20, 0}, {5, 25, 0}, {10, 0, 0}, -10.0f, -2.0f, true, 0.0f, 1.0f);
	const float want = std::acos(5.0f / std::sqrt(50.0f)) - std::acos(6.0f / std::sqrt(50.0f));
	KT1_CHECK(Near(d.hipDelta, want));
}

KT1_CASE("UNITSCRIPT-12", "foot planting: the fold lane follows the shin, so a backward shin rolls mirrored even with the foot ahead") {
	const FootPoint hip{0, 20, 0}, knee{0, 12, 10}, foot{0, 0, 4};   // foot ahead of the hip, shin pointing back
	const FootPlantDelta straight = FootPlant(hip, knee, foot, -10.0f, -2.0f, true, 0.0f, 1.0f);
	const FootPlantDelta bent = FootPlant(hip, knee, foot, -10.0f, -2.0f, false, 0.0f, 1.0f);
	KT1_CHECK_EQ(straight.hipDelta, bent.hipDelta);
	KT1_CHECK_EQ(straight.kneeDelta, bent.kneeDelta);   // mirrored both ways: the shin does not lead forward
}
