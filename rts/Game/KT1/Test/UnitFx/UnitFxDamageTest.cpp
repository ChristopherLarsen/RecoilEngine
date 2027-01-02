/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitFx Core tests: damage smoke and fire, lingering smoke and structure ambience: counts, places and colours in the
// instance buffers (LUA-FREE D03).

#include "Game/KT1/Test/UnitFx/UnitFxTestRig.h"

#include <set>

using namespace UnitFxTest;

namespace {

// steps 1 .. 1 + seconds, a look first at step 0
void Burn(Rig& rig, const Env& e, std::vector<Seen>& units, float seconds) {
	const int32_t steps = KT1::Core::Rate::Steps(seconds);
	for (Seen& u : units) rig.scene.units[u.view.unit] = Now(u);
	const auto views = Views(units);
	PollDamage(rig.s, rig.At(0), e, views);
	for (int32_t step = 0; step < steps; step++) EmitDamage(rig.s, rig.At(step), e);
}

} // namespace

KT1_RATE_CASE("UFXD-COUNTS", "a heavy human unit near: every step it reached adds its smoke, flames and sparks at their cadences") {
	Rig rig(testCase, testCase.StepsPerSecond());
	std::vector<Seen> units{Seen(1, 20)};
	Burn(rig, rig.Ask(), units, 2.0f);
	const int32_t steps = KT1::Core::Rate::Steps(2.0f);
	uint32_t want[3] = {0, 0, 0};
	const float every[3] = {0.26666666f, 0.06666667f, 0.4f};
	for (int i = 0; i < 3; i++)
		for (int32_t t = 0; t < steps; t++) want[i] += t % KT1::Core::Rate::Every(every[i]) == 0;
	for (int32_t t = 0; t < steps; t++) want[0] += t % KT1::Core::Rate::Every(0.4f) == 0;     // the first step's smoke too
	KT1_CHECK_EQ(rig.Added(Pool::Smoke), want[0]);
	KT1_CHECK_EQ(rig.Added(Pool::SpriteFire), want[1]);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 0u);     // the sprite pool takes the flames
	KT1_CHECK_EQ(rig.Added(Pool::Spark), want[2]);
	KT1_CHECK_EQ(rig.counters.smoke, want[0]);
	KT1_CHECK_EQ(rig.counters.fire, want[1]);
	KT1_CHECK_EQ(rig.counters.sparks, want[2]);
	KT1_CHECK_EQ(rig.counters.units, 1u);
}

KT1_CASE("UFXD-FIRE-SPRITE", "a textured flame with no palette role counts once as fire") {
	Rig rig(testCase, 30);
	rig.book.damage[static_cast<int>(Faction::Human)][1].parts[1].role = -1;
	std::vector<Seen> units{Seen(1, 20)};
	Burn(rig, rig.Ask(), units, 1.0f);
	KT1_CHECK(rig.counters.fire > 0);
	KT1_CHECK_EQ(rig.counters.fire, rig.Added(Pool::SpriteFire));
}

KT1_CASE("UFXD-PLACE", "a puff starts near the unit's top in its faction's colour at the unit's size") {
	Rig rig(testCase, 30);
	std::vector<Seen> units{Seen(2, 60)};
	units[0].def.radius = 72.0f;     // twice the size
	Burn(rig, rig.Ask(), units, 0.1f);
	KT1_CHECK_EQ(rig.Added(Pool::Smoke), 1u);
	const auto& p = rig.P(Pool::Smoke).slots[0];
	KT1_CHECK(std::hypot(p.posBirth[0] - 200.0f, p.posBirth[2] - 50.0f) <= 72.0f * 0.2f + 1e-3f);
	KT1_CHECK(Near(p.posBirth[1], 10.0f + 20.0f * 0.8f));
	KT1_CHECK(Near(p.shape[0], 10.0f) && Near(p.shape[1], 32.0f) && Near(p.shape[3], 0.4f));
	KT1_CHECK(Near(p.color[3], 0.28f));
	KT1_CHECK(p.color[0] >= 0.36f && p.color[0] <= 0.78f);     // faction smoke mixed toward grey
	KT1_CHECK(p.velLife[3] >= 2.2f * 0.8f && p.velLife[3] <= 2.2f * 1.2f);
	KT1_CHECK(p.velLife[1] >= 22.0f * 0.7f * std::sqrt(2.0f) - 1e-3f && p.velLife[1] <= 22.0f * 1.3f * std::sqrt(2.0f) + 1e-3f);
}

