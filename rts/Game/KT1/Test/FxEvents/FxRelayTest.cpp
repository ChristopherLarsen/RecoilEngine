/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/FxEvents: the missile relay, the death blast timing and the build work rules, engine-free.

#include "../KT1Test.h"

#include <array>
#include <cmath>

#include "FxTestWorld.h"

using namespace KT1::Test::Fx;

KT1_CASE("FXREL-STRATEGIC", "a strategic missile and its interceptor: launch, positions, ends, in the relay's order") {
	Rig r;
	MissileIn m;
	m.key = 100;
	m.strategic = 1;
	m.x = 500.0f;
	m.hitStep = 90;
	m.outerRadiusUnits = 10.0f;
	m.outerSteps = 3;
	InterceptorIn i;
	i.id = 4;
	i.targetKey = 100;
	i.owner = 9;
	i.hasTube = 1;
	i.tubeY = 12.0f;
	i.wayZ = 0.5f;
	i.frontX = 1.0f;
	r.world.units[9].defId = 43;
	const std::array<MissileIn, 1> ms = {m};
	std::array<InterceptorIn, 1> is = {i};
	RelayStrategic(r.state.strategic, r.config.strategic, ms, is, {}, 5, r.query, r.out);
	RelayStrategic(r.state.strategic, r.config.strategic, ms, is, {}, 6, r.query, r.out);
	KT1_CHECK((r.Types() == std::vector<int>{Kind<StrategicLaunch>(), Kind<StrategicInterceptor>(),
		Kind<StrategicInterceptorPos>(), Kind<StrategicInterceptorPos>()}));
	KT1_CHECK_EQ(r.Get<StrategicLaunch>().id, 1);
	KT1_CHECK_EQ(r.Get<StrategicLaunch>().ringElmos, 80.0f);
	KT1_CHECK_EQ(r.Get<StrategicInterceptor>().missile, 1);
	KT1_CHECK_EQ(r.Get<StrategicInterceptor>().ownerDef, 43);
	KT1_CHECK(r.Get<StrategicInterceptor>().hasTube == 1 && r.Get<StrategicInterceptor>().tubeY == 12.0f);
	KT1_CHECK(r.Get<StrategicInterceptor>().wayZ == 0.5f && r.Get<StrategicInterceptor>().wayY == 1.0f && r.Get<StrategicInterceptor>().frontX == 1.0f);
	r.out.Clear();
	std::array<MissileIn, 1> dead = {m};
	dead[0].end = MissileEnd::ShotDown;
	dead[0].hasInterceptPos = 1;
	dead[0].interceptX = 300.0f;
	is[0].end = MissileEnd::Hit;
	is[0].lastStep = 7;
	RelayStrategic(r.state.strategic, r.config.strategic, dead, is, {}, 7, r.query, r.out);
	RelayStrategic(r.state.strategic, r.config.strategic, dead, is, {}, 8, r.query, r.out);   // told once
	KT1_CHECK((r.Types() == std::vector<int>{Kind<StrategicInterceptorEnd>(), Kind<StrategicEnd>()}));
	KT1_CHECK_EQ(r.Get<StrategicInterceptorEnd>().result, 1);
	KT1_CHECK_EQ(r.Get<StrategicEnd>().result, 2);
	KT1_CHECK_EQ(r.Get<StrategicEnd>().x, 300.0f);
	KT1_CHECK_EQ(r.Get<StrategicEnd>().step, 7);
	KT1_CHECK_EQ(r.Get<StrategicEnd>().bands, 3);
	KT1_CHECK(r.state.strategic.tracked.empty());
}

