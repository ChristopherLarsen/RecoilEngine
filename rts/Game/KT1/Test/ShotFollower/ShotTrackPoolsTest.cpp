/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Engine-free coverage for shot recipes, particle pools and pooled impacts.

#include "../KT1Test.h"
#include "ShotTrackFixture.h"

#include <algorithm>
#include <optional>

#include "Game/KT1/Core/DrawHost/UnitSphere.h"
#include "Game/KT1/Draw/ShotFollower/ShotTrackParts.h"

using namespace KT1::ShotFollower;
using namespace KT1::Test::ShotTrackFixture;
using KT1::Core::Rate;
using KT1::Core::Fx::WeaponFx;

KT1_RATE_CASE("SHOTT-LIT-PATH", "body trails light at the rendered crossing and cover a skipped sample within budget") {
	for (const char* name : {"art_f.gry.s", "pls_m.had.s.t2", "other"}) {
		Rig rig(testCase.StepsPerSecond());
		auto& r = rig.config.recipes[0];
		r.name = name;
		rig.config.plan.pathPuffMaxGapS = 0.25f;   // test two steps even at the lower rate
		const bool control = r.name == "other";
		r.puffs.pool = "glow";
		r.puffs.body = true;
		r.puffs.layer_cutoff = true;
		r.puffs.every_s = 1.0f / 30.0f;
		r.puffs.rate = r.name == "pls_m.had.s.t2" ? 329.0f : 130.0f;
		r.puffs.rgba[3] = 0.75f;
		r.puffs.s0 = 2.0f;
		auto& shot = rig.Shot(0);
		shot.pos.x = shot.vel.x;
		rig.Step();
		const auto& pool = rig.state.puffs[1];
		const int first = pool.used;
		KT1_CHECK(first > 1);
		const int backward = static_cast<int>(r.puffs.rate * Plan::FirstReachSteps() * Rate::StepSeconds());
		if (control) {
			KT1_CHECK_EQ(first, backward);
			KT1_CHECK(pool.slots[0].color[3] == 0.75f && pool.slots[0].posBirth[0] < 0.0f);
			continue;
		}
		// The luminous body covers a full moving interval ahead of the muzzle, even on first sight.
		const int demand = static_cast<int>(r.puffs.rate * Rate::StepSeconds());
		KT1_CHECK_EQ(first, std::min(demand, rig.config.plan.pathPuffMax));
		for (int i = 0; i < first; ++i) {
			const auto& puff = pool.slots[i];
			const float when = static_cast<float>(i) * Rate::StepSeconds() / static_cast<float>(first);
			KT1_CHECK(Near(puff.posBirth[3], when, 0.0001f));
			KT1_CHECK(Near(puff.posBirth[0], when * 300.0f));
		}
		// A launch sample can have nonzero velocity but no displacement yet.
		Rig still(testCase.StepsPerSecond());
		still.config.recipes[0] = r;
		auto& launch = still.Shot(0);
		launch.preFramePos = launch.pos;
		still.Step(1, true);
		KT1_CHECK_EQ(still.state.puffs[1].used, backward);
		// Miss one follow pass. The new interval covers the prior end to the current draw endpoint.
		++rig.step;
		shot.pos.x += shot.vel.x;
		rig.Step();
		KT1_CHECK(pool.used > first + 1 && pool.used - first <= rig.config.plan.pathPuffMax);
		const float step = Rate::StepSeconds();
		const float spacing = 2.0f * step / static_cast<float>(pool.used - first);
		for (int i = first; i < pool.used; ++i) {
			const auto& puff = pool.slots[i];
			const float birth = step + static_cast<float>(i - first) * spacing;
			KT1_CHECK(Near(puff.posBirth[3], birth, 0.0001f));
			KT1_CHECK(Near(puff.posBirth[0], birth * 300.0f));
			KT1_CHECK(puff.posBirth[3] < 3.0f * step);
			KT1_CHECK(puff.color[3] == -0.75f && puff.shape[0] == 2.0f);
		}
		const int used = pool.used;
		rig.Heads(0.25f);
		rig.Heads(0.75f);
		KT1_CHECK(pool.used == used);
		rig.drawn = false;
		rig.Step();
		KT1_CHECK(pool.used == used);
	}
}

