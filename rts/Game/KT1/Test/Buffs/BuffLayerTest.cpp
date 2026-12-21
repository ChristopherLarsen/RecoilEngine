/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 buff layer core cases (13-008, 06-081): damage rounding and a weapon's on-fire buff data.

#include "Game/KT1/Core/Buffs/BuffLayer.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Buffs;

KT1_CASE("BUFFS-DMG", "damage is (base + add) * mult, rounded down; neutral leaves the base") {
	Sum s;
	s.add = 5.0f;
	s.mult = 1.5f;
	KT1_CHECK_EQ(ApplyDamage(100.0f, s), 157.0f);   // 105 * 1.5 = 157.5
	KT1_CHECK(Neutral(Sum{}));
	KT1_CHECK_EQ(ApplyDamage(10.0f, Sum{-20.0f, 1.0f}), 0.0f);   // never below 0
}

KT1_CASE("BUFFS-ONFIRE", "on_fire_buff reads entries of affect add mult seconds") {
	const auto v = ParseOnFire("rate_of_fire 0 0.5 4; damage 10 1 2.5");
	KT1_CHECK_EQ(v.size(), size_t(2));
	KT1_CHECK(v[0].buff.affect == Affect::RateOfFire);
	KT1_CHECK_EQ(v[0].buff.mult, 0.5f);
	KT1_CHECK_EQ(v[0].frames, 120);
	KT1_CHECK(v[1].buff.affect == Affect::Damage);
	KT1_CHECK_EQ(v[1].buff.add, 10.0f);
	KT1_CHECK_EQ(v[1].frames, 75);
}

KT1_CASE("BUFFS-ONFIRE-BAD", "an entry that does not read is dropped, the rest kept") {
	KT1_CHECK(ParseOnFire("").empty());
	KT1_CHECK(ParseOnFire("nothing 1 1 1").empty());
	KT1_CHECK(ParseOnFire("damage 1 1").empty());      // no seconds
	KT1_CHECK(ParseOnFire("damage 1 1 0").empty());    // no time
	KT1_CHECK(ParseOnFire("damage nan 1 1; damage 1 inf 1; range 0 2 1e30").empty());
	KT1_CHECK(ParseOnFire("damage 1 1 2junk; range 0+1 4").empty());
	KT1_CHECK(ParseOnFire("damage 0 1 1", 0).empty());
	const auto spaced = ParseOnFire(" \trange\t0 1 0.5\n", 10);
	KT1_CHECK(spaced.size() == 1 && spaced[0].frames == 5);
	KT1_CHECK_EQ(ParseOnFire("bad; range 0 2 1").size(), size_t(1));
}
KT1_CASE("BUFFS-INTEL", "13-008 / 12-014 vision, radar and omni radius buffs: (base + add) * mult, zero turns the sensor off") {
	KT1_CHECK(AffectNamed("vision") == Affect::Vision && AffectNamed("radar") == Affect::Radar && AffectNamed("omni") == Affect::Omni);
	KT1_CHECK(AffectNamed("sonar") == Affect::Sonar);
	const Buff list[] = {{Affect::Radar, 10.0f, 1.0f}, {Affect::Radar, 0.0f, 1.5f}, {Affect::Vision, 0.0f, 0.0f}};
	const Sums s = Total(list);
	KT1_CHECK_EQ(Apply(100.0f, s[size_t(Affect::Radar)]), 165.0f);     // (100 + 10) * 1.5
	KT1_CHECK_EQ(Apply(30.0f, s[size_t(Affect::Vision)]), 0.0f);       // a zero multiplier blinds it
	KT1_CHECK_EQ(Apply(50.0f, s[size_t(Affect::Omni)]), 50.0f);        // untouched stays the base
}

KT1_CASE("BUFFS-DS67-FRESH-REWRITES", "after a load the first recompute re-derives layer-only stats from the def") {
	const Sum neutral{};
	Sum gun;
	gun.mult = 0.5f;
	KT1_CHECK(MustWrite(true, neutral, neutral));    // fresh after load: removing GUN must restore the def reload
	KT1_CHECK(!MustWrite(false, neutral, neutral));  // settled, no change: no write
	KT1_CHECK(MustWrite(false, neutral, gun));       // in-match removal: the change is seen
	KT1_CHECK(MustWrite(false, gun, neutral));
	KT1_CHECK_EQ(ApplyReload(36.0f, neutral), 36.0f);  // the rewrite from the def gives hum_cmd_gun's 36 ticks back
	KT1_CHECK_EQ(ApplyReload(36.0f, gun), 18.0f);
}

// The deputies' gun upgrades. PARITY: community-patched values, map units; the ranges and radii reach the engine in elmos.
KT1_CASE("BUFFS-DEPUTY-HE", "HE ordnance: the main gun reaches 35 with 2 more damage radius, the other weapons stay") {
	const Buff he[] = {{Affect::Range, 80.0f, 1.0f, 1}, {Affect::Splash, 16.0f, 1.0f, 1}};
	const Sums gun = Total(he, 1), other = Total(he, 2), unit = Total(he);
	KT1_CHECK_EQ(Apply(200.0f, gun[size_t(Affect::Range)]), 280.0f);   // 25 -> 35 map units
	KT1_CHECK_EQ(Apply(0.0f, gun[size_t(Affect::Splash)]), 16.0f);     // 0 -> 2
	KT1_CHECK(Neutral(other[size_t(Affect::Range)]) && Neutral(other[size_t(Affect::Splash)]));
	KT1_CHECK(Neutral(unit[size_t(Affect::Range)]));
}

KT1_CASE("BUFFS-DEPUTY-FOCUS", "focus convertor: 200 more damage and range 35 on the main gun alone, and both go with it") {
	const Buff focus[] = {{Affect::Damage, 200.0f, 1.0f, 1}, {Affect::Range, 80.0f, 1.0f, 1}};
	const Sums gun = Total(focus, 1);
	KT1_CHECK_EQ(ApplyDamage(300.0f, gun[size_t(Affect::Damage)]), 500.0f);
	KT1_CHECK_EQ(Apply(200.0f, gun[size_t(Affect::Range)]), 280.0f);
	KT1_CHECK(Neutral(Total(focus, 2)[size_t(Affect::Damage)]));
	const Sums removed = Total({}, 1);
	KT1_CHECK(MustWrite(false, removed[size_t(Affect::Damage)], gun[size_t(Affect::Damage)]));   // removal writes the def's value back
	KT1_CHECK(MustWrite(true, removed[size_t(Affect::Range)], removed[size_t(Affect::Range)]));  // and so does a removal after a load
}

KT1_CASE("BUFFS-DEPUTY-SUPPRESS", "stability suppressant: 3.5 more damage radius and range 40; a buff for every weapon still adds up") {
	const Buff list[] = {{Affect::Splash, 28.0f, 1.0f, 1}, {Affect::Range, 80.0f, 1.0f, 1}, {Affect::Range, 0.0f, 0.5f}};
	KT1_CHECK_EQ(Apply(0.0f, Total(list, 1)[size_t(Affect::Splash)]), 28.0f);
	KT1_CHECK_EQ(Apply(240.0f, Total(list, 1)[size_t(Affect::Range)]), 160.0f);   // (240 + 80) * 0.5
	KT1_CHECK_EQ(Apply(240.0f, Total(list, 2)[size_t(Affect::Range)]), 120.0f);
}
}