KT1_CASE("FXREL-RESUME", "after a load each missile and interceptor on its way is told once more, as one under way") {
	Rig r;
	MissileIn big, small;
	big.key = 1;
	big.strategic = 1;
	small.key = 2;
	small.hasPos = 1;
	big.hitStep = small.hitStep = 90;
	InterceptorIn i;
	i.id = 4;
	i.targetKey = 1;
	const std::array<MissileIn, 2> ms = {big, small};
	const std::array<InterceptorIn, 1> is = {i};
	const auto relay = [&](int step) { RelayStrategic(r.state.strategic, r.config.strategic, ms, is, {}, step, r.query, r.out); };
	relay(5);
	KT1_CHECK(r.Get<StrategicLaunch>().resumed == 0 && r.Get<TacticalLaunch>().resumed == 0 && r.Get<StrategicInterceptor>().resumed == 0);
	r.out.Clear();
	r.state.strategic.retell = true;     // as LoadFxState leaves it
	relay(6);
	KT1_CHECK((r.Types() == std::vector<int>{Kind<StrategicLaunch>(), Kind<TacticalLaunch>(), Kind<StrategicInterceptor>(),
		Kind<StrategicInterceptorPos>(), Kind<TacticalPos>()}));
	KT1_CHECK(r.Get<StrategicLaunch>().resumed == 1 && r.Get<TacticalLaunch>().resumed == 1 && r.Get<StrategicInterceptor>().resumed == 1);
	KT1_CHECK(r.Get<StrategicLaunch>().id == 1 && r.Get<TacticalLaunch>().id == 2 && r.Get<StrategicInterceptor>().missile == 1);
	r.out.Clear();
	relay(7);
	KT1_CHECK((r.Types() == std::vector<int>{Kind<StrategicInterceptorPos>(), Kind<TacticalPos>()}));
}

KT1_CASE("FXREL-LEAVE", "a strategic missile's start is told at the order and again, once, when it leaves its tube") {
	Rig r;
	MissileIn m;
	m.key = 1;
	m.strategic = m.hasStart = 1;
	m.sx = 10.0f;
	m.sy = 11.0f;
	m.launchStep = 7;
	m.hitStep = 90;
	std::array<MissileIn, 1> ms = {m};
	const auto relay = [&](int step) { RelayStrategic(r.state.strategic, r.config.strategic, ms, {}, {}, step, r.query, r.out); };
	relay(5);
	KT1_CHECK((r.Types() == std::vector<int>{Kind<StrategicLaunch>()}));
	KT1_CHECK(r.Get<StrategicLaunch>().hasHeight == 1 && r.Get<StrategicLaunch>().sy == 11.0f);
	r.out.Clear();
	ms[0].left = 1;
	ms[0].sx = 34.0f;
	relay(7);
	relay(8);
	KT1_CHECK((r.Types() == std::vector<int>{Kind<StrategicLeave>()}));
	KT1_CHECK(r.Get<StrategicLeave>().id == 1 && r.Get<StrategicLeave>().sx == 34.0f && r.Get<StrategicLeave>().sy == 11.0f);
}

KT1_CASE("FXREL-NEVER-LEFT", "a missile whose launcher was destroyed first: a strategic one ends as never left, a tactical one is not told at all") {
	Rig r;
	std::array<MissileIn, 2> ms;
	ms[0].key = 1;
	ms[0].strategic = 1;
	ms[1].key = 2;
	RelayStrategic(r.state.strategic, r.config.strategic, ms, {}, {}, 5, r.query, r.out);
	KT1_CHECK((r.Types() == std::vector<int>{Kind<StrategicLaunch>()}));
	r.out.Clear();
	for (MissileIn& m : ms) m.end = MissileEnd::NeverLeft;
	RelayStrategic(r.state.strategic, r.config.strategic, ms, {}, {}, 6, r.query, r.out);
	KT1_CHECK((r.Types() == std::vector<int>{Kind<StrategicEnd>()}));
	KT1_CHECK_EQ(r.Get<StrategicEnd>().result, 3);
	KT1_CHECK(r.state.strategic.tracked.empty());
}