KT1_RATE_CASE("SHOTT-COMMANDER", "use the visible arm's launch point once, never a backtracked position on a late sighting") {
	Rig rig(testCase.StepsPerSecond());
	rig.config.recipes[1].name = "cmdbolt.gry.s";
	auto& shot = rig.Shot(0);
	shot.launchPos = {7.5f, 100.0f, 1.0f};
	rig.world.ownerNear = [](void*, int32_t, const Vec3& p, float) { return p.x == 7.5f && p.z == 1.0f; };
	rig.shots = {{1, &shot, true, 1}, {2, &shot, false, 1}};
	FollowStep(rig.state, rig.In(), rig.shots, rig.weaponPointers, rig.world);
	KT1_CHECK_EQ(static_cast<int>(rig.Layers("flash")->added), 3);
}

KT1_RATE_CASE("SHOTT-LAYERS", "a pooled look makes its muzzle once and its impact by what is at the end point") {
	Rig rig(testCase.StepsPerSecond());
	rig.Shot(1);
	rig.Shot(1);
	rig.Step();
	rig.Step();
	KT1_CHECK_EQ(static_cast<int>(rig.Layers("flash")->added), 6);
	rig.End(1);
	KT1_CHECK_EQ(static_cast<int>(rig.Layers("dirt")->added), 5);
	KT1_CHECK_EQ(static_cast<int>(rig.Layers("frag")->added), 0);
	rig.unit = true;
	rig.End(2);
	KT1_CHECK_EQ(static_cast<int>(rig.Layers("hit")->added), 2);
	KT1_CHECK_EQ(static_cast<int>(rig.Layers("frag")->added), 4);
}

KT1_RATE_CASE("SHOTT-POOLED-HIT-SPHERE", "pooled impact selects by unit midpoint including an off-camera contact on the boundary") {
	Rig rig(testCase.StepsPerSecond());
	const float radius = rig.config.track.unit_hit_radius;
	struct HitUnit { Vec3 offset; float bodyRadius; bool inCamera; };
	HitUnit large{{25.0f, 0.0f, 0.0f}, 12.0f, true}, offCamera{{0.0f, 0.0f, radius}, 1.0f, false};
	rig.world.unitNear = [](void* ctx, const Vec3& centre, float radius) {
		const auto& unit = *static_cast<const HitUnit*>(ctx);
		const Vec3 mid{centre.x + unit.offset.x, centre.y + unit.offset.y, centre.z + unit.offset.z};
		return KT1::WithinUnitSphere(centre, mid, radius * radius);
	};
	rig.Shot(1);
	rig.Shot(1);
	rig.Step();

	rig.world.ctx = &large;
	rig.End(1);
	KT1_CHECK(large.bodyRadius > large.offset.x - radius);
	KT1_CHECK(rig.state.stats.pfxLand == 5 && rig.state.stats.pfxUnit == 0);
	rig.world.ctx = &offCamera;
	rig.End(2);
	KT1_CHECK(!offCamera.inCamera && rig.state.stats.pfxUnit == 2 && rig.state.stats.pfxFrag == 4);
}

static ShotRecipe& ConfigurePooledBolt(Rig& rig) {
	ShotRecipe& r = rig.config.recipes[1];
	// TEST-ONLY: same picture, different draw orientation and timed bursts.
	PoolLayer land = Layer("land.HIT-2", 2);
	land.file = "bitmaps/fx_lib/glow_soft.png";
	land.straight = true;
	land.ramp.resize(KT1::FxDraw::RAMP_KEYS);
	land.flat = true;
	land.cutoff = 1200.0f;   // PARITY:G0-WVFXCMD layer extent (synthetic boundary control)
	land.births.push_back({2.0f * Rate::StepSeconds(), 1});
	PoolLayer unit = land;
	unit.code = "unit.HIT-2";
	unit.flat = false;
	unit.births = {{0.0f, 1}};
	PoolLayer muzzle = unit;
	muzzle.code = "MUZ-1";
	muzzle.dark = 1.0f;
	muzzle.straight = false;
	PoolLayer frag = unit;
	frag.code = "FRAG";
	frag.stretch = true;
	frag.grid_rows = 4;
	frag.straight = false;
	frag.cutoff = 240.0f;   // PARITY:G0-WVFXCMD fragment extent (synthetic boundary control)
	PoolLayer trail = unit;
	trail.code = "TRL-1";
	trail.elong = 3.0f;
	trail.grow = 1.0f;
	r.land = {land};
	r.unit_hit = {unit};
	r.muzzle = {muzzle};
	r.fragments = {frag};
	r.puffs.pfx = {trail};
	r.puffs.every_s = Rate::StepSeconds();
	r.puffs.rate = 100.0f;          // PARITY:G0-WVFXCMD flight trail
	r.puffs.pack_speed = 136.0f;    // PARITY:G0-WVFXCMD pack speed, 17 map units per second
	r.puffs.cutoff = land.cutoff;
	r.puffs.layer_cutoff = true;
	r.puffs.life = 0.5f;
	r.puffs.s0 = 1.0f;
	r.puffs.s1 = 2.0f;
	r.puffs.rgba[3] = 0.0f;   // the texture ramp supplies the particle's coverage
	InitFollower(rig.state, rig.config, 1024);
	return r;
}