KT1_CASE("UFXD-BONES", "each step burns from one bone of the model and stays there, so its puffs join into a plume; another unit burns elsewhere") {
	Rig rig(testCase, 30);
	std::vector<Seen> units{Seen(1, 20)};
	static std::set<int32_t> picks;
	picks.clear();
	Env e = rig.Ask();
	e.world.bone = [](void*, int32_t, int32_t pick, Vec3& out) { picks.insert(pick); out = {1.0f, 2.0f, 3.0f}; return true; };
	Burn(rig, e, units, 2.0f);
	KT1_CHECK_EQ(picks.size(), size_t(2));     // the human recipe's two steps
	const std::set<int32_t> first = picks;
	std::vector<Seen> other{Seen(2, 20)};
	Burn(rig, e, other, 2.0f);
	KT1_CHECK(picks.size() > first.size());
	const auto& p = rig.P(Pool::Smoke).slots[0];
	KT1_CHECK(Near(p.posBirth[0], 1.0f) && Near(p.posBirth[1], 2.0f) && Near(p.posBirth[2], 3.0f));
}

KT1_CASE("UFXD-DETAIL", "half detail drops secondary parts; at icon distance only the top step's plume, one half size puff") {
	Rig near(testCase, 30), mid(testCase, 30), icon(testCase, 30);
	std::vector<Seen> a{Seen(1, 20, 100)}, b{Seen(1, 20, 2000)}, c{Seen(1, 20, 5000)};
	Burn(near, near.Ask(), a, 2.0f);
	Burn(mid, mid.Ask(), b, 2.0f);
	Burn(icon, icon.Ask(), c, 2.0f);
	KT1_CHECK(near.Added(Pool::Spark) > 0);
	KT1_CHECK_EQ(mid.Added(Pool::Spark), 0u);
	KT1_CHECK_EQ(mid.Added(Pool::Smoke), near.Added(Pool::Smoke));
	KT1_CHECK(icon.Added(Pool::Smoke) > 0 && icon.Added(Pool::Smoke) < near.Added(Pool::Smoke));
	KT1_CHECK_EQ(icon.Total(), icon.Added(Pool::Smoke));
	KT1_CHECK(Near(icon.P(Pool::Smoke).slots[0].shape[0], 3.5f));
}

KT1_CASE("UFX-DMG-ICON-GATHER", "DS-000103: a damaged unit drawn as an icon keeps its slot and smokes one half size puff; an icon has no ambience") {
	Rig model(testCase, 30), icon(testCase, 30), unseen(testCase, 30);
	std::vector<Seen> a{Seen(1, 20, 100)}, b{Seen(1, 20, 100)}, c{Seen(1, 20, 100)};
	b[0].view.icon = c[0].view.icon = true;
	c[0].view.visible = false;
	Burn(model, model.Ask(), a, 2.0f);
	Burn(icon, icon.Ask(), b, 2.0f);
	Burn(unseen, unseen.Ask(), c, 2.0f);
	KT1_CHECK(icon.s.damaged.Has(1));
	KT1_CHECK(icon.Added(Pool::Smoke) > 0 && icon.Added(Pool::Smoke) < model.Added(Pool::Smoke));
	KT1_CHECK_EQ(icon.Total(), icon.Added(Pool::Smoke));     // no fire, sparks or burst
	KT1_CHECK(Near(icon.P(Pool::Smoke).slots[0].shape[0], 3.5f));
	KT1_CHECK(!unseen.s.damaged.Has(1) && unseen.Total() == 0u);
	std::vector<Seen> jammers{Seen(1, 100), Seen(2, 100)};
	for (Seen& s : jammers) s.def.ambient = Fx::AmbientKind::Jammer;
	jammers[0].view.icon = true;
	PollAmbient(icon.s, icon.At(0), icon.Ask(), Views(jammers));
	KT1_CHECK((icon.s.ambient == std::vector<int32_t>{2}));
}

KT1_CASE("UFXD-POLL", "who burns: damaged, seen, not a hidden cloak; the nearest under the cap; none while the switch is off") {
	Rig rig(testCase, 30);
	std::vector<Seen> units{Seen(1, 100), Seen(2, 50, 300), Seen(3, 50, 100), Seen(4, 50, 200), Seen(5, 50, 50), Seen(6, 50, 60)};
	units[4].view.visible = false;
	units[5].sample.flags |= Fx::UnitFlag::Cloaked;
	rig.config.damage_caps = {{0, 0}, {1, 2}};
	const auto views = Views(units);
	Env e = rig.Ask();
	PollDamage(rig.s, rig.At(0), e, views);
	KT1_CHECK_EQ(rig.s.damaged.Size(), 2);
	KT1_CHECK(rig.s.damaged.Has(3) && rig.s.damaged.Has(4));
	KT1_CHECK_EQ(rig.counters.skipped[size_t(Skip::Los)], 1u);
	KT1_CHECK_EQ(rig.counters.skipped[size_t(Skip::Cloak)], 1u);
	KT1_CHECK_EQ(rig.counters.skipped[size_t(Skip::Cap)], 1u);
	e.gates.why[size_t(Gate::Damage)] = Why::Switch;
	PollDamage(rig.s, rig.At(15), e, views);
	KT1_CHECK_EQ(rig.s.damaged.Size(), 0);
	KT1_CHECK_EQ(rig.counters.skipped[size_t(Skip::Switch)], 1u);
}