KT1_CASE("FXREL-TACTICAL", "a tactical missile: progress, a redirection's carried profile, its end") {
	Rig r;
	MissileIn m;
	m.key = 1;
	m.allyTeam = 3;
	m.x = 100.0f;
	m.launchStep = 0;
	m.hitStep = 10;
	m.hasPos = 1;
	m.gx = 20.0f;
	std::array<MissileIn, 1> ms = {m};
	const auto relay = [&](int step, std::span<const RedirectIn> turns = {}) {
		RelayStrategic(r.state.strategic, r.config.strategic, ms, {}, turns, step, r.query, r.out);
	};
	ms[0].owner = 7;
	ms[0].team = 2;
	r.world.units[7].defId = 41;
	relay(2);
	KT1_CHECK(r.Get<TacticalLaunch>().ownerDef == 41 && r.Get<TacticalLaunch>().team == 2);   // whose model flies
	KT1_CHECK((r.Types() == std::vector<int>{Kind<TacticalLaunch>(), Kind<TacticalPos>()}));
	KT1_CHECK_EQ(r.Get<TacticalPos>().progress, 0.2f);
	KT1_CHECK_EQ(r.Get<TacticalPos>().pathLength, 100.0f);
	r.out.Clear();
	ms[0].redirected = 1;
	ms[0].launchStep = 4;
	ms[0].hitStep = 14;
	ms[0].x = 900.0f;
	const std::array<RedirectIn, 1> turn = {{{1, 55, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f}}};
	relay(9, turn);
	KT1_CHECK((r.Types() == std::vector<int>{Kind<MissileRedirected>(), Kind<TacticalPos>()}));
	KT1_CHECK_EQ(r.Get<MissileRedirected>().id, 1);
	KT1_CHECK_EQ(r.Get<TacticalPos>().progress, 0.2f + (1.0f - 0.2f) * 0.5f);
	KT1_CHECK_EQ(r.Get<TacticalPos>().pathLength, 100.0f);
	r.out.Clear();
	ms[0].end = MissileEnd::Hit;
	relay(14);
	KT1_CHECK((r.Types() == std::vector<int>{Kind<TacticalEnd>(), Kind<StrategicTactical>()}));
	KT1_CHECK_EQ(r.Get<TacticalEnd>().result, 1);
	KT1_CHECK_EQ(r.Get<TacticalEnd>().x, 20.0f);
	KT1_CHECK_EQ(r.Get<StrategicTactical>().x, 900.0f);
	KT1_CHECK_EQ(r.Get<StrategicTactical>().id, r.Get<TacticalEnd>().id);   // whose effects it plays
	KT1_CHECK_EQ(r.Get<StrategicTactical>().allyTeam, 3);     // the shooter's side: its mark is theirs at once
}

KT1_CASE("FXREL-TACTICAL-PATH", "a missile with its own path: the share of the way it has flown, not of its time, and its height") {
	Rig r;
	MissileIn m;
	m.key = 1;
	m.x = 100.0f;
	m.hitStep = 10;
	m.hasPos = m.hasPath = 1;
	m.way = 0.05f;
	m.height = 64.0f;
	const std::array<MissileIn, 1> ms = {m};
	RelayStrategic(r.state.strategic, r.config.strategic, ms, {}, {}, 2, r.query, r.out);
	KT1_CHECK_EQ(r.Get<TacticalPos>().progress, 0.05f);
	KT1_CHECK_EQ(r.Get<TacticalPos>().hasHeight, 1);
	KT1_CHECK_EQ(r.Get<TacticalPos>().height, 64.0f);
	KT1_CHECK(r.Get<TacticalPos>().shot == 0 && r.Get<TacticalPos>().shotDef == -1);
}

KT1_CASE("FXREL-TACTICAL-SHOT", "a defence shot after a missile tells its defence's unit type") {
	Rig r;
	r.world.units[9].defId = 52;
	MissileIn m;
	m.key = 1;
	m.hitStep = 10;
	m.hasPos = m.hasShot = 1;
	m.shotOwner = 9;
	const std::array<MissileIn, 1> ms = {m};
	RelayStrategic(r.state.strategic, r.config.strategic, ms, {}, {}, 2, r.query, r.out);
	KT1_CHECK(r.Get<TacticalPos>().shot == 1 && r.Get<TacticalPos>().shotDef == 52);
}