KT1_RATE_CASE("SHOTT-POOLED-RECIPE", "textured trail plus muzzle, ground hit, unit hit and fragments use their own drawable pools") {
	Rig rig(testCase.StepsPerSecond());
	ShotRecipe& r = ConfigurePooledBolt(rig);
	const RecipeCoverage coverage = DescribeRecipeCoverage(rig.state, r, false);
	KT1_CHECK(coverage.puffs && coverage.pfx.trail && coverage.pfx.muzzle == 1 && coverage.pfx.land == 1
		&& coverage.pfx.unit == 1 && coverage.pfx.frag == 1);
	KT1_CHECK(rig.Layers("land.HIT-2")->config.flat && !rig.Layers("unit.HIT-2")->config.flat);
	KT1_CHECK(Near(rig.Layers("TRL-1")->config.elong, 3.0f));
	KT1_CHECK(Near(rig.Layers("TRL-1")->config.grow, 1.0f) && Near(rig.Layers("MUZ-1")->config.grow, 0.5f));
	KT1_CHECK(!rig.Layers("MUZ-1")->config.premul && rig.Layers("MUZ-1")->config.look == "smoke");
	KT1_CHECK(rig.Layers("FRAG")->config.premul && rig.Layers("FRAG")->config.look == "spark" && rig.Layers("FRAG")->config.grid_rows == 4);

	// TEST-ONLY: the rig's shot is faster than the authored pack. Puffs must scale count and shorten life.
	rig.camera.y = 100.0f + 239.0f;
	rig.Shot(1);
	rig.Shot(1);
	rig.Step();
	const float lifeFactor = r.puffs.pack_speed / 300.0f;
	const float reach = Plan::FirstReachSteps();     // a new shot's first step lays no more than a thirtieth of a second's puffs
	const int oneStep = static_cast<int>(reach * r.puffs.rate * Rate::StepSeconds() / lifeFactor);
	const auto* stream = rig.Layers("TRL-1");
	KT1_CHECK(rig.state.stats.pfxTrail == 2u * oneStep);
	KT1_CHECK(stream->slots[0].velLife[3] < r.puffs.life && stream->slots[0].velLife[3] > 0.0f);
	KT1_CHECK(Near(stream->slots[0].posBirth[0] - stream->slots[1].posBirth[0], reach * rig.samples[0].vel.x / oneStep, 0.02f));
	rig.Step();
	const int twoSteps = static_cast<int>((1.0f + reach) * r.puffs.rate * Rate::StepSeconds() / lifeFactor);
	KT1_CHECK(rig.state.stats.pfxMuzzle == 2 && rig.state.stats.pfxTrail == 2u * twoSteps);
	rig.End(1);
	KT1_CHECK(rig.state.stats.pfxLand == 3 && rig.state.stats.pfxUnit == 0 && rig.state.stats.pfxFrag == 0);
	KT1_CHECK(Near(rig.Layers("land.HIT-2")->slots[2].posBirth[3] - rig.Layers("land.HIT-2")->slots[0].posBirth[3],
		2.0f * Rate::StepSeconds()));
	rig.unit = true;
	rig.End(2);
	KT1_CHECK(rig.state.stats.pfxLand == 3 && rig.state.stats.pfxUnit == 1 && rig.state.stats.pfxFrag == 1);

	// Refresh the tracks and move the camera, once just outside each independent cutoff.
	InitFollower(rig.state, rig.config, 1024);
	rig.camera.y = 100.0f + 241.0f;
	rig.Step();
	rig.End(1);
	KT1_CHECK(rig.state.stats.pfxUnit == 1 && rig.state.stats.pfxFrag == 0);
	KT1_CHECK(rig.state.stats.pfxMuzzle > 0 && rig.state.stats.pfxTrail > 0);

	InitFollower(rig.state, rig.config, 1024);
	rig.camera.y = 100.0f + 1199.0f;
	rig.unit = false;
	rig.Step();
	rig.End(1);
	KT1_CHECK(rig.state.stats.pfxMuzzle > 0 && rig.state.stats.pfxTrail > 0 && rig.state.stats.pfxLand == 3);
	InitFollower(rig.state, rig.config, 1024);
	rig.camera.y = 100.0f + 1201.0f;
	rig.Step();
	rig.End(1);
	KT1_CHECK(rig.state.stats.pfxMuzzle == 0 && rig.state.stats.pfxTrail == 0 && rig.state.stats.pfxLand == 0);

	// A matching menu recipe and an available image cannot cover the wrong pool transform.
	ShotRecipe wrong = r;
	wrong.land[0].code = r.unit_hit[0].code;
	KT1_CHECK(DescribeRecipeCoverage(rig.state, wrong, false).pfx.land == 0);
	wrong = r;
	wrong.muzzle[0].births.clear();
	KT1_CHECK(DescribeRecipeCoverage(rig.state, wrong, false).pfx.muzzle == 0);
	rig.Layers("TRL-1")->slots.clear();
	const RecipeCoverage missing = DescribeRecipeCoverage(rig.state, r, false);
	KT1_CHECK(!missing.pfx.trail && !missing.puffs && missing.pfx.land == 1);
}

