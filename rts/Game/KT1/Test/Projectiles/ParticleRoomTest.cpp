/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// What comes out near the particle limit, worked by hand from the original's pool (faf-re particles/ParticleRenderBuckets.cpp:560-633).

#include "Game/KT1/Core/Projectiles/ParticleRoom.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Projectiles;

// one layer of a hit; adds what came out to the living
int LayerOut(int limit, int& living, int wanted) {
	const int room = ParticleRoom(limit, living);
	const int out = LayerLetIn(false, limit, room) ? ParticlesLetIn(wanted, room) : 0;
	living += out;
	return out;
}
} // namespace

KT1_CASE("PRJ-ROOM-NOT-FULL", "nothing is refused while there is room") {
	int living = 900;
	KT1_CHECK_EQ(LayerOut(1000, living, 60), 60);
	KT1_CHECK_EQ(LayerOut(1000, living, 40), 40);
	KT1_CHECK_EQ(living, 1000);
}

KT1_CASE("PRJ-ROOM-FULL", "only what does not fit is dropped, and the limit is never passed") {
	int living = 950;
	KT1_CHECK_EQ(LayerOut(1000, living, 160), 50);
	KT1_CHECK_EQ(LayerOut(1000, living, 20), 0);
	KT1_CHECK_EQ(living, 1000);
	KT1_CHECK_EQ(ParticleRoom(1000, 1200), 0);   // the limit was lowered: what lives stays, nothing new
	KT1_CHECK_EQ(ParticlesLetIn(5, -3), 0);
}

KT1_CASE("PRJ-ROOM-AGAIN", "room that is made is used at once by the next layer of the same hit") {
	int living = 1000;
	KT1_CHECK_EQ(LayerOut(1000, living, 30), 0);
	living -= 25;
	KT1_CHECK_EQ(LayerOut(1000, living, 30), 25);
}

KT1_CASE("PRJ-ROOM-EMITTER", "a layer that starts others later is made when all is full, but not when particles are off") {
	KT1_CHECK(LayerLetIn(true, 1000, 0));
	KT1_CHECK(!LayerLetIn(false, 1000, 0));
	KT1_CHECK(!LayerLetIn(true, 0, 0));
}

KT1_CASE("PRJ-ROOM-UNSEEN", "a layer out of view is not made, unless it starts others later or its effect emits unseen") {
	KT1_CHECK(LayerAsked(true, false, false));
	KT1_CHECK(!LayerAsked(false, false, false));
	KT1_CHECK(LayerAsked(false, true, false));
	KT1_CHECK(LayerAsked(false, false, true));
}

KT1_CASE("PRJ-ROOM-FOG", "a hit in view but out of the army's sight is not seen, whoever fired; sight is asked only in view") {
	int asked = 0;
	const auto sight = [&](bool lit) { return [&asked, lit] { ++asked; return lit; }; };
	KT1_CHECK(HitSeen(true, sight(true)));
	KT1_CHECK(!HitSeen(true, sight(false)));
	KT1_CHECK_EQ(asked, 2);
	KT1_CHECK(!HitSeen(false, sight(true)));
	KT1_CHECK_EQ(asked, 2);
	// a hit in fog leaves the last place to one in sight
	int living = 999;
	if (LayerAsked(HitSeen(true, sight(false)), false, false)) LayerOut(1000, living, 1);
	KT1_CHECK_EQ(living, 999);
	if (LayerAsked(HitSeen(true, sight(true)), false, false)) LayerOut(1000, living, 1);
	KT1_CHECK_EQ(living, 1000);
}

KT1_CASE("PRJ-ROOM-TO-ITS-END", "RR-24: smoke made in sight is drawn on when sight goes; a layer that never asks is drawn in fog; a shot is asked every frame") {
	bool sight = true;
	int asked = 0;
	const auto now = [&] { ++asked; return sight; };
	const bool smoke = DrawnToItsEnd(true, false), blast = DrawnToItsEnd(true, true), shot = false;
	KT1_CHECK(EffectDrawn(smoke, now) && EffectDrawn(shot, now));
	sight = false;
	KT1_CHECK(EffectDrawn(smoke, now) && EffectDrawn(blast, now) && !EffectDrawn(shot, now));
	KT1_CHECK_EQ(asked, 2);
	KT1_CHECK(!EffectDrawn(DrawnToItsEnd(false, false), now));   // the asking at birth is switched off: by the sight of now
}

KT1_CASE("PRJ-ROOM-LONG-DEATH", "a dying unit's late blasts are seen while its own vision stands, not from explored ground or under water") {
	KT1_CHECK(HitSighted(true, false, 0));
	KT1_CHECK(HitSighted(false, false, 2));      // the engine's sight has gone, the unit is still there
	KT1_CHECK(!HitSighted(false, false, 1));     // explored only
	KT1_CHECK(!HitSighted(false, true, 2));      // under water by water vision alone
	KT1_CHECK(HitSighted(true, true, 0));
}