KT1_RATE_CASE("UFXD-GUARD", "a limited frame keeps nearby damage and economy cues, without opening the wreck gate") {
	Rig rig(testCase, testCase.StepsPerSecond());
	std::vector<Seen> units{Seen(0, 100), Seen(1, 70), Seen(2, 45), Seen(3, 20, 2000), Seen(4, 20), Seen(5, 100), Seen(6, 100)};
	units[0].def.flags = units[5].def.flags = Fx::UnitDefFlag::Building;
	units[0].def.ambient = Fx::AmbientKind::Power;
	units[4].view.icon = true;
	units[5].def.ambient = Fx::AmbientKind::Extract;
	units[6].def.ambient = Fx::AmbientKind::Jammer;
	Env e = rig.Ask();
	e.gates.why[size_t(Gate::Damage)] = e.gates.why[size_t(Gate::Ambient)] = Why::Guard;
	Burn(rig, e, units, 2.0f);
	KT1_CHECK_EQ(rig.s.damaged.Size(), 3);
	KT1_CHECK(rig.s.damaged.Has(1) && rig.s.damaged.Has(2) && rig.s.damaged.Has(3));
	KT1_CHECK(rig.Added(Pool::Smoke) > 0 && rig.Added(Pool::SpriteFire) > 0);
	const auto views = Views(units);
	PollAmbient(rig.s, rig.At(0), e, views);
	KT1_CHECK((rig.s.ambient == std::vector<int32_t>{0, 5}));
	EmitAmbient(rig.s, rig.At(0), e, views);
	KT1_CHECK(rig.counters.ambient > 0);
	SmokeWreck(rig.s, rig.At(1), e, 9, units[2].view.pos, 18.0f, 20.0f, Faction::Human);
	KT1_CHECK(rig.s.lingering.empty());
}

KT1_CASE("UFXD-GUARD-CAP", "the guard keeps the nearest eight per kind and respects lower caps, switches and the step budget") {
	Rig rig(testCase, 30);
	std::vector<Seen> units;
	for (int32_t id = 0; id < 10; ++id) {
		Seen& u = units.emplace_back(id, 45, 110.0f - static_cast<float>(id));
		u.def.flags = Fx::UnitDefFlag::Building;
		u.def.ambient = Fx::AmbientKind::Power;
		rig.scene.units[id] = Now(u);
	}
	const auto views = Views(units);
	Env e = rig.Ask();
	const auto poll = [&](Why why) {
		e.gates.why[size_t(Gate::Damage)] = e.gates.why[size_t(Gate::Ambient)] = why;
		PollDamage(rig.s, rig.At(0), e, views);
		PollAmbient(rig.s, rig.At(0), e, views);
	};
	poll(Why::Open);
	KT1_CHECK_EQ(rig.s.damaged.Size(), 10);
	poll(Why::Guard);
	KT1_CHECK_EQ(rig.s.damaged.Size(), 8);
	KT1_CHECK(!rig.s.damaged.Has(1) && rig.s.damaged.Has(2));
	KT1_CHECK((rig.s.ambient == std::vector<int32_t>{9, 8, 7, 6, 5, 4, 3, 2}));
	rig.scene.admits = false;
	for (int32_t step = 0; step < 60; ++step) {
		EmitDamage(rig.s, rig.At(step), e);
		EmitAmbient(rig.s, rig.At(step), e, views);
	}
	KT1_CHECK(rig.scene.asked > 0 && rig.Total() == 0u);
	for (Why why : {Why::Switch, Why::EffectsOff}) {
		poll(why);
		KT1_CHECK(rig.s.damaged.Size() == 0 && rig.s.ambient.empty());
	}
	rig.scale = 0.5f;
	poll(Why::Guard);
	KT1_CHECK(rig.s.damaged.Size() == 0 && rig.s.ambient.empty());
}

KT1_CASE("UFXD-GUARD-OVERLAY", "only automatic half scale keeps both cues and closing clears the reported count") {
	Rig rig(testCase, 30);
	// Unit zero's staggered power pulse is due on the first step.
	std::vector<Seen> units{Seen(0, 100), Seen(1, 20)};
	units[0].def.flags = Fx::UnitDefFlag::Building;
	units[0].def.ambient = Fx::AmbientKind::Power;
	for (const Seen& u : units) rig.scene.units[u.view.unit] = Now(u);
	const auto views = Views(units);
	Env e = rig.Ask();
	e.gates.why[size_t(Gate::Damage)] = e.gates.why[size_t(Gate::Ambient)] = Why::Guard;
	Frame f = rig.At(0);
	f.scale = 0.5f;
	f.playerScale = 1.0f;
	PollDamage(rig.s, f, e, views);
	PollAmbient(rig.s, f, e, views);
	KT1_CHECK_EQ(rig.counters.units, 1u);
	KT1_CHECK_EQ(rig.counters.ambUnits, 1u);
	EmitDamage(rig.s, f, e);
	EmitAmbient(rig.s, f, e, views);
	KT1_CHECK(rig.counters.smoke > 0 && rig.counters.ambient > 0);
	f.playerScale = 0.5f;
	PollDamage(rig.s, f, e, views);
	PollAmbient(rig.s, f, e, views);
	KT1_CHECK_EQ(rig.counters.units, 0u);
	KT1_CHECK_EQ(rig.counters.ambUnits, 0u);
	KT1_CHECK(rig.s.damaged.Size() == 0 && rig.s.ambient.empty());
}