KT1_CASE("SHOTF-RECIPE-RELOAD", "missing and rejected reloads preserve recipes; an accepted empty replacement releases them") {
	using KT1::Data::Strictness;
	FollowerConfig config;
	KT1_CHECK(config.recipes.empty());
	KT1_CHECK(ReadFollowerConfig(R"({"recipes":[{"name":"missile.hum.s"}]})", Strictness::Dev, config).accepted);
	KT1_CHECK(config.recipes.size() == 1 && config.recipes[0].name == "missile.hum.s");
	KT1_CHECK(!ReadFollowerConfig(std::nullopt, Strictness::Dev, config).accepted);
	KT1_CHECK(!ReadFollowerConfig("{", Strictness::Release, config).accepted);
	KT1_CHECK(config.recipes.size() == 1 && config.recipes[0].name == "missile.hum.s");
	KT1_CHECK(!ReadFollowerConfig(R"({"recipes":[{"name":"bolt.hum.s","typo":true}]})", Strictness::Dev, config).accepted);
	KT1_CHECK(config.recipes.size() == 1 && config.recipes[0].name == "missile.hum.s");
	KT1_CHECK(ReadFollowerConfig(R"({"recipes":[]})", Strictness::Dev, config).accepted);
	KT1_CHECK(config.recipes.empty());
}


KT1_CASE("SHOTF-WEAPON-COVERAGE", "weapon mapping uses the exact variant, then base, and excludes missing weapons") {
	KT1::FxDraw::KeyTable keys;
	WeaponFx weapon;
	KT1_CHECK(WeaponRecipeKey(keys, weapon) == KT1::Core::Fx::NO_KEY);

	std::copy_n("missile", sizeof("missile"), weapon.fxClass);
	std::copy_n("orbital", sizeof("orbital"), weapon.fxVariant);
	KT1_CHECK(WeaponRecipeKey(keys, weapon) == KT1::Core::Fx::NO_KEY);
	KT1::FxDraw::BuildKeys(keys, {"missile.hum.s"});
	KT1_CHECK(WeaponRecipeKey(keys, weapon) == 0);
	KT1::FxDraw::BuildKeys(keys, {"missile.hum.s", "missile.hum.s.orbital"});
	KT1_CHECK(WeaponRecipeKey(keys, weapon) == 1);

	std::copy_n("bolt", sizeof("bolt"), weapon.fxClass);
	KT1_CHECK(WeaponRecipeKey(keys, weapon) == KT1::Core::Fx::NO_KEY);
}

