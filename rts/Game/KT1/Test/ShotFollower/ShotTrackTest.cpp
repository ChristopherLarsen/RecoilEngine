/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Engine-free tests of the shot follower's steps (Lua-free D05): Draw/ShotFollower/ShotTrack, the ribbon and body
// pools it writes into (Draw/FxCommon/FxShapes) and the projectile dot rules, at 30 and 10 steps per second.

#include "../KT1Test.h"

#include "Game/KT1/Core/DrawHost/UnitSphere.h"
#include "Game/KT1/Draw/ShotFollower/ShotPrimState.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Draw/ShotFollower/PrjDot.h"
#include "Game/KT1/Draw/ShotFollower/ShotOwnership.h"
#include "Game/KT1/Draw/ShotFollower/ShotTrack.h"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace KT1::ShotFollower;
using KT1::Core::Rate;
using KT1::Core::Fx::ShotEnd;
using KT1::Core::Fx::ShotSample;
using KT1::Core::Fx::WeaponFx;
using KT1::Test::AllocationCount;

namespace {
bool Near(float a, float b, float eps = 0.01f) { return std::fabs(a - b) <= eps; }

float Flat(void*, float, float) { return 0.0f; }
bool Never(void*, int32_t) { return false; }
bool OwnerThere(void*, int32_t, const Vec3&, float) { return true; }
bool UnitThere(void* ctx, const Vec3&, float) { return *static_cast<bool*>(ctx); }

PoolLayer Layer(const char* code, int count) {
	PoolLayer l;
	l.code = code;
	l.births = {{0.0f, count}};
	l.life[0] = l.life[1] = 1.0f;
	l.size0[0] = l.size0[1] = 2.0f;
	return l;
}

// recipe 0: a missile with a ribbon, puffs and a capsule; 1: a pooled look; 2: an energy shot with a hit and a stain
FollowerConfig Config() {
	FollowerConfig c;
	ShotRecipe missile;
	missile.name = "missile";
	missile.priority = 1;
	missile.missile = true;
	missile.ribbon.on = true;
	missile.ribbon.look = "smoke";
	missile.ribbon.w0 = 1.0f;
	missile.ribbon.w1 = 3.0f;
	missile.ribbon.life = 0.4f;
	missile.puffs.pool = "smoke";
	missile.puffs.every_s = 0.2f;
	missile.puffs.life = 0.6f;
	missile.body.on = true;
	missile.body.look = "capsule";
	missile.body.length = 10.0f;
	missile.glow_radius = 20.0f;
	missile.glow_amount = 0.5f;
	ShotRecipe bolt;
	bolt.name = "bolt";
	bolt.muzzle = {Layer("flash", 3)};
	bolt.land = {Layer("dirt", 5)};
	bolt.unit_hit = {Layer("hit", 2)};
	bolt.fragments = {Layer("frag", 4)};
	ShotRecipe energy;
	energy.name = "energy";
	energy.family = true;
	energy.impact.on = true;
	energy.impact.implode = true;
	energy.impact.implosion.count = 6;
	energy.impact.implosion.radius = 10.0f;
	energy.impact.implosion.life = 0.3f;
	energy.impact.release.count = 4;
	energy.impact.release.life = 0.5f;
	energy.impact.release.speed = 20.0f;
	energy.impact.waves.count = 2;
	energy.impact.waves.life = 0.5f;
	energy.impact.stain_size = 12.0f;
	energy.impact.stain_life = 5.0f;
	c.recipes = {missile, bolt, energy};
	c.track.scan_max = 512;
	c.track.stains_max = 2;
	return c;
}

struct Rig {
	FollowerConfig config = Config();
	KT1::FxDraw::RosterConfig roster;
	FollowerState state;
	std::vector<WeaponFx> weapons = std::vector<WeaponFx>(3);
	std::vector<const WeaponFx*> weaponPointers;
	std::vector<ShotSample> samples;
	std::vector<ShotIn> shots;
	bool unit = false;
	FollowWorld world;
	int step = 0;
	Plan::Setting setting = Plan::Setting::Full;
	float scale = 1.0f;
	Vec3 camera{0.0f, 500.0f, 0.0f};

