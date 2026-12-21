/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 IntelCoverage: a fake blip's fixed offset from its jammer (REQ SPC-006 v3), as the original's ComputeJamOffset.

#include <array>
#include <cmath>

#include "Game/KT1/Core/IntelCoverage/CoveragePlan.h"
#include "Game/KT1/Core/IntelCoverage/CoverageState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using namespace KT1::Core::IntelCoverage;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

} // namespace

KT1_CASE("INTEL-BLIP", "02-009: contact follows its observer, surviving lost sight only with memory or detection") {
	Army first, other;
	first.Set(7, Seen::Sight);
	KT1_CHECK(BlipOf(first.Of(7), false) == BlipKind::Sight);
	KT1_CHECK(BlipOf(other.Of(7), false) == BlipKind::Absent);
	first.Set(7, Seen::Contact);
	KT1_CHECK(BlipOf(first.Of(7), true) == BlipKind::Contact);
	first.Set(7, Seen::None);
	KT1_CHECK(BlipOf(first.Of(7), false) == BlipKind::Absent);
	KT1_CHECK(BlipOf(first.Of(7), true) == BlipKind::Remembered);
	first.Set(7, Seen::Nothing);   // destroyed out of sight
	KT1_CHECK(BlipOf(first.Of(7), true) == BlipKind::Remembered);
	KT1_CHECK(BlipOf(first.Of(7), false) == BlipKind::Absent);
}

KT1_CASE("INTEL-BLIP-RETIRE", "02-009: notify once per observer, even if an id was reused in the same pass") {
	BlipWatches watches;
	watches[{1, 7}] = {11};
	watches[{2, 7}] = {12};
	watches[{0, 8}] = {10, true};
	const auto view = [](int army, int unit) {
		if (unit == 8) return BlipKind::Sight;   // a replacement
		return army == 1 ? BlipKind::Remembered : BlipKind::Absent;
	};
	const auto ready = RetireBlips(watches, view);
	KT1_CHECK(ready.size() == 2 && ready[0].second == 10 && ready[1].second == 12);
	KT1_CHECK(RetireBlips(watches, view).empty());
	const auto confirmed = RetireBlips(watches, [](int, int) { return BlipKind::Absent; });
	KT1_CHECK(confirmed.size() == 1 && confirmed[0].second == 11 && watches.empty());
}

KT1_CASE("INTEL-SPOOF-EDGE", "contact displacement cannot push a marker into an off-map cell") {
	KT1_CHECK(ContactCentre(-42, 32, 4096) == 16);
	KT1_CHECK(ContactCentre(32, 32, 4096) == 48);
	KT1_CHECK(ContactCentre(4140, 32, 4096) == 4080);
	KT1_CHECK(ContactCentre(96, 32, 72) == 68);
	KT1_CHECK(ContactCentre(3, 32, 16) == 8);
}

KT1_CASE("JAMOFF-RANGE", "the radius is picked in [min,max) and the magnitude in [0,picked), no sqrt") {
	const std::array<float, 2> atMin = JamOffset(1.3125f, 3.28125f, 8.0f, 0.0f, 0.0f, 0.5f, std::cos, std::sin);
	KT1_CHECK_EQ(atMin[0], 5.25f);   // 0.5 * min * 8
	KT1_CHECK_EQ(atMin[1], 0.0f);
	const std::array<float, 2> atMid = JamOffset(1.3125f, 3.28125f, 8.0f, 0.5f, 0.0f, 1.0f, std::cos, std::sin);
	KT1_CHECK_EQ(atMid[0], 18.375f);   // (min + (max - min) / 2) * 8
	const std::array<float, 2> atTop = JamOffset(1.3125f, 3.28125f, 8.0f, 0.999999f, 0.25f, 1.0f, std::cos, std::sin);
	KT1_CHECK(std::abs(atTop[0]) < 0.001f);
	KT1_CHECK(atTop[1] > 26.2f && atTop[1] < 26.25f);   // max exclusive
}

KT1_CASE("JAMOFF-FIXED", "min equal to max gives the same radius whatever the radius draw") {
	const std::array<float, 2> a = JamOffset(9.1875f, 9.1875f, 8.0f, 0.0f, 0.0f, 0.5f, std::cos, std::sin);
	const std::array<float, 2> b = JamOffset(9.1875f, 9.1875f, 8.0f, 0.999999f, 0.0f, 0.5f, std::cos, std::sin);
	KT1_CHECK_EQ(a[0], b[0]);
	KT1_CHECK_EQ(a[0], 36.75f);   // 0.5 * 9.1875 * 8
	const std::array<float, 2> c = JamOffset(9.1875f, 9.1875f, 8.0f, 0.25f, 0.0f, 1.0f, std::cos, std::sin);   // named: KT1_CHECK_EQ binds a reference, a temporary's element would dangle
	KT1_CHECK_EQ(c[0], 73.5f);
}

KT1_CASE("JAMOFF-VISIBLE", "12-024: false contacts reach hostile radar and are revealed independently to each observer") {
	Army one, two;
	const int fake = 23;
	KT1_CHECK(!one.ShowFake(fake, false, false, true));
	KT1_CHECK(!one.ShowFake(fake, false, true, false));
	KT1_CHECK(one.ShowFake(fake, false, true, true));
	KT1_CHECK(!one.ShowFake(fake, true, false, false));  // sight, even with radar off
	KT1_CHECK(!one.ShowFake(fake, false, true, true));   // still known after sight leaves
	KT1_CHECK(two.ShowFake(fake, false, true, true));
	KT1_CHECK(one.ShowFake(fake + 1, false, true, true));
}

KT1_CASE("JAMOFF-SAVE", "a fake's offset and the def's minimum radius save and read back") {
	State s;
	s.book.Reset(64);
	s.jamOffset[20] = {1.5f, -2.5f};
	s.defs.resize(2);
	s.defs[1].jamRadius = 5.25f;
	s.defs[1].jamRadiusMin = 2.625f;
	Writer w;
	Save(s, w);
	State t;
	t.book.Reset(64);
	Reader r(w.Bytes());
	KT1_CHECK(Load(t, 64, r) && r.AtEnd());
	KT1_CHECK_EQ(t.jamOffset[20][0], 1.5f);
	KT1_CHECK_EQ(t.jamOffset[20][1], -2.5f);
	KT1_CHECK_EQ(t.defs[1].jamRadiusMin, 2.625f);
	Writer again;
	Save(t, again);
	KT1_CHECK(again.Bytes() == w.Bytes());
}

KT1_CASE("SPC-006-DEPUTY-JAMMER", "an upgrade's jammer works only while the upgrade gives the unit its switch; other jammers follow activation") {
	KT1_CHECK(!JamSwitchedOn(true, true, false, false, true));    // not fitted: an active unit jams nothing
	KT1_CHECK(JamSwitchedOn(true, true, true, true, true));       // fitted: on
	KT1_CHECK(JamSwitchedOn(true, false, true, true, true));      // not off the unit's activation
	KT1_CHECK(!JamSwitchedOn(true, true, true, true, false));     // switched off by the player
	KT1_CHECK(!JamSwitchedOn(true, true, false, false, false));   // removed
	KT1_CHECK(JamSwitchedOn(false, true, false, false, false));   // a jammer of its own, no switch
	KT1_CHECK(!JamSwitchedOn(false, false, true, true, true));
	KT1_CHECK(!JamSwitchedOn(false, true, true, true, false));
}