KT1_CASE("SHOTF-COMMANDER-GUNS", "every faction's commander gun counts as one, whatever the order of the weapon list") {
	WeaponFx gun;
	KT1_CHECK_EQ(CommanderKind(gun), -1);
	std::copy_n("cmdbolt", sizeof("cmdbolt"), gun.fxClass);
	for (int faction = 0; faction < static_cast<int>(KT1::Core::Fx::Faction::Count); ++faction) {
		gun.faction = static_cast<KT1::Core::Fx::Faction>(faction);
		gun.fxVariant[0] = 0;
		KT1_CHECK_EQ(CommanderKind(gun), 0);
		std::copy_n("charged", sizeof("charged"), gun.fxVariant);
		KT1_CHECK_EQ(CommanderKind(gun), 1);
	}
	std::copy_n("bolt", sizeof("bolt"), gun.fxClass);
	KT1_CHECK_EQ(CommanderKind(gun), -1);
}


KT1_RATE_CASE("SHOTT-PART-COVERAGE", "recipe names, unsupported parts and missing pools cannot stand in for drawable parts") {
	Rig rig(testCase.StepsPerSecond());
	ShotRecipe incomplete;
	incomplete.name = "missile.hum.s";
	KT1_CHECK(!DescribeRecipeCoverage(rig.state, incomplete, false).Any());
	incomplete.prim.on = true;
	incomplete.prim.length = 8.0f;
	incomplete.prim.radius = 1.0f;
	incomplete.muzzle = {Layer("unsupported", 2)};
	KT1_CHECK(!DescribeRecipeCoverage(rig.state, incomplete, false).Any());

	ShotRecipe r = rig.config.recipes[0];
	r.body.width = 2.0f;
	r.puffs.s0 = 1.0f;
	r.dash = r.ribbon;
	r.thread = r.ribbon;
	r.thread.look = "missing";
	r.extra_puffs = {r.puffs, r.puffs};
	r.extra_puffs[1].pool = "missing";
	r.enter_water = {Burst{}, Burst{}};
	r.enter_water[0].pool = "bubble";
	r.enter_water[0].count = 2;
	r.enter_water[0].life = 1.0f;
	r.enter_water[0].s0 = 1.0f;
	r.impact.on = true;
	r.impact.stain_size = 2.0f;
	r.impact.stain_life = 1.0f;
	r.impact.waves.count = 1;
	r.impact.waves.life = 1.0f;
	r.impact.waves.s1 = 2.0f;
	RecipeCoverage parts = DescribeRecipeCoverage(rig.state, r, false);
	KT1_CHECK(parts.ribbon && parts.dash && !parts.thread && parts.body && parts.puffs);
	KT1_CHECK(parts.extraPuffs == 1 && parts.enterWater == 1);
	KT1_CHECK(parts.impact.waves && !parts.impact.stain && !parts.impact.release);
	KT1_CHECK(DescribeRecipeCoverage(rig.state, r, true).impact.stain);

	r.ribbon.w0 = r.ribbon.w1 = 0.0f;
	r.body.width = 0.0f;
	r.puffs.life = 0.0f;
	rig.state.puffs[2].slots.clear();
	parts = DescribeRecipeCoverage(rig.state, r, false);
	KT1_CHECK(!parts.ribbon && !parts.dash && !parts.body && !parts.puffs);
	KT1_CHECK(parts.enterWater == 0 && !parts.impact.Any());
}

KT1_RATE_CASE("SHOTF-SURFACE-BURSTS", "a shot bursts once where it comes up out of the water and once where it goes in, each from its own list") {
	Rig rig(testCase.StepsPerSecond());
	Burst b;
	b.pool = "bubble"; b.count = 3; b.life = 1.0f; b.s0 = 1.0f;
	rig.config.recipes[0].exit_water = {b};
	rig.config.recipes[0].puffs.pool.clear();                             // only the bursts count as puffs
	ShotSample& m = rig.Shot(0);
	m.pos.y = -5.0f;
	m.vel = m.preFrameVelocity = {0.0f, 4.0f, 0.0f};
	const auto run = [&](int steps) {
		for (int k = 0; k < steps; ++k) { rig.Step(1); rig.samples[0].pos.y += rig.samples[0].vel.y; }
	};
	run(1);
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.puffs), 0);             // under water: nothing yet
	const uint32_t before = rig.state.stats.puffs;
	run(4);
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.puffs - before), 3);    // it came up: one burst
	rig.samples[0].vel = rig.samples[0].preFrameVelocity = {0.0f, -4.0f, 0.0f};
	run(8);
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.puffs - before), 3);    // going in: this row names no burst for that
}