KT1_CASE("FXREL-CHAIN", "a death's delay and chain are rolled from the unit id, in the Lua's order") {
	const CriteriaTimingConfig c;
	CriteriaRng a(7), b(7), first(0);
	KT1_CHECK_EQ(first.state, 12345u);
	for (int i = 0; i < 100; ++i) {
		const float x = a.Next();
		KT1_CHECK(x >= 0.0f && x < 1.0f);
		KT1_CHECK_EQ(x, b.Next());
	}
	CriteriaRng rng(7), expect(7);
	const DeathChain chain = PlanDeathChain(c, 4.0f, DeathMedium::Land, true, 0.0f, rng);
	KT1_CHECK_EQ(chain.delayS, c.start_delay_s + c.start_delay_random_s * expect.Next());
	const int n = std::max(1, std::min(8, static_cast<int>(std::floor(0.75f * 4.0f * (1.0f + expect.Next())))));
	KT1_CHECK_EQ(chain.count, n);
	KT1_CHECK_EQ(chain.mainS, 1.6f);
	KT1_CHECK_EQ(chain.timesS[0], 1.6f * (0.3f + 0.55f * 0.0f) + 0.05f * expect.Next());
	CriteriaRng air(7);
	KT1_CHECK_EQ(PlanDeathChain(c, 4.0f, DeathMedium::Air, true, 0.0f, air).delayS, 0.0f);
	CriteriaRng small(7);
	KT1_CHECK_EQ(PlanDeathChain(c, 0.5f, DeathMedium::Land, true, 0.0f, small).count, 0);
	CriteriaRng anim(7);
	const DeathChain played = PlanDeathChain(c, 4.0f, DeathMedium::Land, true, 1.0f, anim);
	KT1_CHECK(played.count >= 5 && played.count <= 10);
	KT1_CHECK_EQ(played.mainS, played.timesS[played.count - 1] + 0.3f);
}

KT1_CASE("FXREL-MEDIUM", "a death is in the air high up, else on water over a sea floor, else on land") {
	const CriteriaTimingConfig c;
	KT1_CHECK(MediumOfDeath(c, 40.0f, 10.0f) == DeathMedium::Air);
	KT1_CHECK(MediumOfDeath(c, 34.0f, 10.0f) == DeathMedium::Land);
	KT1_CHECK(MediumOfDeath(c, 0.0f, -50.0f) == DeathMedium::Water);
	KT1_CHECK(MediumOfDeath(c, 25.0f, -50.0f) == DeathMedium::Air);
}

KT1_CASE("FXREL-BUILDWORK", "a builder's target, reach and nano piece") {
	const BuildTarget build = TargetOf({5, 0, -1, 0}, 1000);
	KT1_CHECK(build.working && build.kind == BuildWork::Build && build.target == 5);
	KT1_CHECK(TargetOf({5, 40, 5, 1}, 1000).kind == BuildWork::Repair);
	const BuildTarget wreck = TargetOf({-1, 90, 1007, 1}, 1000);
	KT1_CHECK(wreck.working && wreck.feature && wreck.target == 7 && wreck.kind == BuildWork::Reclaim);
	KT1_CHECK(!TargetOf({-1, 90, 7, 4}, 1000).working);      // an area order
	KT1_CHECK(TargetOf({-1, 130, 7, 1}, 1000).kind == BuildWork::Capture);
	KT1_CHECK(!TargetOf({-1, 10, 7, 1}, 1000).working);
	KT1_CHECK(!TargetOf({-1, 0, -1, 0}, 1000).working);
	// DS-000073: paused, it is at no work though it keeps its build; unpaused, it is again
	KT1_CHECK(!TargetOf({5, 0, -1, 0, true}, 1000).working);
	KT1_CHECK(!TargetOf({-1, 90, 7, 1, true}, 1000).working);
	KT1_CHECK(!TargetOf({-1, 90, 1007, 1, true}, 1000).working);
	KT1_CHECK(TargetOf({5, 0, -1, 0, false}, 1000).working);
	const BuildWorkConfig c;
	KT1_CHECK(InReach(c, 154.0f, 100.0f, 30.0f));
	KT1_CHECK(!InReach(c, 154.5f, 100.0f, 30.0f));
	const std::array<std::string_view, 5> pieces = {"base", "flare", "NanoB", "nanoa", "beam"};
	KT1_CHECK_EQ(NanoPiece(c, pieces), 3);
	KT1_CHECK_EQ(NanoPiece(c, std::span<const std::string_view>(pieces).first(1)), -1);
}

