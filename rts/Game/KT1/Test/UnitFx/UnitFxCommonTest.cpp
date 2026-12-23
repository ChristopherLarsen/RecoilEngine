/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitFx Core tests: the shared pool, generator and roster lookups, the emitter key and the caps (LUA-FREE D03).

#include "Game/KT1/Test/UnitFx/UnitFxTestRig.h"

#include "Game/KT1/Draw/FxCommon/FxParticles.h"
#include "Game/KT1/Draw/FxCommon/FxShapes.h"

#include <cmath>

using namespace UnitFxTest;
namespace FxDraw = KT1::FxDraw;

KT1_CASE("UFXC-VIEW", "a paused focus change clears old particles, returning to full view preserves them") {
	FxDraw::EffectView viewer;
	KT1_CHECK(!viewer.NeedsClear(0, true, 20));
	KT1_CHECK(!viewer.NeedsClear(1, true, 20));
	KT1_CHECK(viewer.NeedsClear(1, false, 20));
	KT1_CHECK(!viewer.NeedsClear(1, false, 21));
	KT1_CHECK(viewer.NeedsClear(2, false, 21));
	KT1_CHECK(!viewer.NeedsClear(2, true, 21));
	KT1_CHECK(viewer.NeedsClear(2, true, 0));
}

// PARITY: faf-re particles/ParticleRenderBuckets.cpp:567-633: only what has ended gives its place back; without one the new particles are dropped
KT1_CASE("UFXC-POOL-RING", "a full pool drops the new particle, an ended one gives its slot, the dirty range and the end time follow") {
	FxDraw::ParticlePool pool;
	FxDraw::ParticlePoolConfig c;
	c.max = 4;
	FxDraw::InitPool(pool, c);
	FxDraw::ParticleAdd a;
	a.birth = 1.0f;
	a.life = 2.0f;
	for (int i = 0; i < 3; i++) {
		a.pos.x = float(i);
		FxDraw::AddParticle(pool, a);
	}
	KT1_CHECK_EQ(pool.used, 3);
	KT1_CHECK_EQ(pool.dirtyLo, 0);
	KT1_CHECK_EQ(pool.dirtyHi, 3);
	KT1_CHECK_EQ(pool.lastEnd, 3.0f);
	pool.dirtyLo = pool.dirtyHi = 0;     // uploaded
	for (int i = 3; i < 6; i++) {
		a.pos.x = float(i);
		FxDraw::AddParticle(pool, a);
	}
	KT1_CHECK_EQ(pool.used, 4);
	KT1_CHECK_EQ(pool.added, 4u);      // the last two found no room
	KT1_CHECK_EQ(pool.slots[0].posBirth[0], 0.0f);
	KT1_CHECK_EQ(pool.slots[1].posBirth[0], 1.0f);
	a.birth = 4.0f;
	a.lead = 1.5f;                     // written at 2.5 s: all four still live
	KT1_CHECK_EQ(FxDraw::AddParticle(pool, a), -1);
	a.lead = 0.0f;
	a.birth = 3.0f;                    // they end now
	a.life = 9.0f;
	for (int i = 4; i < 6; i++) {
		a.pos.x = float(i);
		KT1_CHECK_EQ(FxDraw::AddParticle(pool, a), i - 4);
	}
	KT1_CHECK_EQ(pool.next, 2);
	KT1_CHECK_EQ(pool.slots[0].posBirth[0], 4.0f);
	KT1_CHECK_EQ(pool.slots[3].posBirth[0], 3.0f);
	KT1_CHECK_EQ(pool.dirtyLo, 0);     // wrapped: all of it
	KT1_CHECK_EQ(pool.dirtyHi, 4);
	pool.next = 0;                     // the two long ones are next in line: passed over, the ended slot behind them is taken
	KT1_CHECK_EQ(FxDraw::AddParticle(pool, a), 2);
	FxDraw::ClearPool(pool);
	KT1_CHECK_EQ(pool.used, 0);
	KT1_CHECK_EQ(pool.slots[0].velLife[3], 0.0f);
	FxDraw::ParticlePool none;
	c.max = 0;
	FxDraw::InitPool(none, c);
	FxDraw::AddParticle(none, a);
	KT1_CHECK_EQ(none.added, 0u);
}