KT1_CASE("UFXD-GUARD-WIDE", "pulling back under load stops both cues immediately, even between nearest-set polls") {
	Rig rig(testCase, 30);
	std::vector<Seen> units{Seen(0, 45, 520)};
	units[0].def.flags = Fx::UnitDefFlag::Building;
	units[0].def.ambient = Fx::AmbientKind::Power;
	Env e = rig.Ask();
	e.gates.why[size_t(Gate::Damage)] = e.gates.why[size_t(Gate::Ambient)] = Why::Guard;
	PollDamage(rig.s, rig.At(0), e, Views(units));
	PollAmbient(rig.s, rig.At(0), e, Views(units));
	KT1_CHECK(rig.s.damaged.Has(0) && rig.s.ambient.size() == 1);
	units[0].view.dist = rig.config.mid_dist + 1.0f;
	rig.scene.units[0] = Now(units[0]);
	EmitDamage(rig.s, rig.At(0), e);
	EmitAmbient(rig.s, rig.At(0), e, Views(units));
	KT1_CHECK_EQ(rig.Total(), 0u);
	PollDamage(rig.s, rig.At(15), e, Views(units));
	PollAmbient(rig.s, rig.At(15), e, Views(units));
	KT1_CHECK(rig.s.damaged.Size() == 0 && rig.s.ambient.empty());
	KT1_CHECK_EQ(rig.counters.skipped[size_t(Skip::Guard)], 2u);
}

KT1_CASE("UFXD-RECHECK", "attachments recheck sight and zoom even between emitter polls") {
	Rig rig(testCase, 30);
	std::vector<Seen> units{Seen(0, 20)};
	units[0].def.flags = Fx::UnitDefFlag::Building;
	units[0].def.ambient = Fx::AmbientKind::Power;
	const Env e = rig.Ask();
	PollDamage(rig.s, rig.At(0), e, Views(units));
	PollAmbient(rig.s, rig.At(0), e, Views(units));
	auto& now = rig.scene.units[0];
	now = Now(units[0]);
	now.visible = false;
	EmitDamage(rig.s, rig.At(0), e);
	EmitAmbient(rig.s, rig.At(0), e, Views(units));
	KT1_CHECK_EQ(rig.Total(), 0u);
	now.visible = true;
	now.dist = rig.config.mid_dist + 1;
	EmitDamage(rig.s, rig.At(24), e);
	KT1_CHECK_EQ(rig.Total(), 1u);
	KT1_CHECK_EQ(rig.Added(Pool::Smoke), 1u);
	UnitGone(rig.s, 0);
	SmokeWreck(rig.s, rig.At(25), e, 9, now.pos, now.radius, now.height, Faction::Human);
	KT1_CHECK_EQ(rig.s.lingering.empty(), false);
	rig.scene.sees = false;
	EmitLingering(rig.s, rig.At(25), e);
	KT1_CHECK_EQ(rig.counters.wreck, 0u);
	EmitLingering(rig.s, rig.At(900), e);
	KT1_CHECK(rig.s.lingering.empty());
}

KT1_CASE("UFXD-BURST", "a burning unit that is hit bursts once, from its body") {
	Rig rig(testCase, 30);
	std::vector<Seen> units{Seen(1, 20)};
	const Env e = rig.Ask();
	rig.scene.units[1] = Now(units[0]);
	PollDamage(rig.s, rig.At(0), e, Views(units));
	units[0].sample.health = 10;
	PollDamage(rig.s, rig.At(15), e, Views(units));
	EmitDamage(rig.s, rig.At(15), e);     // tick 15: no cadence is due but the flame's is not even: 15 % 2 != 0
	KT1_CHECK_EQ(rig.counters.bursts, 1u);
	KT1_CHECK_EQ(rig.Added(Pool::Spark), 6u);
	const auto& p = rig.P(Pool::Spark).slots[0];
	KT1_CHECK(Coloured(p, 1.0f, 0.72f, 0.32f));
	KT1_CHECK(p.posBirth[1] >= 10.0f + 20.0f * 0.25f && p.posBirth[1] <= 10.0f + 20.0f * 0.75f);
	EmitDamage(rig.s, rig.At(17), e);
	KT1_CHECK_EQ(rig.counters.bursts, 1u);
}

