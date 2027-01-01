/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Engine-free tests of the shot follower's steps (Lua-free D05): Draw/ShotFollower/ShotTrack, the ribbon and body
// pools it writes into (Draw/FxCommon/FxShapes) and the projectile dot rules, at 30 and 10 steps per second.

#include "../KT1Test.h"

#include "ShotTrackFixture.h"

#include "Game/KT1/Draw/ShotFollower/ShotPrimState.h"
#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/IconLexicon/IconMinimapState.h"
#include "Game/KT1/Draw/ShotFollower/PrjDot.h"
#include "Game/KT1/Draw/ShotFollower/ShotOwnership.h"
#include "Game/KT1/Draw/ShotFollower/ShotTrack.h"
#include "Game/KT1/Draw/WorldLooks/LookConfig.h"

#include <array>
#include <algorithm>
#include <cmath>
#include <vector>

using namespace KT1::ShotFollower;
using KT1::Core::Rate;
using KT1::Core::Fx::ShotEnd;
using KT1::Core::Fx::ShotSample;
using KT1::Core::Fx::WeaponFx;
using KT1::Test::AllocationCount;

using namespace KT1::Test::ShotTrackFixture;

KT1_RATE_CASE("SHOTT-TORPEDO-WAKE", "submerged wake joins the interpolated hull at normal quality and never joins across air") {
	Rig rig(testCase.StepsPerSecond());
	auto& recipe = rig.config.recipes[0];
	recipe.ribbon.on = false; // no main streak to supply a head
	auto& w = recipe.wake;
	w.on = true;
	w.look = "torpedo_wake";
	w.life = 0.4f;
	w.w0 = w.w1 = 0.25f;
	w.max_depth = 64.0f;
	rig.config.ribbon_looks.push_back({w.look, {}});
	InitFollower(rig.state, rig.config, 1024);
	NamedRibbons* pool = rig.Ribbons("torpedo_wake");
	using KT1::Core::Fx::WeaponType;
	rig.weapons[0].type = WeaponType::TorpedoLauncher;
	ShotSample& shot = rig.Shot(0);
	rig.Step();
	rig.Heads(0.5f);
	KT1_CHECK_EQ(pool->head.used, 0);
	shot.pos.y = -6.0f;
	for (int i = 0; i < 6; ++i) rig.Step();
	rig.Heads(0.5f);
	KT1_CHECK(pool->core.used > 0);
	KT1_CHECK_EQ(pool->head.used, 1);
	const auto& last = pool->core.slots[pool->core.used - 1];
	const auto& head = pool->head.slots[0];
	KT1_CHECK(Near(last.p1t[1], -6.0f) && Near(last.p1t[0], head.p0t[0]));
	KT1_CHECK(Near(head.p1t[0], shot.preFramePos.x + 0.5f * shot.vel.x));
	KT1_CHECK(Near(head.p1t[1], -6.0f));
	const int used = pool->core.used;
	rig.Heads(0.75f);
	KT1_CHECK_EQ(pool->core.used, used);
	KT1_CHECK_EQ(pool->head.used, 1);
	KT1_CHECK(Near(head.p1t[0], shot.preFramePos.x + 0.75f * shot.vel.x));
	shot.pos.y = 4.0f;
	shot.vel.y = 10.0f;
	rig.Step();
	rig.Heads(0.9f);
	KT1_CHECK(Near(head.p1t[1], 0.0f));
	shot.vel.y = 0.0f;
	rig.Step();
	rig.Heads(0.5f);
	KT1_CHECK_EQ(pool->head.used, 0);
	shot.pos.y = -3.0f;
	rig.Step();
	rig.Heads(0.5f);
	KT1_CHECK(Near(head.p0t[0], shot.preFramePos.x) && Near(head.shape[3], 0.0f));
	rig.scale = 0.0f;
	rig.Step();
	rig.Heads(0.5f);
	KT1_CHECK_EQ(pool->head.used, 0);
	rig.scale = 2.0f;
	rig.weapons[0].type = WeaponType::Cannon; // shared recipe
	const int prior = pool->core.used;
	for (int i = 0; i < 5; ++i) rig.Step();
	rig.Heads(0.5f);
	KT1_CHECK_EQ(pool->core.used, prior);
	KT1_CHECK_EQ(pool->head.used, 0);
}

