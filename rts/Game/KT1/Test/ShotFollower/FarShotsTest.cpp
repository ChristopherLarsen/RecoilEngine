/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
// Far-out shots: Core/ShotFollower/FarShots.h and what the follower still draws there.

#include "Game/KT1/Core/ShotFollower/FarShots.h"
#include "Game/KT1/Test/KT1Test.h"
#include "Game/KT1/Test/ShotFollower/ShotTrackFixture.h"

using namespace KT1::Test::ShotTrackFixture;
namespace Far = KT1::Core::FarShots;

KT1_CASE("FARSHOT-ZOOM", "signs from the unit icons' switch on, shrinking to their smallest size, then dots") {
	KT1_CHECK(!Far::On(129.0f, 0.0f) && Far::On(130.0f, 0.0f));
	KT1_CHECK(Far::On(90.0f, 100.0f) && !Far::On(88.0f, 100.0f));   // a small map: from 0.89 of the widest view
	KT1_CHECK(!Far::Dots(199.0f) && Far::Dots(200.0f));
	KT1_CHECK(Near(Far::Scale(130.0f), 200.0f / 130.0f) && Near(Far::Scale(200.0f), 1.0f) && Near(Far::Scale(900.0f), 1.0f));
	KT1_CHECK(Far::Scale(160.0f) < Far::Scale(140.0f));
}

KT1_CASE("FARSHOT-LOOK", "bombs are darts, rockets and missiles wedges, the rest dashes") {
	KT1_CHECK(Far::LookOf("AircraftBomb", "bmb_a", false, "").sign == Far::Sign::Dart);
	KT1_CHECK(Far::LookOf("LaserCannon", "missile", true, "").sign == Far::Sign::Wedge);
	KT1_CHECK(Far::LookOf("LaserCannon", "corrosive", true, "").sign == Far::Sign::Wedge);
	KT1_CHECK(Far::LookOf("Cannon", "rkt_e", false, "").sign == Far::Sign::Wedge);
	KT1_CHECK(Far::LookOf("TorpedoLauncher", "corrosive", true, "").sign == Far::Sign::Dash);
	KT1_CHECK(Far::LookOf("LaserCannon", "torpedo", true, "").sign == Far::Sign::Dash);
	KT1_CHECK(Far::LookOf("LaserCannon", "pls_u", true, "").sign == Far::Sign::Dash);
	KT1_CHECK(Far::LookOf("Cannon", "shell", false, "").sign == Far::Sign::Dash);
	KT1_CHECK(Far::LookOf("Cannon", "stm_i", false, "intercept").sign == Far::Sign::Wedge);
	KT1_CHECK(Far::LookOf("", "", false, "missile").length > Far::LookOf("LaserCannon", "missile", true, "").length);
}

KT1_CASE("FARSHOT-BEAM", "a beam's line stays 0.15 s of game time; a gun's new beam takes the place of its last one") {
	Far::Beams b;
	b.See({1, 10, 5, {}, {}});
	b.See({1, 10, 5, {}, {}});   // the same beam in the next drawn frame
	b.See({1, 11, 5, {}, {}});   // a second barrel in the same step
	b.See({2, 12, 5, {}, {}});
	KT1_CHECK_EQ(b.lines.size(), size_t(3));
	b.See({1, 13, 6, {}, {}});
	KT1_CHECK_EQ(b.lines.size(), size_t(2));
	b.Age(6.4f, 0.1f);           // gun 2: 0.14 s
	KT1_CHECK_EQ(b.lines.size(), size_t(2));
	b.Age(6.6f, 0.1f);
	KT1_CHECK(b.lines.size() == 1 && b.lines[0].gun == 1);
	b.Age(2.0f, 0.1f);           // an earlier match time
	KT1_CHECK(b.lines.empty());
}

KT1_CASE("FARSHOT-TRAIL", "the weapons whose white trail stays") {
	KT1_CHECK(Far::KeepsTrail("bmb_a", "hum", "s") && Far::KeepsTrail("art_g", "arachnid", "s") && Far::KeepsTrail("shell", "hum", "xl"));
	KT1_CHECK(!Far::KeepsTrail("shell", "hum", "s") && !Far::KeepsTrail("shell", "had", "xl") && !Far::KeepsTrail("art_g", "hum", "s"));
}

KT1_RATE_CASE("FARSHOT-FOLLOW", "far out the follower draws nothing of a shot") {
	Rig rig(testCase.StepsPerSecond());
	rig.far = true;
	rig.Shot(0);
	for (int i = 0; i < testCase.StepsPerSecond(); ++i) rig.Step();
	KT1_CHECK_EQ(rig.state.stats.segments, uint32_t(0));
	KT1_CHECK_EQ(rig.state.stats.bodies, uint32_t(0));
	KT1_CHECK_EQ(rig.state.stats.puffs, uint32_t(0));
	KT1_CHECK(rig.state.glows.empty());
}