KT1_CASE("UFXD-BUDGET", "a refused request emits nothing and counts as skipped") {
	Rig rig(testCase, 30);
	rig.scene.admits = false;
	std::vector<Seen> units{Seen(1, 50)};
	Burn(rig, rig.Ask(), units, 0.1f);
	KT1_CHECK_EQ(rig.Total(), 0u);
	KT1_CHECK_EQ(rig.counters.skipped[size_t(Skip::Budget)], 1u);
}

KT1_RATE_CASE("UFXD-LINGER-GONE", "retire all lost, replaced or hidden wreck spots before another puff without affecting other sources") {
	Rig rig(testCase, testCase.StepsPerSecond());
	const Env e = rig.Ask();
	SmokeWreck(rig.s, rig.At(0), e, 7, {10, 20, 30}, 40.0f, 40.0f, Faction::Human, 2);
	SmokeWreck(rig.s, rig.At(0), e, 8, {60, 20, 30}, 10.0f, 10.0f, Faction::Human, 0);
	SmokeWreck(rig.s, rig.At(0), e, 9, {90, 20, 30}, 10.0f, 10.0f, Faction::Human, 4);
	KT1_CHECK_EQ(rig.s.lingering.size(), size_t(6));
	const auto sight = [](int32_t id, uint32_t serial) {
		if (id == 9) return WreckSight::Hidden;
		if ((id == 8 && serial == 0) || (id == 7 && serial == 3)) return WreckSight::Shown;
		return WreckSight::Lost;
	};
	RetireWreckSmoke(rig.s, sight);
	KT1_CHECK_EQ(rig.s.lingering.size(), size_t(1));
	KT1_CHECK_EQ(rig.s.lingering.at(0).feature, 8);
	EmitLingering(rig.s, rig.At(1), e);
	KT1_CHECK_EQ(rig.counters.wreck, 1u);
	SmokeWreck(rig.s, rig.At(1), e, 7, {40, 20, 30}, 10.0f, 10.0f, Faction::Human, 3);
	RetireWreckSmoke(rig.s, sight);
	KT1_CHECK_EQ(rig.s.lingering.size(), size_t(2));
	EmitLingering(rig.s, rig.At(1), e);
	KT1_CHECK_EQ(rig.counters.wreck, 2u);
	rig.s.lingering.push_back({});
	RetireWreckSmoke(rig.s, [](int32_t, uint32_t) { return WreckSight::Lost; });
	KT1_CHECK_EQ(rig.s.lingering.size(), size_t(1));
	KT1_CHECK_EQ(rig.s.lingering.at(0).feature, -1);
}

KT1_RATE_CASE("UFXD-LINGER", "a new wreck smokes for 4 to 11.5 s, fading, from more places the bigger it was; an unseen one not at all") {
	Rig rig(testCase, testCase.StepsPerSecond());
	const Env e = rig.Ask();
	SmokeWreck(rig.s, rig.At(0), e, 7, {10, 20, 30}, 10.0f, 10.0f, Faction::Human);     // 4.75 U in all: one place
	KT1_CHECK_EQ(rig.s.lingering.size(), size_t(1));
	const Lingering one = rig.s.lingering.at(0);
	KT1_CHECK(one.until >= 3.9f && one.until <= 11.6f);
	KT1_CHECK(one.size >= 0.5f && one.size <= 1.25f);
	KT1_CHECK(Near(one.pos.y, 20.0f + 10.0f * 0.4f));
	const int32_t whole = StepOfTime(one.until), every = KT1::Core::Rate::Every(0.26666666f);
	for (int32_t step = 0; step <= whole; step++) EmitLingering(rig.s, rig.At(step), e);
	KT1_CHECK_EQ(rig.counters.wreck, uint32_t((whole - 1) / every + 1));
	KT1_CHECK(rig.s.lingering.empty());
	const auto& first = rig.P(Pool::Smoke).slots[0];
	KT1_CHECK(Near(first.color[3], 0.28f));
	KT1_CHECK(Coloured(first, 0.36f, 0.35f, 0.34f));     // no grey mix
	KT1_CHECK(rig.P(Pool::Smoke).slots[rig.counters.wreck - 1].color[3] < 0.28f * 0.4f);
	SmokeWreck(rig.s, rig.At(0), e, 8, {10, 20, 30}, 40.0f, 40.0f, Faction::Human);     // 19 U: four places
	KT1_CHECK_EQ(rig.s.lingering.size(), size_t(4));
	rig.scene.sees = false;
	SmokeWreck(rig.s, rig.At(0), e, 9, {10, 20, 30}, 40.0f, 40.0f, Faction::Human);
	KT1_CHECK_EQ(rig.s.lingering.size(), size_t(4));
}