KT1_CASE("SHOTT-SHAPES", "a full ribbon pool drops the new segment, an ended one gives its slot; instance lists refuse past their size") {
	using namespace KT1::FxDraw;
	RibbonPool pool;
	RibbonPoolConfig config;
	config.max = 3;
	InitRibbons(pool, config);
	const auto add = [&](int i, float time) {
		return AddSegment(pool, {{static_cast<float>(i), 0, 0}, 1.0f}, {{0, 0, 0}, time}, {1.0f, 2.0f, 0.5f, {}}, 4.0f);
	};
	for (int i = 0; i < 3; ++i) KT1_CHECK(add(i, 2.0f) != 0);
	// PARITY: faf-re particles/ParticleRenderBuckets.cpp:1128-1171: the living stay, what finds no room is dropped
	KT1_CHECK(add(9, 2.0f) == 0 && add(9, 2.25f) == 0 && pool.next == 0 && pool.slots[0].p0t[0] == 0.0f);
	for (int i = 3; i < 5; ++i) KT1_CHECK(add(i, 2.5f) != 0);     // the first three have ended
	KT1_CHECK_EQ(pool.used, 3);
	KT1_CHECK_EQ(pool.next, 2);
	KT1_CHECK(pool.slots[0].p0t[0] == 3.0f && pool.slots[1].p0t[0] == 4.0f && pool.slots[2].p0t[0] == 2.0f);
	KT1_CHECK(Near(pool.lastEnd, 3.0f) && pool.dirtyLo == 0 && pool.dirtyHi == 3);
	SetRibbonAhead(pool, 1, 3.0f);    // this write was overwritten, its successor retains its cap
	KT1_CHECK_EQ(pool.slots[0].ahead, 0.0f);
	SetRibbonAhead(pool, 4, 3.0f);
	KT1_CHECK_EQ(pool.slots[0].ahead, 3.0f);
	ClearRibbons(pool);
	KT1_CHECK(pool.used == 0 && pool.next == 0 && pool.lastEnd == 0.0f);
	const RibbonWrite afterClear = AddSegment(pool, {{0, 0, 0}, 2.0f}, {{1, 0, 0}, 3.0f}, {}, 0.0f);
	SetRibbonAhead(pool, 4, 3.0f);
	KT1_CHECK_EQ(pool.slots[0].ahead, 0.0f);
	SetRibbonAhead(pool, afterClear, 3.0f);
	KT1_CHECK_EQ(pool.slots[0].ahead, 3.0f);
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

KT1_RATE_CASE("SHOTT-LEAST", "a part's least size reaches its ribbon segments, and widens a thin body with the distance") {
	Rig rig(testCase.StepsPerSecond());
	auto& recipe = rig.config.recipes[0];
	recipe.ribbon.min_px = 2.0f;
	recipe.body.min_px = 4.0f;
	const float width = recipe.body.width;
	rig.Shot(0);
	rig.Step();
	rig.Step();
	NamedRibbons* pool = rig.Ribbons(recipe.ribbon.look.c_str());
	KT1_CHECK(pool != nullptr && pool->core.used > 0);
	KT1_CHECK_EQ(pool->core.slots[0].least, 2.0f);
	KT1_CHECK_EQ(rig.state.bodies[0].items[0].dirWid[3], width);     // no camera pixel given: the size stays
	rig.refPixel = 0.01f;
	for (int i = 0; i < 4; ++i) rig.Step();     // bodies are not written every step
	const auto& body = rig.state.bodies[0].items[0];
	const float away = std::sqrt(rig.state.tracks.d2[0]);
	KT1_CHECK(away > 100.0f);
	KT1_CHECK(Near(body.dirWid[3], 4.0f * 0.01f * away, 0.5f));     // it flew on a little since
	KT1_CHECK(body.posLen[3] >= body.dirWid[3]);
}

KT1_RATE_CASE("SHOTT-PRJDOT-CLOCK", "20-028: glow animation samples the fractional beat at either simulation rate") {
	const float step = 0.625f * testCase.StepsPerSecond();
	const float seconds = KT1::Looks::AnimationSeconds(static_cast<int>(step), step - std::floor(step));
	KT1_CHECK(Near(seconds, 0.625f) && Near(PrjDotGlow(PrjDotConfig{}, seconds), 0.2f));
}

KT1_CASE("SHOTT-PRJDOT-OVERVIEW", "RR-16: the overview map marks a shot where it is, by the far view's gate") {
	PrjDotConfig c;
	const float map = 4096.0f;   // elmos: 512 map units
	KT1_CHECK(PrjDotOn(c, PrjDotOverviewZoom(c, map, map, 1.0f, 1.0f)));
	KT1_CHECK(!PrjDotOn(c, PrjDotOverviewZoom(c, map, map, 1.0f, 4.2f)));   // 517 / 4.2 = 123 map units across
	KT1_CHECK(PrjDotOverviewZoom(c, map, 2.0f * map, 1.0f, 1.0f) == 1029.0f);   // the larger side, whichever it is, and the border
	KT1_CHECK(PrjDotOverviewZoom(c, 2.0f * map, map, 1.0f, 1.0f) == 1029.0f);
	KT1_CHECK(PrjDotOverviewZoom(c, map, map, 2.0f, 1.0f) == 1034.0f);          // a wide window: the depth counts by its shape
	KT1_CHECK(PrjDotOverviewZoom(c, map, map, 0.5f, 1.0f) == 517.0f);
	KT1::Core::IconLexicon::MinimapView view;
	view.w = 200.0f;
	view.h = 100.0f;
	float x = 0.0f, y = 0.0f;
	view.SetMap(map, map, 0, 1.0f, 0.5f, 0.5f);
	view.Point({1024.0f, 500.0f, 1024.0f, 0.0f}, x, y);
	KT1_CHECK(Near(x, 50.0f, 0.01f) && Near(y, 75.0f, 0.01f));   // height plays no part, north is up
	view.SetMap(map, map, 0, 2.0f, 0.25f, 0.75f);
	view.Point({1024.0f, 500.0f, 1024.0f, 0.0f}, x, y);
	KT1_CHECK(Near(x, 100.0f, 0.01f) && Near(y, 50.0f, 0.01f));   // zoomed in on it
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

// RND-006 v5 O. The gate is compared with the camera zoom (the visible width), never with the detail option: no function here
// takes the option. Whether a dot is seen in a match is the dev scene's part.
KT1_CASE("RND-006-O", "projectile markers: absent one step below the gate, present one step above, the same pixels at any zoom") {
	PrjDotConfig c;
	c.gate = 128.0f;     // PARITY (CWldSession UI_StrategicProjectileLOD); G0-DRAWZOOM r6 projectile_marker_zoom 125.5
	const float eye[3] = {0.0f, 886.8f, 0.0f}, focus[3] = {};   // the eye of a 1,024 elmo wide view at 60 degrees
	const float at = 128.0f * c.map_unit, step = 1.03f;         // DESIGN: a zoom step of 3 %
	KT1_CHECK(!PrjDotOn(c, PrjDotGateZoom(c, at / step, eye, focus)));
	KT1_CHECK(PrjDotOn(c, PrjDotGateZoom(c, at * step, eye, focus)));
	KT1_CHECK(PrjDotOn(c, PrjDotGateZoom(c, at, eye, focus)));             // the eye itself is only 110.9 map units away
	KT1_CHECK(!PrjDotOn(c, PrjDotGateZoom(c, -1.0f, eye, focus)));         // a camera without a zoom: the distance
	KT1_CHECK(Near(PrjDotPixels(c, -1.0f, "gun"), 2.0f) && Near(PrjIconPixels(c, -1.0f), 16.0f));   // no zoom goes in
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

KT1_RATE_CASE("SHOTT-PUFF-PLACES", "a stream of 30 puffs a second lays them evenly along the flight at any sim rate, none behind the muzzle") {
	Rig rig(testCase.StepsPerSecond());
	PuffStream& own = rig.config.recipes[0].puffs;
	own.every_s = 0.0333333f;
	own.life = 5.0f;
	PuffStream extra = own;
	extra.pool = "glow";
	rig.config.recipes[0].extra_puffs = {extra};
	rig.Shot(0);
	for (int i = 0; i < testCase.StepsPerSecond(); ++i) rig.Step();
	const float start = -rig.samples[0].vel.x;     // one velocity behind the first sample
	for (const int index : {0, 1}) {     // DESIGN: smoke, glow
		const auto& pool = rig.state.puffs[index];
		KT1_CHECK(pool.used >= 28 && pool.used <= 30);
		std::vector<std::pair<float, float>> laid;     // place, birth
		for (int i = 0; i < pool.used; ++i) laid.push_back({pool.slots[i].posBirth[0], pool.slots[i].posBirth[3]});
		std::sort(laid.begin(), laid.end());
		KT1_CHECK(laid.front().first >= start - 0.01f);
		for (size_t i = 1; i < laid.size(); ++i) {
			KT1_CHECK(Near(laid[i].first - laid[i - 1].first, 10.0f, 0.05f));     // 300 elmos a second
			KT1_CHECK(Near(laid[i].second - laid[i - 1].second, 1.0f / 30, 0.001f));
		}
	}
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
				KT1_CHECK(Near(history.ahead, std::hypot(displacement.x, displacement.y, displacement.z) * offset));   // how far its end is behind the tip
				KT1_CHECK_EQ(head.shape[0], history.shape[0]);  // changing waver cannot produce a width step at the join
			}
			KT1_CHECK_EQ(pool->core.slots[first - 1].ahead, 0.0f);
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

KT1_RATE_CASE("SHOTT-WAKE-HEAD-FULL", "a wake head the full head pool drops leaves the living head its join to its history") {
	Rig rig(testCase.StepsPerSecond());
	rig.config.track.bodies_max = 1;   // one head per look
	rig.config.recipes[0].ribbon.look = "torpedo_wake";   // TEST-ONLY: a ribbon head and a wake head want the one slot
	auto& w = rig.config.recipes[1].wake;
	w.on = true;
	w.look = "torpedo_wake";
	w.life = 0.4f;
	w.w0 = w.w1 = 0.25f;
	w.max_depth = 64.0f;
	rig.config.ribbon_looks.push_back({w.look, {}});
	InitFollower(rig.state, rig.config, 1024);
	rig.weapons[1].type = KT1::Core::Fx::WeaponType::TorpedoLauncher;
	rig.Shot(0);
	ShotSample& torpedo = rig.Shot(1);
	torpedo.pos.y = -6.0f;
	for (int i = 0; i < testCase.StepsPerSecond(); ++i) rig.Step();
	rig.Heads(0.5f);
	const NamedRibbons* pool = rig.Ribbons("torpedo_wake");
	KT1_CHECK_EQ(pool->head.used, 1);
	const auto& head = pool->head.slots[0];
	KT1_CHECK(head.p0t[1] == 100.0f);   // the ribbon's head was there first and stays
	int joined = 0;
	for (int i = 0; i < pool->core.used; ++i) {
		const auto& s = pool->core.slots[i];
		if (s.ahead == 0.0f) continue;
		++joined;
		KT1_CHECK(s.p1t[0] == head.p0t[0] && s.p1t[1] == head.p0t[1] && s.p1t[3] == head.p0t[3]);
	}
	KT1_CHECK_EQ(joined, 1);
}

KT1_RATE_CASE("SHOTT-HEAD-RING", "with room for one head the first keeps it and takes over its own history cap; the head without room takes none") {
	Rig rig(testCase.StepsPerSecond());
	rig.config.track.bodies_max = 1;   // one head per look
	InitFollower(rig.state, rig.config, 1024);
	rig.Shot(0);
	rig.Shot(0).pos.z = 20.0f;
	for (int i = 0; i < testCase.StepsPerSecond(); ++i) rig.Step();
	const NamedRibbons* smoke = rig.Ribbons("smoke");
	const int newest = smoke->core.used - 1;
	rig.Heads(0.5f);
	KT1_CHECK(smoke->head.used == 1 && smoke->head.slots[0].p0t[2] == 0.0f);   // PARITY: faf-re particles/ParticleRenderBuckets.cpp:1128-1171: the living stay, the new is dropped
	KT1_CHECK(smoke->core.slots[newest].ahead == 0.0f && smoke->core.slots[newest - 1].ahead > 0.0f);
	rig.Heads();
	KT1_CHECK(smoke->core.slots[newest].ahead == 0.0f && smoke->core.slots[newest - 1].ahead == 0.0f);
}

KT1_RATE_CASE("SHOTT-OWN-CUTOFFS", "a layered look has no bands: each part is drawn up to its own cut-off and no further, in the overview too") {
	// PARITY: faf-re CEfxTrailEmitter.cpp:71-94 (cut-off 0 or less: never; the boundary itself is drawn)
	Rig rig(testCase.StepsPerSecond());
	ShotRecipe& r = rig.config.recipes[0];
	r.layered = true;
	r.ribbon.has_cutoff = r.puffs.layer_cutoff = true;
	r.ribbon.cutoff = 20000.0f;
	r.puffs.cutoff = 10000.0f;
	r.body.cutoff = 15000.0f;
	InitFollower(rig.state, rig.config, 1024);
	rig.Shot(0);
	const auto drawn = [&](float height) {                                      // body, puffs, ribbon over half a second
		rig.camera.y = 100.0f + height;                                          // the shot flies 100 up: its view depth
		const auto before = rig.state.stats;
		for (int i = 0; i < testCase.StepsPerSecond() / 2; ++i) rig.Step();
		const auto& after = rig.state.stats;
		return (after.bodies > before.bodies ? 1 : 0) + (after.puffs > before.puffs ? 2 : 0) + (after.segments > before.segments ? 4 : 0);
	};
	KT1_CHECK(drawn(500.0f) == 7);
	KT1_CHECK(drawn(10000.0f) == 7);                                          // past every band (6000)
	KT1_CHECK(drawn(10001.0f) == 5);
	KT1_CHECK(drawn(15000.0f) == 5);
	KT1_CHECK(drawn(15001.0f) == 4);
	rig.config.recipes[0].body.cutoff = -1.0f;
	KT1_CHECK(drawn(1.0e6f) % 2 == 1);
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
	rig.Step();
	KT1_CHECK_EQ(rig.state.tracks.shots.Size(), 0);
	for (int i = 0; i < testCase.StepsPerSecond(); ++i) rig.Step();
	KT1_CHECK_EQ(rig.state.tracks.shots.Size(), 0);
}

KT1_RATE_CASE("SHOTT-TRAIL-UNSEEN", "a stream made unseen goes on while its shot is hidden, and nothing else of the shot does") {
	// PARITY: terran_commander_cannon_fxtrail_01 has EmitIfVisible and CreateIfVisible false (FAF 3840, lines 14 and 16)
	Rig rig(testCase.StepsPerSecond());
	const int half = testCase.StepsPerSecond() / 2;
	const auto fly = [&](int steps, bool drawn) {
		const auto before = rig.state.stats;
		for (int i = 0; i < steps; ++i) {
			rig.drawn = drawn;
			rig.Step();
		}
		return std::array{rig.state.stats.puffs - before.puffs, rig.state.stats.segments - before.segments};
	};
	ShotSample& m = rig.Shot(0);
	m.ownerAllyTeam = 1;
	rig.config.recipes[0].puffs.made_unseen = true;
	const auto hidden = fly(half, true);          // in the camera's view, not in sight
	KT1_CHECK(hidden[0] >= 2);
	KT1_CHECK(hidden[1] == 0 && rig.state.plan.empty() && rig.state.glows.empty());
	m.seen = 1u;
	const auto shown = fly(half, true);
	KT1_CHECK(shown[0] >= 2 && shown[1] > 0);
	KT1_CHECK_EQ(static_cast<int>(rig.state.plan.size()), 1);
	const auto outOfView = fly(half, false);      // in sight, not in the camera's view
	KT1_CHECK(outOfView[0] >= 2);
	KT1_CHECK(outOfView[1] == 0 && rig.state.plan.empty());
	rig.End(1);
	KT1_CHECK_EQ(rig.state.tracks.shots.Size(), 0);
	rig.config.recipes[0].puffs.made_unseen = false;     // a stream that asks stops with its shot
	const auto asks = fly(half, false);
	KT1_CHECK(asks[0] == 0);
	KT1_CHECK_EQ(rig.state.tracks.shots.Size(), 0);
}

KT1_RATE_CASE("SHOTT-FOG-REUSE", "a reused id cannot inherit allied visibility, and an unknown owner needs sight") {
	Rig rig(testCase.StepsPerSecond());
	ShotSample& m = rig.Shot(0);
	rig.Step();
	KT1_CHECK_EQ(rig.state.tracks.shots.Size(), 1);
	m.ownerAllyTeam = 1;
	rig.shots[0].fresh = true;   // same owner id and appearance, different snapshot serial
	FollowStep(rig.state, rig.In(), rig.shots, rig.weaponPointers, rig.world);
	KT1_CHECK_EQ(rig.state.tracks.shots.Size(), 0);
	m.ownerAllyTeam = -1;
	rig.Step();
	KT1_CHECK_EQ(rig.state.tracks.shots.Size(), 0);
	m.seen = 1u;
	rig.Step();
	KT1_CHECK_EQ(rig.state.tracks.shots.Size(), 1);
	ShotEnd old;
	old.projectile = 1;
	old.owner = m.owner + 1;
	EndShot(rig.state, rig.In(), old, rig.world);
	KT1_CHECK_EQ(rig.state.tracks.shots.Size(), 1);
}

KT1_RATE_CASE("SHOTT-FOG-END", "a hidden end creates no impact, and switching focus clears old trails") {
	Rig rig(testCase.StepsPerSecond());
	ShotSample& m = rig.Shot(2);
	m.ownerAllyTeam = 1;
	m.seen = 1u;
	m.pos.y = 5.0f;
	rig.Step();
	KT1_CHECK_EQ(rig.state.tracks.shots.Size(), 1);
	rig.End(1);
	KT1_CHECK_EQ(rig.state.tracks.shots.Size(), 0);
	KT1_CHECK(rig.state.stains.empty() && rig.state.stats.impacts == 0);
	rig.Shot(0);
	for (int i = 0; i < testCase.StepsPerSecond(); ++i) rig.Step();
	KT1_CHECK(rig.Ribbons("smoke")->core.used > 0);
	ClearFollowerView(rig.state);
	KT1_CHECK_EQ(rig.state.tracks.shots.Size(), 0);
	KT1_CHECK_EQ(rig.Ribbons("smoke")->core.used, 0);
	KT1_CHECK(rig.state.glows.empty() && rig.state.bodies[0].items.empty());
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

KT1_RATE_CASE("SHOTT-IMPACT-HEIGHT", "the final visual position, not the previous step, determines a ground stain") {
	Rig rig(testCase.StepsPerSecond());
	rig.world.groundHeight = [](void*, float, float) { return 1.0f; };
	ShotSample& falling = rig.Shot(2);
	falling.pos.y = 61.0f;
	falling.vel.y = -60.0f;
	ShotSample& rising = rig.Shot(2);
	rising.pos.y = 1.0f;
	rising.vel.y = 60.0f;
	rig.Step();
	falling.pos.y = 1.0f;
	rising.pos.y = 61.0f;
	rig.End(1);
	KT1_CHECK_EQ(rig.state.stains.size(), size_t(1));
	rig.End(2);
	KT1_CHECK_EQ(rig.state.stains.size(), size_t(1));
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

KT1_RATE_CASE("SHOTT-PRIM-CUTOFF", "a slug past its mesh cut-off (view depth, elmos) is not drawn; 0 or less never cuts") {
	Rig rig(testCase.StepsPerSecond());
	ShotRecipe& recipe = rig.config.recipes[1];
	recipe.prim.on = true;
	recipe.prim.length = 3.5f;
	recipe.prim.radius = 0.625f;
	InitFollower(rig.state, rig.config, 1024);
	rig.Shot(1);
	rig.Step();     // the camera is 400 above the shot, looking down
	const float cuts[] = {-1.0f, 0.0f, 401.0f, 399.0f};
	const int drawn[] = {1, 1, 1, 0};
	for (int i = 0; i < 4; ++i) {
		rig.config.recipes[1].prim.cutoff = cuts[i];
		RebuildPrims(rig.state, rig.config, 0.0f);
		KT1_CHECK_EQ(static_cast<int>(rig.state.prims.items.size()), drawn[i]);
	}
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
	KT1_CHECK(Near(first.side[0], 0.0f) && Near(first.side[1], 0.0f) && Near(first.side[2], -1.0f) && Near(first.side[3], 0.0f));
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
	recipe.turn_rate_deg_s = 9090.0f;   // TEST-ONLY: snap within a step; the capped turn is SHOTT-ORIENT-ALIGN-CAP's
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
		KT1_CHECK(Near(p.side[0], -dirZ) && Near(p.side[1], 0.0f) && Near(p.side[2], dirX));   // side = cross(fwd, up)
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

KT1_RATE_CASE("SHOTT-QUIET-END", "a shot a bubble stopped draws no land, unit or energy hit; a real end still does") {
	Rig rig(testCase.StepsPerSecond());
	rig.Shot(1);
	rig.Shot(2).pos.y = 5.0f;
	rig.Shot(1);
	rig.world.groundHeight = [](void*, float, float) { return 1.0f; };
	rig.Step();
	rig.End(1, true);
	rig.End(2, true);
	KT1_CHECK_EQ(rig.state.tracks.shots.Size(), 1);
	KT1_CHECK(rig.state.stats.pfxLand == 0 && rig.state.stats.pfxUnit == 0 && rig.state.stats.pfxFrag == 0);
	KT1_CHECK(rig.state.stats.impacts == 0 && rig.state.stains.empty());
	KT1_CHECK_EQ(static_cast<int>(rig.state.puffs[1].added), 0);
	rig.End(3);
	KT1_CHECK(rig.state.stats.pfxLand + rig.state.stats.pfxUnit > 0);
}

KT1_CASE("SHOTT-WEAPON-WIDTH", "a weapon's own width sets its core ribbon; none keeps the recipe's") {
	Rig plain(30);
	plain.Shot(0);
	for (int i = 0; i < 5; ++i) plain.Step();
	const NamedRibbons* base = plain.Ribbons("smoke");
	KT1_CHECK(base != nullptr && base->core.used > 0);
	Rig wide(30);
	wide.weapons[0].width = 3.0f;     // the recipe's w0 is 1
	wide.Shot(0);
	for (int i = 0; i < 5; ++i) wide.Step();
	const NamedRibbons* own = wide.Ribbons("smoke");
	KT1_CHECK(own != nullptr && own->core.used == base->core.used);
	for (int i = 0; i < own->core.used; ++i) {
		KT1_CHECK(Near(own->core.slots[i].shape[0], 3.0f * base->core.slots[i].shape[0]));
		KT1_CHECK(Near(own->core.slots[i].shape[1], 3.0f * base->core.slots[i].shape[1]));
	}
}

KT1_RATE_CASE("SHOTT-REMNANT-BEAM", "a remnant's strike is one strip in each of its two looks, end to end; without the looks or with shots off, none") {
	Rig rig(testCase.StepsPerSecond());
	KT1::Core::Fx::RemnantBeam beam;
	beam.unit = 7;
	beam.from = {10.0f, 20.0f, 30.0f};
	beam.to = {110.0f, 5.0f, 60.0f};
	LayRemnantBeam(rig.state, rig.In(), beam);     // the fixture's config has neither look
	for (const NamedRibbons& n : rig.state.ribbons) KT1_CHECK_EQ(n.core.used, 0);
	for (const char* name : {"fx8_lightning", "fx8_lightning2"}) rig.config.ribbon_looks.push_back({name, {}});
	InitFollower(rig.state, rig.config, 1024);
	rig.step = 40;
	rig.setting = Plan::Setting::None;
	LayRemnantBeam(rig.state, rig.In(), beam);
	KT1_CHECK_EQ(rig.Ribbons("fx8_lightning")->core.used, 0);
	rig.setting = Plan::Setting::Short;
	LayRemnantBeam(rig.state, rig.In(), beam);
	for (const char* name : {"fx8_lightning", "fx8_lightning2"}) {
		const auto& pool = rig.Ribbons(name)->core;
		KT1_CHECK_EQ(pool.used, 1);
		const auto& strip = pool.slots[0];
		KT1_CHECK(strip.p0t[0] == 10.0f && strip.p0t[1] == 20.0f && strip.p1t[0] == 110.0f && strip.p1t[2] == 60.0f);
		KT1_CHECK(Near(strip.p0t[3], rig.In().simNow) && strip.p0t[3] == strip.p1t[3]);
		KT1_CHECK(strip.shape[0] > 0.0f && strip.shape[2] == 0.2f);
		KT1_CHECK(strip.ahead > 1000.0f);   // whole to what it struck
	}
	KT1_CHECK(rig.Ribbons("fx8_lightning")->core.slots[0].shape[0] > rig.Ribbons("fx8_lightning2")->core.slots[0].shape[0]);
	rig.step = 45;
	LayRemnantBeam(rig.state, rig.In(), beam);
	const auto& two = rig.Ribbons("fx8_lightning")->core;
	KT1_CHECK(two.used == 2 && two.slots[0].shape[3] != two.slots[1].shape[3]);
}

KT1_RATE_CASE("SHOTT-GUARD-CORE", "the frame rate guard, Medium and a heavy fight never take the part that is the shot itself") {
	using Plan = KT1::ShotFollower::Plan::Setting;
	// a shot first fired while the guard limits: segments of its strip, puffs made
	const auto fly = [&](auto&& change, bool limiting, Plan setting, int shots = 1) {
		Rig rig(testCase.StepsPerSecond());
		ShotRecipe& r = rig.config.recipes[0];
		r = {};
		r.name = "lit";
		r.ribbon.look = "hot";
		r.ribbon.w0 = r.ribbon.w1 = 1.0f;
		r.ribbon.life = 0.4f;
		r.dash.look = "hot";
		r.dash.life = 0.4f;
		change(r);
		rig.config.ribbon_looks.push_back({"hot", {}});
		InitFollower(rig.state, rig.config, 1024);
		rig.limiting = limiting;
		rig.setting = setting;
		rig.scale = 2.0f;
		for (int i = 0; i < shots; ++i) rig.Shot(0);
		for (int i = 0; i < 2 * testCase.StepsPerSecond() / 5; ++i) rig.Step();
		int dashes = 0;
		if (const auto* hot = rig.Ribbons("hot"))
			for (int i = 0; i < hot->core.used; ++i) dashes += Near(hot->core.slots[i].shape[0], 3.0f) ? 1 : 0;
		struct Seen { uint32_t strips; uint32_t puffs; int dashes; };
		return Seen{rig.state.stats.segments, rig.state.stats.puffs, dashes};
	};
	const auto strip = [](ShotRecipe& r) { r.ribbon.on = true; };
	const auto smoke = [](ShotRecipe& r) { r.ribbon.on = r.ribbon.smoke = true; r.ribbon.look = "smoke"; r.body.on = true; r.body.look = "capsule"; r.body.length = 4.0f; };
	const auto puffs = [](ShotRecipe& r) { r.puffs.pool = "smoke"; r.puffs.every_s = 0.1f; r.puffs.life = 0.5f; };
	const auto bodyPuffs = [&](ShotRecipe& r) { puffs(r); r.body.on = true; r.body.look = "capsule"; r.body.length = 4.0f; };
	const auto dash = [](ShotRecipe& r) { r.ribbon.on = r.dash.on = true; r.ribbon.w0 = 0.1f; r.dash.w0 = r.dash.w1 = 3.0f; };
	KT1_CHECK_MSG(fly(strip, true, Plan::Full).strips > 0, "guard: a lit strip is the shot");
	KT1_CHECK_MSG(fly(strip, false, Plan::Short).strips > 0, "Medium: a lit strip is the shot");
	KT1_CHECK_MSG(fly(puffs, true, Plan::Full).puffs > 0, "guard: a shot of puffs alone keeps them");
	KT1_CHECK_MSG(fly(dash, true, Plan::Full, 60).dashes > 0, "over 40 shots: a dash wider than its strip is the shot");
	// what the guard saves
	KT1_CHECK_MSG(fly(smoke, true, Plan::Full).strips == 0 && fly(smoke, false, Plan::Full).strips > 0, "guard: a smoke trail behind a body goes");
	KT1_CHECK_MSG(fly(bodyPuffs, true, Plan::Full).puffs == 0 && fly(bodyPuffs, false, Plan::Full).puffs > 0, "guard: the puffs of a body go");
	KT1_CHECK_MSG(fly(strip, false, Plan::None).strips == 0, "trails Off stays off");
}
