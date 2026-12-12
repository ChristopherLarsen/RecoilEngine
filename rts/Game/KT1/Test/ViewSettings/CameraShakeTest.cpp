/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// 19-024: camera shake from any explosion.

#include "../KT1Test.h"
#include "Game/KT1/Core/ViewSettings/CameraShake.h"

using namespace KT1::Core::ViewSettings;

namespace {
ShakeBlast Blast(float range, float strength, float seconds) {
	ShakeBlast b;
	b.range = range;
	b.strength = strength;
	b.seconds = seconds;
	return b;
}
}

KT1_CASE("CAMSHAKE-FALLOFF", "19-024: strength falls with distance to the reach and with the blast's age") {
	const ShakeBlast b = Blast(1000.0f, 10.0f, 2.0f);
	KT1_CHECK_EQ(BlastAmplitude(b, 0.0f, 0.0f, 0.0f), 10.0f);
	KT1_CHECK_EQ(BlastAmplitude(b, 500.0f, 0.0f, 0.0f), 5.0f);
	KT1_CHECK_EQ(BlastAmplitude(b, 1000.0f, 0.0f, 0.0f), 0.0f);
	ShakeBlast old = b;
	old.age = 1.0f;
	KT1_CHECK_EQ(BlastAmplitude(old, 0.0f, 0.0f, 0.0f), 5.0f);
	old.age = 2.0f;
	KT1_CHECK_EQ(BlastAmplitude(old, 0.0f, 0.0f, 0.0f), 0.0f);
}

KT1_CASE("CAMSHAKE-SUM", "19-024: blasts add, the option scales them, the cap holds, ortho and zero never shake") {
	const ShakeConfig cfg;
	ShakeSet set;
	set.Add(Blast(1000.0f, 4.0f, 1.0f), cfg);
	set.Add(Blast(1000.0f, 6.0f, 1.0f), cfg);
	KT1_CHECK_EQ(ShakeAmplitude(set, cfg, 0.0f, 0.0f, 0.0f, 1.0f, false), 10.0f);
	KT1_CHECK_EQ(ShakeAmplitude(set, cfg, 0.0f, 0.0f, 0.0f, 0.5f, false), 5.0f);
	KT1_CHECK_EQ(ShakeAmplitude(set, cfg, 0.0f, 0.0f, 0.0f, 100.0f, false), cfg.cap);
	KT1_CHECK_EQ(ShakeAmplitude(set, cfg, 0.0f, 0.0f, 0.0f, 1.0f, true), 0.0f);
	KT1_CHECK_EQ(ShakeAmplitude(set, cfg, 0.0f, 0.0f, 0.0f, 0.0f, false), 0.0f);
	KT1_CHECK_EQ(ShakeAmplitude(set, cfg, 5000.0f, 0.0f, 0.0f, 1.0f, false), 0.0f);
}

KT1_CASE("CAMSHAKE-SET", "19-024: expired blasts leave; the set is bounded; empty blasts are refused") {
	ShakeConfig cfg;
	cfg.most = 3;
	ShakeSet set;
	set.Add(Blast(0.0f, 5.0f, 1.0f), cfg);
	set.Add(Blast(100.0f, 0.0f, 1.0f), cfg);
	KT1_CHECK(set.blasts.empty());
	for (int i = 0; i < 5; ++i) set.Add(Blast(100.0f, 1.0f + static_cast<float>(i), 1.0f), cfg);
	KT1_CHECK_EQ(set.blasts.size(), size_t(3));
	KT1_CHECK_EQ(set.blasts.front().strength, 3.0f);
	set.Step(2.0f);
	KT1_CHECK(set.blasts.empty());
	const ShakeOffset o = ShakeAt(0.0f, 1.0f, cfg);
	KT1_CHECK(o.right == 0.0f && o.up == 0.0f);
}