KT1_CASE("UFXD-LINGER-WATER", "a wreck over water does not smoke, afloat or on the bottom; one on the shore does") {
	Rig rig(testCase, 30);
	const Env e = rig.Ask();
	rig.scene.groundY = -20.0f;
	SmokeWreck(rig.s, rig.At(0), e, 7, {10, 0, 30}, 20.0f, 20.0f, Faction::Human);
	SmokeWreck(rig.s, rig.At(0), e, 8, {10, -20, 30}, 20.0f, 20.0f, Faction::Human);
	KT1_CHECK(rig.s.lingering.empty());
	rig.scene.groundY = -0.5f;
	SmokeWreck(rig.s, rig.At(0), e, 9, {10, 0, 30}, 20.0f, 20.0f, Faction::Human);
	KT1_CHECK_EQ(rig.s.lingering.empty(), false);
}

KT1_RATE_CASE("UFXD-BUILDING-FIRE", "a building smokes below 75 %, burns below 50 % and burns more below 25 %, each step added to the last") {
	uint32_t smoke[3] = {}, fire[3] = {};
	const float health[3] = {60, 40, 20};
	for (int i = 0; i < 3; i++) {
		Rig rig(testCase, testCase.StepsPerSecond());
		rig.book.structure[0].parts = {rig.book.damage[0][1].parts.at(0)};
		rig.book.structure[1].parts = rig.book.structure[2].parts = {rig.book.damage[0][1].parts.at(1)};
		std::vector<Seen> units{Seen(1, health[i], 100, Faction::Grey)};
		units[0].def.flags = Fx::UnitDefFlag::Building;
		Burn(rig, rig.Ask(), units, 2.0f);
		smoke[i] = rig.Added(Pool::Smoke);
		fire[i] = rig.Added(Pool::SpriteFire);
	}
	KT1_CHECK(smoke[0] > 0u && smoke[1] == smoke[0] && smoke[2] == smoke[0]);
	KT1_CHECK(fire[0] == 0u && fire[1] > 0u && fire[2] == 2u * fire[1]);
}

KT1_CASE("UFXD-IDLE-TIER", "a plant shows its faction's and tier's idle look; an empty row shows none; without a row the kind's") {
	Rig rig(testCase, 30);
	std::vector<Seen> units{Seen(0, 100)};
	units[0].def.flags = Fx::UnitDefFlag::Building;
	units[0].def.ambient = Fx::AmbientKind::Power;
	units[0].def.ambientTier = 2;
	const Env e = rig.Ask();
	rig.scene.units[0] = Now(units[0]);
	PollAmbient(rig.s, rig.At(0), e, Views(units));
	Recipe& own = rig.book.power[0][1];
	own.given = true;
	EmitAmbient(rig.s, rig.At(0), e, Views(units));
	KT1_CHECK_EQ(rig.Total(), 0u);
	own.parts = {rig.book.ambient[0].parts.at(0)};
	EmitAmbient(rig.s, rig.At(0), e, Views(units));
	KT1_CHECK_EQ(rig.Total(), 1u);
	units[0].def.ambientTier = 3;
	EmitAmbient(rig.s, rig.At(0), e, Views(units));
	KT1_CHECK_EQ(rig.Total(), 4u);
}

KT1_RATE_CASE("UFXD-AMBIENT", "structures pulse on their beat: a human plant glows and steams, smoke dropped at half detail") {
	Rig rig(testCase, testCase.StepsPerSecond());
	std::vector<Seen> units{Seen(3, 100)};
	units[0].def.flags = Fx::UnitDefFlag::Building;
	units[0].def.ambient = Fx::AmbientKind::Power;
	const Env e = rig.Ask();
	rig.scene.units[3] = Now(units[0]);
	PollAmbient(rig.s, rig.At(0), e, Views(units));
	KT1_CHECK_EQ(rig.counters.ambUnits, 1u);
	const int32_t period = KT1::Core::Rate::Every(1.3333333f);
	uint32_t beats = 0;
	for (int32_t step = 0; step < period * 3; step++) {
		EmitAmbient(rig.s, rig.At(step), e, Views(units));
		beats += (step + 3 * 7) % period == 0;
	}
	KT1_CHECK_EQ(beats, 3u);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 3u);
	KT1_CHECK_EQ(rig.Added(Pool::Smoke), 6u);
	KT1_CHECK_EQ(rig.counters.ambient, 9u);
	KT1_CHECK(Near(rig.P(Pool::Glow).slots[0].posBirth[1], 10.0f + 20.0f * 0.9f));
	units[0].view.dist = 2000;
	for (int32_t step = 0; step < period; step++) EmitAmbient(rig.s, rig.At(step), e, Views(units));
	KT1_CHECK_EQ(rig.Added(Pool::Smoke), 6u);
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 4u);
	units[0].sample.flags = 0;     // switched off
	for (int32_t step = 0; step < period; step++) EmitAmbient(rig.s, rig.At(step), e, Views(units));
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 4u);
}