	explicit Rig(int sps) {
		Rate::SetStepsPerSecond(sps);
		for (size_t i = 0; i < weapons.size(); ++i) {
			weapons[i].look = static_cast<KT1::Core::Fx::RosterKey>(i);
			weaponPointers.push_back(&weapons[i]);
		}
		world = {&unit, &Flat, &Never, &OwnerThere, &UnitThere};
		samples.reserve(512);
		shots.reserve(512);
		InitFollower(state, config, 1024);
	}
	FollowIn In() {
		FollowIn in{config, roster};
		in.step = step;
		in.simNow = static_cast<float>(step) * Rate::StepSeconds();
		in.scale = scale;
		in.setting = setting;
		in.camera = camera;
		in.forward = {0.0f, -1.0f, 0.0f};
		return in;
	}
	// a level shot of weapon `def` flying along x at 300 elmos per second, 100 up
	ShotSample& Shot(int32_t def) {
		ShotSample m;
		m.weaponDef = def;
		m.owner = 7;
		m.ownerAllyTeam = 0;
		m.pos = {0.0f, 100.0f, 0.0f};
		m.vel = m.preFrameVelocity = {300.0f * Rate::StepSeconds(), 0.0f, 0.0f};
		samples.push_back(m);
		return samples.back();
	}
	// one step with the first `n` samples (ids 1..n), which then move on
	void Step(int n = -1, bool keepPreFramePos = false) {
		if (n < 0) n = static_cast<int>(samples.size());
		shots.clear();
		for (int i = 0; i < n; ++i) {
			ShotSample& shot = samples[i];
			if (!keepPreFramePos) {
				shot.preFramePos = {shot.pos.x - shot.vel.x, shot.pos.y - shot.vel.y, shot.pos.z - shot.vel.z};
				shot.preFrameVelocity = shot.vel;
			}
			shots.push_back({i + 1, &shot});
		}
		FollowStep(state, In(), shots, weaponPointers, world);
		for (int i = 0; i < n; ++i) samples[i].pos.x += samples[i].vel.x;
		++step;
	}
	float HeadTime(float offset) const {
		return (static_cast<float>(step - 1) + offset) * Rate::StepSeconds();
	}
	void Heads(float offset = 0.0f) { RebuildRibbonHeads(state, config, offset, HeadTime(offset)); }
	// the end event carries the place the shot ended: one step on from the last sample
	void End(int32_t projectile) {
		ShotEnd end;
		end.projectile = projectile;
		end.owner = 7;
		end.vel = samples[projectile - 1].vel;
		end.pos = samples[projectile - 1].pos;
		EndShot(state, In(), end, world);
	}
	NamedRibbons* Ribbons(const char* look) {
		for (NamedRibbons& n : state.ribbons)
			if (n.look == look) return &n;
		return nullptr;
	}
	KT1::FxDraw::ParticlePool* Layers(const char* code) {
		for (LayerPool& p : state.layers)
			if (p.code == code) return &p.pool;
		return nullptr;
	}
};
} // namespace

KT1_CASE("SHOTT-SHAPES", "ribbon pools are rings; instance lists refuse past their size") {
	using namespace KT1::FxDraw;
	RibbonPool pool;
	RibbonPoolConfig config;
	config.max = 3;
	InitRibbons(pool, config);
	for (int i = 0; i < 5; ++i)
		AddSegment(pool, {{static_cast<float>(i), 0, 0}, 1.0f}, {{0, 0, 0}, 2.0f}, {1.0f, 2.0f, 0.5f, {}}, 4.0f);
	KT1_CHECK_EQ(pool.used, 3);
	KT1_CHECK_EQ(pool.next, 2);
	KT1_CHECK(pool.slots[0].p0t[0] == 3.0f && pool.slots[1].p0t[0] == 4.0f && pool.slots[2].p0t[0] == 2.0f);
	KT1_CHECK(Near(pool.lastEnd, 2.5f) && pool.dirtyLo == 0 && pool.dirtyHi == 3);
	SetRibbonContinued(pool, 1, true);    // this write was overwritten, its successor retains its cap
	KT1_CHECK_EQ(pool.slots[0].continued, 0.0f);
	SetRibbonContinued(pool, 4, true);
	KT1_CHECK_EQ(pool.slots[0].continued, 1.0f);
	ClearRibbons(pool);
	KT1_CHECK(pool.used == 0 && pool.next == 0 && pool.lastEnd == 0.0f);
	const RibbonWrite afterClear = AddSegment(pool, {{0, 0, 0}, 2.0f}, {{1, 0, 0}, 3.0f}, {}, 0.0f);
	SetRibbonContinued(pool, 4, true);
	KT1_CHECK_EQ(pool.slots[0].continued, 0.0f);
	SetRibbonContinued(pool, afterClear, true);
	KT1_CHECK_EQ(pool.slots[0].continued, 1.0f);
	InstanceList<BodyInstance> bodies;
	InitBodies(bodies, 1);
	KT1_CHECK(AddBody(bodies, {}));
	KT1_CHECK(!AddBody(bodies, {}));
}

KT1_RATE_CASE("SHOTT-POINT", "a shot's point is where the engine draws it as the step begins: one velocity behind the sample") {
	Rig rig(testCase.StepsPerSecond());
	const float step = rig.Shot(0).vel.x;
	rig.Step();
	KT1_CHECK_EQ(static_cast<int>(rig.state.bodies[0].items.size()), 1);
	KT1_CHECK(Near(rig.state.bodies[0].items[0].posLen[0], 3.5f - step));     // the capsule leads by 0.35 of its 10
}