KT1_CASE("UFXC-POOL-IMPLODE", "an implosion starts on the sphere and ends at the centre, the same for the same seed") {
	FxDraw::ParticlePool a, b;
	FxDraw::ParticlePoolConfig c;
	c.max = 16;
	FxDraw::InitPool(a, c);
	FxDraw::InitPool(b, c);
	FxDraw::Implode(a, {10, 20, 30}, 8.0f, 12, 0.0f, 0.5f, 2.0f, 1.0f, {}, {}, 77);
	FxDraw::Implode(b, {10, 20, 30}, 8.0f, 12, 0.0f, 0.5f, 2.0f, 1.0f, {}, {}, 77);
	KT1_CHECK_EQ(a.added, 12u);
	for (int i = 0; i < 12; i++) {
		const auto& p = a.slots[i];
		const float dx = p.posBirth[0] - 10, dy = p.posBirth[1] - 20, dz = p.posBirth[2] - 30;
		KT1_CHECK(Near(std::sqrt(dx * dx + dy * dy + dz * dz), 8.0f));
		KT1_CHECK(Near(p.posBirth[0] + p.velLife[0] * 0.5f, 10.0f));
		KT1_CHECK_EQ(p.posBirth[0], b.slots[i].posBirth[0]);
	}
}

KT1_CASE("UFXC-RANDOM", "the minimal standard generator: the Lua's numbers, inside their ranges, repeatable") {
	FxDraw::Random r(1);
	KT1_CHECK(Near(r.Unit(), 16807.0f / 2147483647.0f, 1e-9f));
	KT1_CHECK(Near(r.Unit(), 282475249.0f / 2147483647.0f, 1e-6f));
	FxDraw::Random zero(0), one(1);
	KT1_CHECK_EQ(zero.Unit(), one.Unit());
	FxDraw::Random a, b;
	a.SeedFrom(3, 4, 5);
	b.SeedFrom(3, 4, 5);
	KT1_CHECK_EQ(a.Unit(), b.Unit());
	b.SeedFrom(3, 4, 6);
	a.SeedFrom(3, 4, 5);
	KT1_CHECK(a.Unit() != b.Unit());
	int low = 0, high = 0;
	for (int i = 0; i < 2000; i++) {
		const float u = a.Unit();
		KT1_CHECK(u > 0.0f && u < 1.0f);
		const int32_t k = a.Int(1, 2);
		KT1_CHECK(k == 1 || k == 2);
		low += k == 1;
		high += k == 2;
		const float s = a.Signed();
		KT1_CHECK(s > -1.0f && s < 1.0f);
	}
	KT1_CHECK(low > 800 && high > 800);
}

KT1_CASE("UFXC-ROSTER", "a faction's colour by role, white for a faction without a row, keys by name") {
	Rig rig(testCase, 30);
	const auto& hum = FxDraw::LookOfFaction(rig.roster, Faction::Human);
	KT1_CHECK(Near(FxDraw::ColourOf(hum, FxDraw::RoleOf("spark")).g, 0.72f));
	KT1_CHECK(Near(FxDraw::ColourOf(hum, FxDraw::RoleOf("nonsense")).g, 0.6f));
	KT1_CHECK(Near(FxDraw::ColourOf(FxDraw::LookOfFaction(rig.roster, Faction::Arachnid), FxDraw::PaletteRole::Ichor).r, 0.5f));
	FxDraw::RosterConfig empty;
	KT1_CHECK_EQ(FxDraw::LookOfFaction(empty, Faction::Grey).main[2], 1.0f);
	FxDraw::KeyTable table;
	FxDraw::BuildKeys(table, {"b", "c", "a"});
	KT1_CHECK_EQ(FxDraw::KeyOf(table, "a"), 2);
	KT1_CHECK_EQ(FxDraw::KeyOf(table, "b"), 0);
	KT1_CHECK_EQ(FxDraw::KeyOf(table, "d"), Fx::NO_KEY);
}