KT1_CASE("UFXD-RIPPLE", "a jammer's ripple: sixteen glows on a ring moving outward; a Hadean plant never steams") {
	Rig rig(testCase, 30);
	std::vector<Seen> units{Seen(0, 100), Seen(1, 100, 100, Faction::Hadean)};
	units[0].def.ambient = Fx::AmbientKind::Jammer;     // a mobile jammer pulses too
	units[1].def.ambient = Fx::AmbientKind::Power;
	units[1].def.speed = 0;
	const Env e = rig.Ask();
	for (Seen& u : units) rig.scene.units[u.view.unit] = Now(u);
	PollAmbient(rig.s, rig.At(0), e, Views(units));
	EmitAmbient(rig.s, rig.At(0), e, Views(units));     // unit 0 on its beat
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 17u);
	const auto& ring = rig.P(Pool::Glow).slots[16];
	KT1_CHECK(Near(ring.posBirth[0], 6.0f) && Near(ring.posBirth[2], 50.0f) && Near(ring.velLife[0], 60.0f / 0.9f, 0.01f));
	EmitAmbient(rig.s, rig.At(33), e, Views(units));    // unit 1: (33 + 7) % 40 == 0
	KT1_CHECK_EQ(rig.Added(Pool::Glow), 19u);
	KT1_CHECK_EQ(rig.Added(Pool::Smoke), 0u);
}

KT1_CASE("UFXD-STRUCTURE", "a burning building uses its own recipe when the book has one; a mobile unit and an empty book keep the faction's") {
	Rig rig(testCase, 30);
	std::vector<Seen> units{Seen(1, 20), Seen(2, 20)};
	units[0].def.flags = Fx::UnitDefFlag::Building;
	units[1].def.speed = 2.0f;
	Part own = rig.book.damage[0][1].parts.at(0);
	own.every = 1;
	own.count = 3;
	own.secondary = false;
	rig.book.structure[1].parts = {own};
	const Env e = rig.Ask();
	for (Seen& u : units) rig.scene.units[u.view.unit] = Now(u);
	PollDamage(rig.s, rig.At(0), e, Views(units));
	EmitDamage(rig.s, rig.At(0), e);
	const uint32_t withOwn = rig.Added(Pool::Smoke);
	KT1_CHECK(withOwn >= 3u);
	rig.book.structure[1].parts.clear();     // no structure recipe: the faction's for both
	Rig plain(testCase, 30);
	plain.book.structure[1].parts.clear();
	for (Seen& u : units) plain.scene.units[u.view.unit] = Now(u);
	PollDamage(plain.s, plain.At(0), plain.Ask(), Views(units));
	EmitDamage(plain.s, plain.At(0), plain.Ask());
	KT1_CHECK(plain.Added(Pool::Smoke) < withOwn);
}

KT1_RATE_CASE("UFXD-SUB", "a damaged submarine only sparks: no smoke, fire or burst") {
	Rig rig(testCase, testCase.StepsPerSecond());
	std::vector<Seen> units{Seen(1, 20)};
	units[0].def.flags |= KT1::Core::Fx::UnitDefFlag::Submarine;
	Burn(rig, rig.Ask(), units, 2.0f);
	KT1_CHECK_EQ(rig.Added(Pool::Smoke), 0u);
	KT1_CHECK_EQ(rig.Added(Pool::SpriteFire), 0u);
	KT1_CHECK_EQ(rig.counters.fire, 0u);
	KT1_CHECK(rig.Added(Pool::Spark) > 0u);
}

KT1_CASE("UFXD-VOLUME", "damage plays by footprint volume: over 10 U^3 two at 1.5, over 20 three at 2.0; no footprint keeps one") {
	const UnitFxConfig c;
	KT1::Core::Fx::UnitDefFx def;
	def.speed = 2.0f;
	def.radius = 18.0f;
	def.xsize = 2;
	def.zsize = 2;
	def.height = 16.0f;     // 2 x 2 x 2 U = 8
	DamageLook look = DamageLookOf(c, def);
	KT1_CHECK(look.plays == 1 && look.size == 1.0f);
	def.height = 24.0f;     // 12
	look = DamageLookOf(c, def);
	KT1_CHECK(look.plays == 2 && look.size == 1.5f);
	def.height = 48.0f;     // 24
	look = DamageLookOf(c, def);
	KT1_CHECK(look.plays == 3 && look.size == 2.0f);
	def.xsize = 0;
	look = DamageLookOf(c, def);
	KT1_CHECK(look.plays == 1 && look.size == UnitSize(c, def));
}

KT1_RATE_CASE("UFXD-VOLUME-STEPS", "a big unit at the heavy step plays every step's parts three times; a small one once") {
	Rig small(testCase, testCase.StepsPerSecond()), big(testCase, testCase.StepsPerSecond());
	std::vector<Seen> a{Seen(1, 20)}, b{Seen(1, 20)};
	b[0].def.xsize = 2;
	b[0].def.zsize = 2;
	b[0].def.height = 48.0f;     // 24 U^3: three plays
	Burn(small, small.Ask(), a, 2.0f);
	Burn(big, big.Ask(), b, 2.0f);
	KT1_CHECK(small.Added(Pool::Smoke) > 0u);
	KT1_CHECK_EQ(big.Added(Pool::Smoke), 3u * small.Added(Pool::Smoke));
	KT1_CHECK_EQ(big.Added(Pool::Spark), 3u * small.Added(Pool::Spark));
	KT1_CHECK_EQ(big.counters.smoke, 3u * small.counters.smoke);
}