KT1_CASE("SHOTT-PRJDOT", "projectile dots as prjdot.lua") {
	PrjDotConfig c;
	KT1_CHECK(!PrjDotOn(c, 139.0f) && PrjDotOn(c, 140.0f));
	const float camera[3] = {0.0f, 800.0f, 0.0f}, focus[3] = {0.0f, 0.0f, 600.0f};
	KT1_CHECK(Near(PrjDotZoom(c, camera, focus), 125.0f));
	float out[4];
	const float team[3] = {0.1f, 0.2f, 0.3f};
	PrjDotColour(c, team, out);
	KT1_CHECK(Near(out[0], 1.0f) && Near(out[1], 0.85f));
	c.force_yellow = false;
	PrjDotColour(c, team, out);
	KT1_CHECK(Near(out[0], 0.1f) && Near(out[3], 1.0f));
	c.weapons = {{"nuke", 6.0f, "star"}};
	c.icons = {{"star", 2}};
	KT1_CHECK(Near(PrjDotPixels(c, -1.0f, "gun"), 2.0f) && Near(PrjDotPixels(c, 2.0f, "nuke"), 12.0f));
	KT1_CHECK(Near(PrjIconPixels(c, 0.5f), 8.0f));
	KT1_CHECK(PrjDotIconOf(c, "nuke") != nullptr && PrjDotIconOf(c, "gun") == nullptr);
	c.icons_on = false;
	KT1_CHECK(PrjDotIconOf(c, "nuke") == nullptr);
	KT1_CHECK(Near(PrjDotGlow(c, 0.0f), 0.11f) && Near(PrjDotGlow(c, 0.625f), 0.2f));
	c.glow_on = false;
	KT1_CHECK(PrjDotGlow(c, 1.0f) == 0.0f);
}

KT1_RATE_CASE("SHOTT-FOLLOW", "a followed missile lays joined ribbon segments, puffs, a body and a glow") {
	Rig rig(testCase.StepsPerSecond());
	rig.Shot(0);
	const int steps = testCase.StepsPerSecond();     // one second
	for (int i = 0; i < steps; ++i) rig.Step();
	const NamedRibbons* smoke = rig.Ribbons("smoke");
	KT1_CHECK(smoke != nullptr && smoke->core.used > 0);
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.segments), smoke->core.used);
	for (int i = 1; i < smoke->core.used; ++i) KT1_CHECK(smoke->core.slots[i].p0t[0] == smoke->core.slots[i - 1].p1t[0]);
	KT1_CHECK(smoke->core.slots[0].p0t[0] == -rig.samples[0].vel.x);     // one velocity behind the first sample
	rig.Heads();
	KT1_CHECK_EQ(smoke->head.used, 1);
	KT1_CHECK(Near(static_cast<float>(rig.state.stats.puffs), 5.0f, 1.0f));     // one every 0.2 s
	KT1_CHECK_EQ(static_cast<int>(rig.state.bodies[0].items.size()), 1);
	KT1_CHECK(Near(rig.state.bodies[0].items[0].posLen[3], 10.0f));
	KT1_CHECK_EQ(static_cast<int>(rig.state.glows.size()), 1);
	// gone: the closing stretch reaches one step on
	const int used = smoke->core.used;
	const float last = rig.samples[0].pos.x - rig.samples[0].vel.x;
	rig.End(1);
	KT1_CHECK_EQ(smoke->core.used, used + 1);
	KT1_CHECK(Near(smoke->core.slots[used].p1t[0], last + rig.samples[0].vel.x));
	KT1_CHECK_EQ(rig.state.tracks.shots.Size(), 0);
}