KT1_RATE_CASE("SHOTF-SURFACE-LAYERS", "the textured layers of a crossing are drawn once each way, each from its own list, on the surface") {
	Rig rig(testCase.StepsPerSecond());
	PoolLayer up;
	up.code = "up"; up.file = "a"; up.births = {{0.0f, 2}, {0.1f, 3}};
	up.life[0] = up.life[1] = up.size0[0] = up.size0[1] = 1.0f;
	PoolLayer in = up;
	in.code = "in"; in.births = {{0.0f, 7}};
	rig.config.recipes[0].exit_layers = {up};
	rig.config.recipes[0].enter_layers = {in};
	InitFollower(rig.state, rig.config, 1024);
	ShotSample& m = rig.Shot(0);
	m.pos.y = -5.0f;
	m.vel = m.preFrameVelocity = {0.0f, 4.0f, 0.0f};
	const auto run = [&](int steps) {
		for (int k = 0; k < steps; ++k) { rig.Step(1); rig.samples[0].pos.y += rig.samples[0].vel.y; }
	};
	run(1);
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.pfxWater), 0);
	run(4);
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.pfxWater), 5);
	rig.samples[0].vel = rig.samples[0].preFrameVelocity = {0.0f, -4.0f, 0.0f};
	run(8);
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.pfxWater), 12);
}

KT1_RATE_CASE("SHOTT-TRANSPARENT-PARTS", "authored transparent strips and analytic streams keep their coverage with real pools") {
	Rig rig(testCase.StepsPerSecond());
	ShotRecipe recipe = rig.config.recipes[0];
	recipe.ribbon.rgba[3] = recipe.puffs.rgba[3] = 0.0f;
	recipe.puffs.s0 = 1.0f;
	RecipeCoverage coverage = DescribeRecipeCoverage(rig.state, recipe, false);
	KT1_CHECK(coverage.ribbon && coverage.puffs);
	recipe.ribbon.look = "absent";
	recipe.puffs.pool.clear();
	coverage = DescribeRecipeCoverage(rig.state, recipe, false);
	KT1_CHECK(!coverage.ribbon && !coverage.puffs);
}

KT1_RATE_CASE("SHOTT-WATER-HITS", "a pooled hit picks its water or underwater set by the surface, a quarter size under it") {
	using namespace KT1::ShotFollower::Parts;
	KT1_CHECK(SurfaceAt(10.0f, 0.0f, 0.0f) == HitSurface::Land);
	KT1_CHECK(SurfaceAt(0.0f, -20.0f, 0.0f) == HitSurface::Water);
	KT1_CHECK(SurfaceAt(-5.0f, -20.0f, 0.0f) == HitSurface::Underwater);

	Rig rig(testCase.StepsPerSecond());
	ShotRecipe& r = rig.config.recipes[1];
	PoolLayer splash = r.land.front();
	splash.code = "splash";
	splash.births = {{0.0f, 3}};
	PoolLayer under = splash;
	under.code = "under";
	under.births = {{0.0f, 2}};
	r.water = {splash};
	r.underwater = {under};
	InitFollower(rig.state, rig.config, 1024);
	rig.Shot(1);
	rig.Shot(1);
	rig.Shot(1);
	rig.Step();

	rig.world.waterLevel = 100.0f;   // the shot ends on the water plane over a lower ground
	rig.End(1);
	KT1_CHECK(rig.state.stats.pfxWater == 3 && rig.state.stats.pfxLand == 0 && rig.state.stats.pfxUnderwater == 0);
	rig.world.waterLevel = 300.0f;   // well under it
	rig.End(2);
	KT1_CHECK(rig.state.stats.pfxUnderwater == 2 && rig.state.stats.pfxWater == 3);
	const auto* pool = rig.Layers("under");
	KT1_CHECK(pool != nullptr && Near(pool->slots[0].shape[0], splash.size0[0] * UNDERWATER_SCALE));
	KT1_CHECK(Near(rig.Layers("splash")->slots[0].shape[0], splash.size0[0]));

	r.underwater.clear();   // an empty set falls back to the land set
	rig.End(3);
	KT1_CHECK(rig.state.stats.pfxUnderwater == 2 && rig.state.stats.pfxLand > 0);
}

