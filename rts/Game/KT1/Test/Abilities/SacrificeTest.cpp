/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Abilities core cases (SPC-007 v2): a roster engineer's sacrifice, its 0.63 donation and the site's gain.

#include <cmath>

#include "Game/KT1/Core/Abilities/AbilitiesState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Abilities;

bool Near(float a, float b) { return std::fabs(a - b) <= 1e-6f; }
}

KT1_CASE("SPC-007-SITE", "a queued sacrifice requires an allied ground site still under construction on arrival") {
	Def donor;
	donor.shareM = 0.6f;
	KT1_CHECK(!CanSacrifice(donor, true, false, true));
	donor.shareE = 0.6f;
	KT1_CHECK(CanSacrifice(donor, true, false, true));
	KT1_CHECK(!CanSacrifice(donor, false, false, true));
	KT1_CHECK(!CanSacrifice(donor, true, true, true));
	KT1_CHECK(!CanSacrifice(donor, true, false, false));
	donor.shareM = -1.0f;
	KT1_CHECK(!CanSacrifice(donor, true, false, true));
}

KT1_CASE("SPC-007-UPGRADE", "a running command-unit upgrade takes a sacrifice like a site, banked into its progress (DS-000126)") {
	Def donor;
	donor.shareM = 0.6f;
	donor.shareE = 0.6f;
	KT1_CHECK(!CanSacrifice(donor, true, false, false, false));
	KT1_CHECK(CanSacrifice(donor, true, false, false, true));
	KT1_CHECK(!CanSacrifice(donor, false, false, false, true));
	KT1_CHECK(Near(Sacrificed(0.5f, 100, 1000, 0.6f, 0.6f, 400, 4000), 0.65f));
}

KT1_CASE("SPC-007-DAMAGED", "OR9d: a damaged finished ally takes a sacrifice; one at full health does not") {
	Def donor;
	donor.shareM = 0.6f;
	donor.shareE = 0.6f;
	KT1_CHECK(CanSacrifice(donor, true, false, false, false, true));
	KT1_CHECK(!CanSacrifice(donor, true, false, false, false, false));
	KT1_CHECK(!CanSacrifice(donor, true, true, false, false, true));    // in the air
	KT1_CHECK(!CanSacrifice(donor, false, false, false, false, true));   // not an ally
	KT1_CHECK(Near(Sacrificed(0, 100, 1000, 0.6f, 0.6f, 400, 8000), 0.075f));   // the share of its health it gains
}

KT1_CASE("SPC-007", "a roster engineer's 0.63 shares: the smaller fraction, energy when it limits, capped at 1 (SPC-007 R2, R3)") {
	KT1_CHECK(Near(Sacrificed(0.25f, 100, 1000, 0.63f, 0.63f, 100, 1000), 0.88f));
	KT1_CHECK(Near(Sacrificed(0.25f, 100, 1000, 0.63f, 0.63f, 100, 2000), 0.565f));
	KT1_CHECK(Near(Sacrificed(0.75f, 100, 0, 0.63f, 0.63f, 100, 0), 1.0f));
	KT1_CHECK(Sacrificed(0.25f, 100, 0, -0.5f, 0.5f, 100, 0) == 0.25f);
	KT1_CHECK(Sacrificed(0.25f, 100, 0, 0.5f, 0.5f, 0, 0) == 0.25f);
}

KT1_CASE("SPC-007-DEPUTY", "a deputy sacrifices only while the upgrade that grants the order is installed") {
	State s;
	s.names = {"SHIELD", "SACRIFICE"};
	Upgraded deputy;
	deputy.other = true;
	deputy.installed = {1};
	s.units[7] = deputy;
	KT1_CHECK(SacrificeOpen(s, 7, ""));            // an engineer's def names no upgrade
	KT1_CHECK(!SacrificeOpen(s, 7, "SACRIFICE"));
	s.units[7].installed.insert(2);
	KT1_CHECK(SacrificeOpen(s, 7, "SACRIFICE"));
	s.units[7].installed.erase(2);
	KT1_CHECK(!SacrificeOpen(s, 7, "SACRIFICE"));  // gone with the upgrade, also for an order under way
	KT1_CHECK(!SacrificeOpen(s, 8, "SACRIFICE"));  // no upgrade set at all
}

KT1_CASE("SPC-007-DELAY", "a sacrifice in reach lands after the delay; another site or a break in the order starts it anew") {
	float site = 0, at = 0, seen = 0;
	const auto Due = [&](float target, float step) { return KT1::Core::Abilities::SacrificeDue(site, at, seen, target, step, 30, 31); };
	KT1_CHECK(!Due(7, 100) && !Due(7, 116));
	KT1_CHECK(Due(7, 132));
	KT1_CHECK(!Due(8, 148));
	KT1_CHECK(!Due(8, 200));   // not asked for longer than the delay: the order was off
	KT1_CHECK(Due(8, 230));
	float s = 0, a = 0, n = 0;   // at 10 steps a second the delay is 10 and the engine still asks every 15
	const auto Slow = [&](float step) { return KT1::Core::Abilities::SacrificeDue(s, a, n, 7, step, 10, 31); };
	KT1_CHECK(!Slow(100));
	KT1_CHECK(Slow(115));
}