KT1_RATE_CASE("SHOTT-HEAD-OFFSET", "draw-time bounce interpolation joins history, transfers the taper, and leaves step emission alone") {
	Rig rig(testCase.StepsPerSecond());
	for (RibbonPart* part : {&rig.config.recipes[0].dash, &rig.config.recipes[0].thread}) {
		part->on = true;
		part->look = "hot";
		part->life = 0.2f;
	}
	rig.config.recipes[0].ribbon.waver_amp = 0.2f;
	rig.config.recipes[0].ribbon.waver_hz = 1.0f;
	const Vec3 velocity{8.0f, 2.0f, -4.0f};
	const Vec3 displacement{4.0f, -1.0f, 2.0f};    // a bounce: end velocity is not motion over the sampled interval
	ShotSample& shot = rig.Shot(0);
	shot.vel = velocity;
	for (int i = 0; i < testCase.StepsPerSecond(); ++i) {
		shot.preFramePos = {shot.pos.x - displacement.x, shot.pos.y - displacement.y, shot.pos.z - displacement.z};
		rig.Step(1, true);
	}
	const NamedRibbons* smoke = rig.Ribbons("smoke");
	const NamedRibbons* hot = rig.Ribbons("hot");
	KT1_CHECK(smoke->head.used == 0 && hot->head.used == 0);
	KT1_CHECK(smoke->core.used > 0 && hot->core.used > 0 && rig.state.puffs[0].added > 0);
	const int smokeSegments = smoke->core.used, hotSegments = hot->core.used;
	const uint32_t segments = rig.state.stats.segments;
	const auto puffs = rig.state.puffs[0].added;
	const ShotTracks& tracks = rig.state.tracks;
	const auto slot = tracks.shots.SlotOf(1);
	const Vec3 start = tracks.prevPos[slot], sampled = tracks.pos[slot];
	KT1_CHECK(start.x == shot.preFramePos.x && start.y == shot.preFramePos.y && start.z == shot.preFramePos.z);
	KT1_CHECK(sampled.x == start.x + displacement.x - velocity.x);  // keep the existing step input to effects
	const float laidAt = tracks.prevTime[slot], laidLength = tracks.u[slot];
	const float firstCoreEnd = smoke->core.slots[0].p1t[0];
	const long long allocations = AllocationCount();
	for (const float offset : {0.0f, 0.25f, 0.75f, 0.25f, 1.0f, 0.0f}) {
		rig.Heads(offset);
		KT1_CHECK(smoke->head.used == 1 && smoke->head.next == 1);
		KT1_CHECK(hot->head.used == 2 && hot->head.next == 2);
		for (const NamedRibbons* pool : {smoke, hot}) {
			const int first = pool->core.used - pool->head.used;
			for (int i = 0; i < pool->head.used; ++i) {
				const auto& head = pool->head.slots[i];
				const auto& history = pool->core.slots[first + i];
				KT1_CHECK(head.p0t[0] == history.p1t[0] && head.p0t[1] == history.p1t[1] && head.p0t[2] == history.p1t[2]
					&& head.p0t[3] == history.p1t[3] && head.p0t[3] == laidAt);
				KT1_CHECK(head.p1t[0] == start.x + displacement.x * offset
					&& head.p1t[1] == start.y + displacement.y * offset && head.p1t[2] == start.z + displacement.z * offset);
				KT1_CHECK(head.p1t[3] == rig.HeadTime(offset) && head.shape[3] == laidLength);
				KT1_CHECK_EQ(history.continued, offset > 0.0f ? 1.0f : 0.0f);
				KT1_CHECK_EQ(head.shape[0], history.shape[0]);  // changing waver cannot produce a width step at the join
			}
			KT1_CHECK_EQ(pool->core.slots[first - 1].continued, 0.0f);
		}
		KT1_CHECK(smoke->core.used == smokeSegments && hot->core.used == hotSegments);
		KT1_CHECK(rig.state.stats.segments == segments && rig.state.puffs[0].added == puffs);
		KT1_CHECK(smoke->core.slots[0].p1t[0] == firstCoreEnd && tracks.pos[slot].x == sampled.x && tracks.u[slot] == laidLength);
	}
	KT1_CHECK_EQ(AllocationCount(), allocations);

	rig.End(1);
	const int withClosingSegment = smoke->core.used;
	KT1_CHECK_EQ(withClosingSegment, smokeSegments + 1);
	rig.Heads(0.5f);   // an end can remove the track before the cached plan is rebuilt
	KT1_CHECK(smoke->head.used == 0 && hot->head.used == 0);
	KT1_CHECK_EQ(smoke->core.used, withClosingSegment);
}

KT1_RATE_CASE("SHOTT-HEAD-RING", "only the head that survives ring wrap takes over its own history cap") {
	Rig rig(testCase.StepsPerSecond());
	rig.config.track.bodies_max = 1;   // one head per look
	InitFollower(rig.state, rig.config, 1024);
	rig.Shot(0);
	rig.Shot(0).pos.z = 20.0f;
	for (int i = 0; i < testCase.StepsPerSecond(); ++i) rig.Step();
	const NamedRibbons* smoke = rig.Ribbons("smoke");
	const int newest = smoke->core.used - 1;
	rig.Heads(0.5f);
	KT1_CHECK(smoke->head.used == 1 && smoke->head.slots[0].p0t[2] == 20.0f);
	KT1_CHECK(smoke->core.slots[newest].continued == 1.0f && smoke->core.slots[newest - 1].continued == 0.0f);
	rig.Heads();
	KT1_CHECK(smoke->core.slots[newest].continued == 0.0f && smoke->core.slots[newest - 1].continued == 0.0f);
}

KT1_RATE_CASE("SHOTT-FOG", "an enemy shot is followed only in sight, and starts anew when it returns") {
	Rig rig(testCase.StepsPerSecond());
	ShotSample& m = rig.Shot(0);
	m.ownerAllyTeam = 1;
	rig.Step();
	KT1_CHECK_EQ(rig.state.tracks.shots.Size(), 0);
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.fogged), 1);
	m.seen = 1u;     // ally team 0 sees it
	rig.Step();
	KT1_CHECK_EQ(rig.state.tracks.shots.Size(), 1);
	m.seen = 0u;
	for (int i = 0; i < testCase.StepsPerSecond(); ++i) rig.Step();
	KT1_CHECK_EQ(rig.state.tracks.shots.Size(), 0);
}