KT1_RATE_CASE("UFXD-STRUCTURE-STEPS", "a heavy building with its own recipe shows only that recipe, not the faction's stacked steps") {
	Rig rig(testCase, testCase.StepsPerSecond());
	std::vector<Seen> units{Seen(1, 20)};
	units[0].def.flags = Fx::UnitDefFlag::Building;
	rig.book.damage[0][2] = rig.book.damage[0][1];   // populate the optional third step to exercise the override
	Part own = rig.book.damage[0][2].parts.at(0);
	own.pool = Pool::Smoke;
	own.every = 1;
	own.count = 2;
	own.secondary = false;
	rig.book.structure[1].parts = {own};
	Burn(rig, rig.Ask(), units, 1.0f);
	KT1_CHECK_EQ(rig.Added(Pool::SpriteFire), 0u);     // the faction's flames are not added
	KT1_CHECK_EQ(rig.Added(Pool::Spark), 0u);
	KT1_CHECK(rig.Added(Pool::Smoke) >= 2u * static_cast<uint32_t>(KT1::Core::Rate::Steps(1.0f)) - 2u);
}

KT1_RATE_CASE("UFXD-SUB-VOLUME", "a big damaged submarine still only sparks, its plays applied to the sparks alone") {
	Rig rig(testCase, testCase.StepsPerSecond()), small(testCase, testCase.StepsPerSecond());
	std::vector<Seen> units{Seen(1, 20)}, one{Seen(1, 20)};
	for (Seen* u : {&units[0], &one[0]}) u->def.flags |= KT1::Core::Fx::UnitDefFlag::Submarine;
	units[0].def.xsize = 2;
	units[0].def.zsize = 2;
	units[0].def.height = 48.0f;
	Burn(rig, rig.Ask(), units, 2.0f);
	Burn(small, small.Ask(), one, 2.0f);
	KT1_CHECK_EQ(rig.Added(Pool::Smoke), 0u);
	KT1_CHECK_EQ(rig.Added(Pool::SpriteFire), 0u);
	KT1_CHECK(small.Added(Pool::Spark) > 0u);
	KT1_CHECK_EQ(rig.Added(Pool::Spark), 3u * small.Added(Pool::Spark));
}

KT1_RATE_CASE("UFXD-FIRE-ENDS", "a hit unit burns two seconds, smokes two more and stops; a new hit starts it again") {
	Rig rig(testCase, testCase.StepsPerSecond());
	rig.config.damage_fire_s = rig.config.damage_smoke_s = 2.0f;
	const Env e = rig.Ask();
	std::vector<Seen> units{Seen(1, 100)};
	const int32_t poll = KT1::Core::Rate::Every(rig.config.poll_s);
	const auto run = [&](float from, float to) {     // fire and smoke made between two times
		const uint32_t fire = rig.counters.fire, smoke = rig.counters.smoke;
		for (int32_t step = KT1::Core::Rate::Steps(from); step < KT1::Core::Rate::Steps(to); step++) {
			rig.scene.units[1] = Now(units[0]);
			if (step % poll == 0) PollDamage(rig.s, rig.At(step), e, Views(units));
			EmitDamage(rig.s, rig.At(step), e);
		}
		return std::pair(rig.counters.fire - fire, rig.counters.smoke - smoke);
	};
	KT1_CHECK(run(0.0f, 1.0f) == std::pair(0u, 0u));
	units[0].sample.health = 20.0f;
	const auto burning = run(1.0f, 3.0f), smoking = run(3.0f, 5.0f), out = run(5.0f, 20.0f);
	KT1_CHECK_MSG(burning.first > 0 && burning.second > 0, "fire and smoke for two seconds");
	KT1_CHECK_MSG(smoking.first == 0 && smoking.second > 0, "then smoke alone");
	KT1_CHECK_MSG(out == std::pair(0u, 0u), "then nothing, however long it stays damaged");
	KT1_CHECK_EQ(rig.s.damaged.Size(), 0);
	units[0].sample.health = 15.0f;
	KT1_CHECK_MSG(run(20.0f, 22.0f).first > 0 && run(24.0f, 26.0f) == std::pair(0u, 0u), "a new hit burns as long again");
	std::vector<Seen> late{Seen(2, 20)};
	rig.scene.units[2] = Now(late[0]);
	PollDamage(rig.s, rig.At(KT1::Core::Rate::Steps(30.0f)), e, Views(late));
	KT1_CHECK_MSG(rig.s.damaged.Size() == 0, "a unit that comes into view damaged is not on fire");
}