KT1_CASE("FX-NANO-CMD", "bug 25: each commander's beam starts at its build emitter, not at a gun or an upgrade mount; other builders keep all theirs") {
	BuildWorkConfig c;
	c.nano_names = "=build_emitter+nano+emit+beam+flare+muzzle_primary+muzzle1+muzzle";   // as game/data/kt1/fxevents.json
	c.nano_skip = "nano_0";
	std::array<int32_t, NANO_SOURCES> out{};
	const std::array<std::string_view, 5> human = {"build_nozzle", "build_emitter", "muzzle_left", "muzzle_primary", "nano_03"};
	KT1_CHECK_EQ(NanoPieces(c, human, out), 1);
	KT1_CHECK_EQ(out[0], 1);
	const std::array<std::string_view, 5> arachnid = {"muzzle1", "nano", "nano2", "muzzle_03", "nano_03"};
	KT1_CHECK_EQ(NanoPieces(c, arachnid, out), 2);
	KT1_CHECK(out[0] == 1 && out[1] == 2);
	const std::array<std::string_view, 5> grey = {"muzzle_primary", "muzzle1", "build_emitter", "nano", "nano_03"};
	KT1_CHECK_EQ(NanoPieces(c, grey, out), 1);
	KT1_CHECK_EQ(out[0], 2);
	const std::array<std::string_view, 4> hadean = {"build_emitter", "nano", "muzzle2", "muzzle1"};
	KT1_CHECK_EQ(NanoPieces(c, hadean, out), 1);
	KT1_CHECK_EQ(out[0], 0);
	const std::array<std::string_view, 3> engineer = {"nano", "build_emitter_right", "nano2"};
	KT1_CHECK_EQ(NanoPieces(c, engineer, out), 2);
	const std::array<std::string_view, 2> gunOnly = {"base", "muzzle1"};
	KT1_CHECK_EQ(NanoPieces(c, gunOnly, out), 1);
}

KT1_CASE("FX-NANO-SIX", "all six build bones of the original's largest builders are beam sources") {
	const BuildWorkConfig c;
	const std::array<std::string_view, 8> pieces = {"base", "nano6", "nano5", "nano4", "nano3", "nano2", "nano1", "flare"};
	std::array<int32_t, NANO_SOURCES> out{};
	KT1_CHECK_EQ(NanoPieces(c, pieces, out), 6);
	for (int i = 0; i < 6; ++i) KT1_CHECK_EQ(out[i], 6 - i);
}

KT1_CASE("FX-NANO-BONES", "every piece of the best nano name is a beam source, by name, capped") {
	const BuildWorkConfig c;
	const std::array<std::string_view, 5> pieces = {"base", "flare", "NanoB", "nanoa", "beam"};
	std::array<int32_t, 4> out{};
	KT1_CHECK_EQ(NanoPieces(c, pieces, out), 2);
	KT1_CHECK(out[0] == 3 && out[1] == 2);
	KT1_CHECK_EQ(NanoPieces(c, pieces, std::span<int32_t>(out).first(1)), 1);
	KT1_CHECK_EQ(NanoPieces(c, std::span<const std::string_view>(pieces).first(2), out), 1);   // flare alone
	KT1_CHECK_EQ(NanoPieces(c, std::span<const std::string_view>(pieces).first(1), out), 0);
}