KT1_RATE_CASE("SHOTT-GONE", "a shot absent from a step is kept for its end one step, then dropped") {
	Rig rig(testCase.StepsPerSecond());
	rig.Shot(0);
	rig.Shot(0);
	rig.Step();
	KT1_CHECK_EQ(rig.state.tracks.shots.Size(), 2);
	rig.Step(0);
	KT1_CHECK_EQ(rig.state.tracks.shots.Size(), 2);
	KT1_CHECK_EQ(rig.state.bodies[0].items.size() <= 2, true);
	rig.End(1);
	KT1_CHECK_EQ(rig.state.tracks.shots.Size(), 1);
	rig.Step(0);
	KT1_CHECK_EQ(rig.state.tracks.shots.Size(), 0);
}

KT1_RATE_CASE("SHOTT-CAP", "over the caps the nearest shots keep their ribbons; effects off draws bodies only") {
	Rig rig(testCase.StepsPerSecond());
	rig.config.plan.caps[1].ribbons = 2;
	for (int i = 0; i < 4; ++i) rig.Shot(0).pos.z = static_cast<float>(300 * i);
	rig.Step();
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.ribbons), 2);
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.capped), 2);
	rig.Heads();
	KT1_CHECK_EQ(rig.Ribbons("smoke")->head.used, 2);
	rig.scale = 0.0f;
	rig.state.bodies[0].items.clear();
	for (int i = 0; i < testCase.StepsPerSecond(); ++i) rig.Step();
	rig.Heads();
	KT1_CHECK_EQ(rig.Ribbons("smoke")->head.used, 0);
	KT1_CHECK_EQ(static_cast<int>(rig.state.bodies[0].items.size()), 4);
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
	KT1_CHECK(!rig.Layers("MUZ-1")->config.premul && rig.Layers("MUZ-1")->config.look == "smoke");
	KT1_CHECK(rig.Layers("FRAG")->config.premul && rig.Layers("FRAG")->config.look == "spark" && rig.Layers("FRAG")->config.grid_rows == 4);

	// TEST-ONLY: the rig's shot is faster than the authored pack. Puffs must scale count and shorten life.
	rig.camera.y = 100.0f + 239.0f;
	rig.Shot(1);
	rig.Shot(1);
	rig.Step();
	const float lifeFactor = r.puffs.pack_speed / 300.0f;
	const int oneStep = static_cast<int>(r.puffs.rate * Rate::StepSeconds() / lifeFactor);
	const auto* stream = rig.Layers("TRL-1");
	KT1_CHECK(rig.state.stats.pfxTrail == 2u * oneStep);
	KT1_CHECK(stream->slots[0].velLife[3] < r.puffs.life && stream->slots[0].velLife[3] > 0.0f);
	KT1_CHECK(Near(stream->slots[0].posBirth[0] - stream->slots[1].posBirth[0], rig.samples[0].vel.x / oneStep));
	rig.Step();
	const int twoSteps = static_cast<int>(2.0f * r.puffs.rate * Rate::StepSeconds() / lifeFactor);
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

KT1_RATE_CASE("SHOTT-IMPACT", "an energy hit implodes, releases and stains; at most stains_max stains live") {
	Rig rig(testCase.StepsPerSecond());
	for (int i = 0; i < 3; ++i) rig.Shot(2).pos.y = 5.0f;
	rig.world.groundHeight = [](void*, float, float) { return 1.0f; };
	rig.Step();
	rig.End(1);
	KT1_CHECK_EQ(static_cast<int>(rig.state.puffs[1].added), 10);     // 6 falling in, 4 released
	KT1_CHECK_EQ(static_cast<int>(rig.state.puffs[2].added), 3);      // the release ring and 2 waves
	rig.End(2);
	rig.End(3);
	KT1_CHECK_EQ(static_cast<int>(rig.state.stats.impacts), 3);
	const float now = rig.In().simNow;
	int live = 0;
	for (const Stain& s : rig.state.stains) live += s.until > now ? 1 : 0;
	KT1_CHECK_EQ(live, 2);
	ExpireStains(rig.state, now);
	KT1_CHECK_EQ(static_cast<int>(rig.state.stains.size()), 2);
	ExpireStains(rig.state, now + 10.0f);
	KT1_CHECK(rig.state.stains.empty());
}

KT1_RATE_CASE("SHOTT-STEADY", "steady steps allocate nothing") {
	Rig rig(testCase.StepsPerSecond());
	for (int i = 0; i < 100; ++i) rig.Shot(i % 3).pos.z = static_cast<float>(10 * i);
	for (int i = 0; i < 3; ++i) rig.Step();
	const long long before = AllocationCount();
	for (int i = 0; i < 20; ++i) rig.Step();
	rig.End(1);
	rig.Step(50);
	rig.Step(50);
	KT1_CHECK_EQ(AllocationCount(), before);
}