KT1_RATE_CASE("SHOTT-AIR-END", "a pooled shot that ends in mid-air shows its air set, or nothing where that set is a layer without births; without one, the land set") {
	using KT1::Core::Projectiles::EndCause;
	using namespace KT1::ShotFollower::Parts;
	KT1_CHECK(!EndsInAir(EndCause::Unknown, 2.0f, 0.0f, -100.0f, 2.0f) && EndsInAir(EndCause::Unknown, 6.0f, 0.0f, -100.0f, 2.0f));
	KT1_CHECK(!EndsInAir(EndCause::Unknown, 2.0f, -50.0f, 0.0f, 2.0f) && EndsInAir(EndCause::Unknown, 30.0f, -50.0f, 0.0f, 2.0f));   // over the water plane, not the sea bed

	Rig rig(testCase.StepsPerSecond());
	ShotRecipe& r = rig.config.recipes[1];
	PoolLayer puff = r.land.front();
	puff.code = "airpuff";
	puff.births = {{0.0f, 3}};
	r.air = {puff};
	InitFollower(rig.state, rig.config, 1024);
	for (int n = 0; n < 4; ++n) rig.Shot(1);
	rig.Step();

	rig.End(1);   // 100 elmos up
	KT1_CHECK(rig.state.stats.pfxAir == 3 && rig.state.stats.pfxLand == 0);
	rig.world.waterLevel = 100.0f;   // on the water plane: no mid-air end
	rig.End(2);
	KT1_CHECK(rig.state.stats.pfxAir == 3 && rig.state.stats.pfxLand > 0);
	rig.world.waterLevel = -1000.0f;
	const auto land = rig.state.stats.pfxLand;
	r.air.front().births.clear();   // the look shows nothing there
	rig.End(3);
	KT1_CHECK(rig.state.stats.pfxAir == 3 && rig.state.stats.pfxLand == land);
	r.air.clear();   // no air set: as before
	rig.End(4);
	KT1_CHECK(rig.state.stats.pfxAir == 3 && rig.state.stats.pfxLand > land);
}

KT1_RATE_CASE("SHOTT-AIR-END-CAUSE", "a pooled shot that runs out just over the ground or the water shows its air set; one that met the ground never does") {
	using namespace KT1::ShotFollower::Parts;
	using KT1::Core::Projectiles::EndCause;
	for (const EndCause cause : {EndCause::InPlace, EndCause::ShotDown, EndCause::Removed}) {
		KT1_CHECK(EndsInAir(cause, 0.0f, 0.0f, -100.0f, 2.0f));
		KT1_CHECK(EndsInAir(cause, 1.0f, -50.0f, 0.0f, 2.0f) && !EndsInAir(cause, -5.0f, -50.0f, 0.0f, 2.0f));
	}
	KT1_CHECK(!EndsInAir(EndCause::Surface, 500.0f, 0.0f, -100.0f, 2.0f));

	Rig rig(testCase.StepsPerSecond());
	ShotRecipe& r = rig.config.recipes[1];
	PoolLayer puff = r.land.front();
	puff.code = "airpuff";
	puff.births = {{0.0f, 3}};
	r.air = {puff};
	InitFollower(rig.state, rig.config, 1024);
	for (int n = 0; n < 3; ++n) rig.Shot(1);
	rig.Step();
	rig.End(1, false, EndCause::Surface);
	KT1_CHECK(rig.state.stats.pfxAir == 0 && rig.state.stats.pfxLand > 0);
	const auto land = rig.state.stats.pfxLand;
	rig.world.waterLevel = 100.0f;   // right on the water plane, where the height alone tells of no mid-air end
	rig.End(2, false, EndCause::InPlace);
	KT1_CHECK(rig.state.stats.pfxAir == 3 && rig.state.stats.pfxLand == land);
	r.air.clear();   // no air set: as before
	rig.End(3, false, EndCause::InPlace);
	KT1_CHECK(rig.state.stats.pfxAir == 3 && rig.state.stats.pfxLand > land);
}
