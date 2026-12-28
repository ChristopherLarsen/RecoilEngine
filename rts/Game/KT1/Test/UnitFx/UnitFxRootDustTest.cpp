/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Contact-only tree dust. Check the transient publisher and the admission path independently.
#include "Game/KT1/Draw/UnitFx/RootDust.h"
#include "Game/KT1/Host/Snapshot.h"
#include "Game/KT1/Test/UnitFx/UnitFxTestRig.h"

using namespace UnitFxTest;
using KT1::Core::PlantFall::RootDust;
using KT1::Core::PlantFall::RootQuota;

KT1_RATE_CASE("UFXW-ROOT-FRAME", "bounded contact samples become visible at commit and expire at either sim rate") {
	const int step = testCase.StepsPerSecond();
	RootQuota quota;
	KT1::Snapshot<RootDust> samples;
	samples.Init(RootQuota::LIMIT);
	samples.Begin(step);
	for (int n = 0; n < RootQuota::LIMIT; ++n) {
		const int slot = quota.Take(step);
		KT1_CHECK_EQ(slot, n);
		samples.Put(slot, n, RootDust{});
	}
	KT1_CHECK_EQ(quota.Take(step), -1);
	KT1_CHECK(!samples.Ready());
	samples.Commit();
	KT1_CHECK_EQ(static_cast<int>(samples.Ids().size()), RootQuota::LIMIT);
	const int at = samples.Step();
	const int age = step / 5;
	KT1_CHECK(FreshRoots(at, at - 1, at));
	KT1_CHECK(FreshRoots(at, at - 1, at + age));
	KT1_CHECK(!FreshRoots(at, at - 1, at + age + 1));
	KT1_CHECK(!FreshRoots(at, at, at));
	KT1_CHECK(!FreshRoots(at, at, at + 1));
	KT1_CHECK(!FreshRoots(at, at - 2, at - 1));
	KT1_CHECK(!FreshRoots(at, -1, at));
	KT1_CHECK_EQ(quota.Take(step + 1), 0);
	KT1_CHECK_EQ(quota.Take(step - 1), 0);
	samples.Init(RootQuota::LIMIT);
	KT1_CHECK(!samples.Ready() && samples.Ids().empty());
}

KT1_RATE_CASE("UFXW-ROOT-GATES", "check both sight tests and zoom before spending the ambient budget") {
	Rig rig(testCase, testCase.StepsPerSecond());
	Env e = rig.Ask();
	RootDust root{{10, 0, 20}, 1, 0, 1};
	const auto emit = [&] { return EmitRootDust(rig.s, rig.At(1), e, root); };
	KT1_CHECK(!emit());   // no sprite renderer
	KT1::FxDraw::ParticlePoolConfig cfg;
	cfg.max = 1;
	KT1::FxDraw::InitPool(PoolIn(rig.s, Pool::SpriteDust), cfg);
	e.allyTeam = 1;
	KT1_CHECK(!emit());
	e.allyTeam = 0;
	rig.scene.sees = false;
	KT1_CHECK(!emit());
	rig.scene.sees = true;
	e.fullOpen = false;
	KT1_CHECK(!emit());
	e.fullOpen = true;
	e.camera.y = rig.config.near_dist + 1;
	KT1_CHECK(!emit());
	e.camera.y = 0;
	auto& gate = e.gates.why[static_cast<size_t>(Gate::Ambient)];
	gate = Why::Guard;
	KT1_CHECK(!emit());
	gate = Why::Switch;
	KT1_CHECK(!emit());
	gate = Why::Open;
	rig.scale = 0;
	KT1_CHECK(!emit());
	rig.scale = 1;
	KT1_CHECK_EQ(rig.scene.asked, 0);
	rig.scene.admits = false;
	KT1_CHECK(!emit());
	KT1_CHECK_EQ(rig.scene.asked, 1);
	KT1_CHECK_EQ(rig.Total(), 0u);
	rig.scene.admits = true;
	e.biome = "tundra";
	KT1_CHECK(emit());
	KT1_CHECK(Coloured(rig.P(Pool::SpriteDust).slots[0], 0.86f, 0.9f, 0.95f));
	KT1_CHECK(!emit());   // saturate the one-slot pool, never overwrite
	KT1_CHECK_EQ(rig.Total(), 1u);
	const int asked = rig.scene.asked;
	KT1_CHECK(!emit());
	KT1_CHECK_EQ(rig.scene.asked, asked);
}