KT1_CASE("SHOTF-DRAW-OWNERSHIP", "readiness and successful world draws follow the current draw frame") {
	DrawOwnership owner;
	const uint32_t firstFrame = 11;
	KT1_CHECK(!owner.Ready(firstFrame, true, true, true, 1));
	owner.settledFrame = firstFrame;
	KT1_CHECK(!owner.Ready(firstFrame, true, true, true, 0));
	KT1_CHECK(!owner.Ready(firstFrame, true, true, false, 1));
	KT1_CHECK(!owner.Ready(firstFrame, true, false, true, 1));
	KT1_CHECK(owner.Ready(firstFrame, true, true, true, 1));
	KT1_CHECK(!owner.InWorld(firstFrame));
	KT1_CHECK(!owner.DidDraw(firstFrame) && owner.HasUndrawnPlan());

	FollowerState fallback;
	fallback.stains.push_back({{}, 4.0f, 1.0f, -1});
	fallback.stains.push_back({{}, 4.0f, 1.0f, 7});
	DiscardPendingStains(fallback);
	KT1_CHECK(fallback.stains.size() == 1 && fallback.stains[0].decal == 7);

	owner.worldFrame = firstFrame;
	KT1_CHECK(owner.InWorld(firstFrame) && !owner.DidDraw(firstFrame));
	owner.drawnFrame = firstFrame;
	KT1_CHECK(owner.DidDraw(firstFrame) && !owner.HasUndrawnPlan());
	KT1_CHECK_MSG(!owner.Ready(firstFrame, false, true, true, 1), "capture flips the rule off after Genesis");
	KT1_CHECK_MSG(owner.Settled(firstFrame), "standalone defers until the final world draw decision");
	KT1_CHECK_MSG(owner.DidDraw(firstFrame), "a later flip or reload does not transfer a submitted pass");
	owner.settledFrame = 0;
	KT1_CHECK_MSG(owner.DidDraw(firstFrame), "accepted reload invalidates readiness only");

	const uint32_t nextFrame = firstFrame + 1;
	KT1_CHECK_MSG(!owner.Ready(nextFrame, true, true, true, 1), "capture enables it before the host has settled");
	KT1_CHECK(!owner.InWorld(nextFrame) && !owner.DidDraw(nextFrame));
	owner.settledFrame = nextFrame;
	KT1_CHECK(owner.Ready(nextFrame, true, true, true, 1));
	KT1_CHECK(!owner.DidDraw(nextFrame) && owner.HasUndrawnPlan());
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

KT1_CASE("SHOTT-PRIM-MESH", "the shared slug is an eight-sided hull, pointed nose and shaded flat tail") {
	const PrimMesh mesh = MakePrimMesh();
	KT1_CHECK_EQ(static_cast<int>(mesh.size() / PRIM_VERTEX_FLOATS), 96);
	for (int side = 0; side < PRIM_SIDES; ++side) {
		const float* v = mesh.data() + side * PRIM_VERTICES_PER_SIDE * PRIM_VERTEX_FLOATS;
		KT1_CHECK(Near(v[2], -0.5f) && Near(v[10], 0.2f));     // tail and shoulder of the first triangle
		KT1_CHECK(Near(v[34], 0.5f) && v[32] == 0.0f && v[33] == 0.0f);    // nose point
		KT1_CHECK(Near(v[38], -0.5f) && Near(v[39], 0.6f));    // flat tail and its shade
	}
	KT1_CHECK(mesh[3] > mesh[4 * PRIM_VERTICES_PER_SIDE * PRIM_VERTEX_FLOATS + 3]);
}

KT1_RATE_CASE("SHOTT-PRIM-FRAME", "primitive pose uses the Lua forward sample and excludes stationary, collapsed and distant shots") {
	Rig rig(testCase.StepsPerSecond());
	ShotRecipe& recipe = rig.config.recipes[1];
	recipe.prim.on = true;
	recipe.prim.length = 3.5f;   // TEST-ONLY: the renderer consumes authored dimensions and faction colour
	recipe.prim.radius = 0.625f;
	recipe.prim.rgba[0] = 0.25f;
	recipe.prim.rgba[1] = 0.5f;
	recipe.prim.rgba[2] = 0.75f;
	rig.scale = 0.0f;          // turning off ribbon and puff production must leave the geometry available
	rig.world.ownerIcon = [](void*, int32_t owner) { return owner == 8; };
	InitFollower(rig.state, rig.config, 1024);
	KT1_CHECK(DescribeRecipeCoverage(rig.state, recipe, false).prim);

	ShotSample& moving = rig.Shot(1);
	moving.preFramePos = {2.0f, 100.0f, 4.0f};
	moving.pos = {10.0f, 100.0f, 8.0f};
	moving.preFrameVelocity = {-300.0f * Rate::StepSeconds(), 0.0f, 0.0f};
	moving.vel = {0.0f, 0.0f, 2.0f};    // a bounce changes velocity during the update
	ShotSample& still = rig.Shot(1);
	still.vel = still.preFrameVelocity = {};
	ShotSample& far = rig.Shot(1);
	far.preFramePos = {4500.0f, 100.0f, 0.0f};
	far.pos = far.preFramePos;
	ShotSample& tooFar = rig.Shot(1);
	tooFar.preFramePos = {7000.0f, 100.0f, 0.0f};
	tooFar.pos = tooFar.preFramePos;
	rig.Shot(1).owner = 8;
	rig.Step(-1, true);
	RebuildPrims(rig.state, rig.config, 0.0f);
	KT1_CHECK_EQ(static_cast<int>(rig.state.prims.items.size()), 2);
	if (rig.state.prims.items.empty()) return;
	const PrimInstance first = rig.state.prims.items.front();
	KT1_CHECK(Near(first.centreLength[0], 2.0f) && Near(first.centreLength[2], 4.0f)
		&& Near(first.centreLength[3], recipe.prim.length));
	KT1_CHECK(Near(first.directionRadius[0], -1.0f) && Near(first.directionRadius[3], recipe.prim.radius));
	KT1_CHECK(Near(first.colour[0], 0.25f) && Near(first.colour[1], 0.5f) && Near(first.colour[2], 0.75f));

	RebuildPrims(rig.state, rig.config, 0.75f);
	KT1_CHECK_EQ(static_cast<int>(rig.state.prims.items.size()), 2);
	KT1_CHECK(!rig.state.prims.items.empty() && Near(rig.state.prims.items.front().centreLength[0],
		2.0f - 0.75f * 300.0f * Rate::StepSeconds()) && Near(rig.state.prims.items.front().centreLength[2], 4.0f));
	KT1_CHECK(rig.state.stats.puffs == 0 && rig.state.stats.segments == 0 && rig.state.stats.prims == 0);
	rig.End(1);
	RebuildPrims(rig.state, rig.config, 1.0f);
	KT1_CHECK_EQ(static_cast<int>(rig.state.prims.items.size()), 1);

	recipe.prim.radius = 0.0f;
	KT1_CHECK(!DescribeRecipeCoverage(rig.state, recipe, false).prim);
	recipe.prim.radius = 1.0f;
	rig.state.prims.max = 0;
	KT1_CHECK(!DescribeRecipeCoverage(rig.state, recipe, false).prim);
	RebuildPrims(rig.state, rig.config, 1.0f);
	KT1_CHECK(rig.state.prims.items.empty());
}

KT1_RATE_CASE("SHOTT-PRIM-STEER", "real reads derive displacement from the carried pose and offsets extrapolate it") {
	Rig rig(testCase.StepsPerSecond());
	ShotRecipe& recipe = rig.config.recipes[1];
	recipe.prim.on = true;
	recipe.prim.length = 4.0f;    // TEST-ONLY: visibly distinct position, forward offset and nose
	recipe.prim.radius = 1.0f;
	InitFollower(rig.state, rig.config, 1024);
	ShotSample& shot = rig.Shot(1);     // id 1: even steps after adoption carry, odd steps read
	shot.preFramePos = {2.0f, 100.0f, 1.0f};
	shot.pos = {10.0f, 100.0f, 4.0f};
	shot.preFrameVelocity = {4.0f, 0.0f, 0.0f};
	shot.vel = {-9.0f, 0.0f, 0.0f};
	rig.Step(-1, true);

	const auto expect = [&](float offset, float x, float z, float dirX, float dirZ) {
		RebuildPrims(rig.state, rig.config, offset);
		KT1_CHECK_EQ(static_cast<int>(rig.state.prims.items.size()), 1);
		if (rig.state.prims.items.empty()) return;
		const PrimInstance& p = rig.state.prims.items[0];
		KT1_CHECK(Near(p.centreLength[0], x) && Near(p.centreLength[2], z));
		KT1_CHECK(Near(p.directionRadius[0], dirX) && Near(p.directionRadius[2], dirZ));
	};
	expect(0.0f, 2.0f, 1.0f, 1.0f, 0.0f);
	expect(0.75f, 5.0f, 1.0f, 1.0f, 0.0f);

	shot.preFramePos = {9.0f, 100.0f, -2.0f};
	shot.pos = {16.0f, 100.0f, 12.0f};
	shot.vel = {-9.0f, 0.0f, 0.0f};
	rig.Step(-1, true);
	const float directionLength = std::sqrt(58.0f);
	expect(0.0f, 9.0f, -2.0f, 7.0f / directionLength, -3.0f / directionLength);
	expect(0.5f, 12.5f, -3.5f, 7.0f / directionLength, -3.0f / directionLength);

	shot.preFramePos = {16.0f, 100.0f, 12.0f};
	shot.pos = {7.0f, 100.0f, 14.0f};
	shot.vel = {5.0f, 0.0f, 5.0f};
	rig.Step(-1, true);
	// The carried step ignores actual new values and advances by the previous displacement.
	expect(0.5f, 19.5f, -6.5f, 7.0f / directionLength, -3.0f / directionLength);

	shot.preFramePos = {16.0f, 100.0f, -8.0f};
	shot.pos = {22.0f, 100.0f, 17.0f};
	shot.vel = {8.0f, 0.0f, -1.0f};
	rig.Step(-1, true);
	// Displacement is the current pre-step position minus the carried position.
	expect(0.5f, 16.0f, -9.5f, 0.0f, -1.0f);

	++rig.step;      // a gap drops interpolation history, as the Lua plan does
	shot.preFramePos = {30.0f, 100.0f, 40.0f};
	shot.preFrameVelocity = {0.0f, 0.0f, 8.0f};
	shot.pos = {34.0f, 100.0f, 43.0f};
	shot.vel = {8.0f, 0.0f, 0.0f};
	rig.Step(-1, true);
	expect(0.75f, 30.0f, 46.0f, 0.0f, 1.0f);
}

KT1_CASE("SHOTT-PRIM-GL-STATE", "scoped prim state restores pre-bound objects and separate blend factors on draw and failed setup") {
	struct Device {
		PrimBindings objects{17, 23, 41};
		PrimRaster raster{false, false, true, true, 3, 5, 7, 11, 13};
		int rasterWrites = 0;
		PrimBindings ReadBindings() const { return objects; }
		PrimRaster ReadRaster() const { return raster; }
		void WriteBindings(const PrimBindings& value) { objects = value; }
		void WriteRaster(const PrimRaster& value) { raster = value; ++rasterWrites; }
	} device;
	const auto before = device.objects;
	const auto raster = device.raster;
	const auto failSetup = [&]() {
		const PreservePrimState caller(device, false);
		device.objects = {29, 0, 0};   // shader/VAO upload failed after changing foreign bindings
		return false;
	};
	KT1_CHECK(!failSetup());
	KT1_CHECK(device.objects == before && device.raster == raster && device.rasterWrites == 0);
	{
		const PreservePrimState caller(device, true);
		device.objects = {};
		device.raster = {true, true, true, false, 31, 37, 43, 37, 43};
	}
	KT1_CHECK(device.objects == before && device.raster == raster && device.rasterWrites == 1);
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

KT1_RATE_CASE("SHOTT-CAPTURE-TRAIL-HISTORY", "capture-off steps retain visible strip, wake and arc geometry for the held on frame") {
	Rig rig(testCase.StepsPerSecond());
	rig.scale = 2.0f;
	ShotRecipe& recipe = rig.config.recipes[0];
	recipe.dash = recipe.thread = recipe.ribbon;
	recipe.dash.look = "dash";
	recipe.thread.look = "thread";
	recipe.wake.on = true;
	recipe.wake.look = "wake";
	recipe.wake.life = 2.0f;
	recipe.wake.max_depth = 20.0f;
	recipe.wake.w0 = recipe.wake.w1 = 1.0f;
	recipe.family = true;
	recipe.arc.on = true;
	recipe.arc.every_s = Rate::StepSeconds();
	recipe.arc.life = 2.0f;
	recipe.arc.length = 12.0f;
	recipe.arc.pieces = 2;
	recipe.arc.w0 = recipe.arc.w1 = 1.0f;
	for (const char* name : {"dash", "thread", "wake"}) rig.config.ribbon_looks.push_back({name, {}});
	InitFollower(rig.state, rig.config, 1024);
	ShotSample& shot = rig.Shot(0);
	shot.pos.y = -5.0f;

	DrawOwnership owner;
	uint32_t frame = 1;
	for (int i = 0; i < testCase.StepsPerSecond(); ++i, ++frame) {
		KT1_CHECK(owner.BeginPlan(rig.step));
		rig.Step();
		KT1_CHECK(!owner.Ready(frame, false, true, true, 1) && !owner.DidDraw(frame));
	}
	for (const char* name : {"smoke", "dash", "thread", "wake", "hot"}) {
		const auto* pool = rig.Ribbons(name);
		KT1_CHECK(pool != nullptr && pool->core.used > 0 && pool->head.used == 0);
		const auto& written = pool->core.slots[0];
		KT1_CHECK(written.p0t[0] != written.p1t[0]);
	}
	KT1_CHECK(rig.state.stats.wake > 0 && rig.state.stats.arcs > 0);

	// Capture flips without another sim step. Only the head should change with draw offset.
	owner.settledFrame = frame;
	KT1_CHECK(owner.Ready(frame, true, true, true, 1) && !owner.BeginPlan(rig.step - 1));
	const uint32_t segments = rig.state.stats.segments;
	rig.Heads(0.25f);
	const float quarter = rig.Ribbons("smoke")->head.slots[0].p1t[0];
	rig.Heads(0.75f);
	const float threeQuarters = rig.Ribbons("smoke")->head.slots[0].p1t[0];
	KT1_CHECK(Near(threeQuarters - quarter, shot.vel.x / 2.0f));
	for (const char* name : {"smoke", "dash", "thread"}) {
		const auto* pool = rig.Ribbons(name);
		KT1_CHECK(pool->head.used == 1 && pool->core.used > 0);
		KT1_CHECK(Near(pool->head.slots[0].p1t[0], threeQuarters));
	}
	KT1_CHECK(rig.state.stats.segments == segments);
}