KT1_CASE("UFXC-KEY", "health bands at 75, 50 and 25%, none while built; detail by distance, icon and gates; size by radius") {
	Rig rig(testCase, 30);
	UnitFxConfig c;
	const float health[] = {100, 75, 74, 50, 49, 25, 24, 1, 0};
	const HealthBand band[] = {HealthBand::None, HealthBand::None, HealthBand::Light, HealthBand::Light, HealthBand::Medium,
		HealthBand::Medium, HealthBand::Heavy, HealthBand::Heavy, HealthBand::None};
	for (int i = 0; i < 9; i++) KT1_CHECK(HealthBandOf(c, health[i], 100, 1) == band[i]);
	KT1_CHECK(HealthBandOf(c, 10, 100, 0.5f) == HealthBand::None);
	KT1_CHECK(HealthBandOf(c, 10, 0, 1) == HealthBand::None);
	KT1_CHECK(DetailOf(c, 100, false, true, true) == DetailBand::Full);
	KT1_CHECK(DetailOf(c, c.near_dist, false, true, true) == DetailBand::Full);
	KT1_CHECK(DetailOf(c, c.near_dist + 1, false, true, true) == DetailBand::Half);
	KT1_CHECK(DetailOf(c, c.mid_dist + 1, false, true, true) == DetailBand::None);
	KT1_CHECK(DetailOf(c, 100, true, true, true) == DetailBand::None);
	KT1_CHECK(DetailOf(c, 100, false, false, true) == DetailBand::Half);
	KT1_CHECK(DetailOf(c, 100, false, false, false) == DetailBand::None);
	KT1_CHECK_EQ(SizeFactor(c, 4), c.size_min);
	KT1_CHECK_EQ(SizeFactor(c, c.size_ref), 1.0f);
	KT1_CHECK(SizeFactor(c, 80) > 1.0f);
	KT1_CHECK_EQ(SizeFactor(c, 5000), c.size_max);
}

KT1_CASE("UFXC-CAPS", "the caps are linear between the option's points: Low off, Medium 60, High 200") {
	const UnitFxConfig c;
	KT1_CHECK_EQ(CapAt(c.damage_caps, 0.0f), 0);
	KT1_CHECK_EQ(CapAt(c.damage_caps, 0.5f), 0);
	KT1_CHECK_EQ(CapAt(c.damage_caps, 0.75f), 30);
	KT1_CHECK_EQ(CapAt(c.damage_caps, 1.0f), 60);
	KT1_CHECK_EQ(CapAt(c.damage_caps, 2.0f), 200);
	KT1_CHECK_EQ(CapAt(c.damage_caps, 3.0f), 200);
	KT1_CHECK_EQ(CapAt(c.walker_caps, 1.0f), 150);
	KT1_CHECK_EQ(CapAt(c.walker_caps, 2.0f), 400);
}

KT1_CASE("UFXC-SWITCH", "why an optional effect does not start: effects off, switch, guard") {
	KT1_CHECK(WhyNot({true, true, false, true}) == Why::Open);
	KT1_CHECK(WhyNot({false, true, false, true}) == Why::EffectsOff);
	KT1_CHECK(WhyNot({true, false, false, true}) == Why::Switch);
	KT1_CHECK(WhyNot({true, true, true, true}) == Why::Guard);
	KT1_CHECK(WhyNot({true, true, true, false}) == Why::Open);
}

KT1_CASE("UFXC-BOOK", "recipes resolve to pools, roles and steps; a recipe the config lacks is named") {
	Rig rig(testCase, 30);
	const Part& fire = rig.book.damage[0][1].parts.at(1);
	KT1_CHECK(fire.pool == Pool::Glow && fire.sprite == Pool::SpriteFire);
	KT1_CHECK_EQ(fire.every, 2);
	KT1_CHECK_EQ(rig.book.damage[0][0].parts.at(0).every, 12);
	KT1_CHECK_EQ(rig.book.ambient[0].period, 40);
	KT1::Core::Rate::SetStepsPerSecond(10);
	const Book slow = MakeBook(rig.config);
	KT1_CHECK_EQ(slow.damage[0][0].parts.at(0).every, 4);
	KT1_CHECK_EQ(slow.damage[0][1].parts.at(1).every, 1);
	const Book none = MakeBook(UnitFxConfig{});
	KT1_CHECK(none.missing.size() > 20 && none.damage[0][0].parts.empty());
}

KT1_CASE("UFXC-POOL-GROWTH", "a pool grows with the square root of age unless its data says otherwise; an even growth is behind it all the way") {
	const FxDraw::ParticlePoolConfig plain;
	for (const float age : {0.0f, 0.04f, 0.25f, 0.64f, 1.0f}) KT1_CHECK_EQ(FxDraw::GrowthAt(age, plain.grow), std::sqrt(age));
	KT1_CHECK_EQ(FxDraw::GrowthAt(0.25f, 1.0f), 0.25f);
	KT1_CHECK_EQ(FxDraw::GrowthAt(1.0f, 1.0f), 1.0f);
	KT1_CHECK_EQ(FxDraw::GrowthAt(0.25f, 0.0f), 0.5f);     // not a curve: the default
}

KT1_CASE("UFXC-RIBBON-FADE", "a ribbon pool without a fade of its own keeps the old one") {
	KT1_CHECK_EQ(FxDraw::RibbonPoolConfig{}.fade, 1.6f);
}
