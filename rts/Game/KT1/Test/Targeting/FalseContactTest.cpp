/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Targeting/FalseContact.h, engine-free: a jammer's false contacts as targets (IN2). PARITY:faf-re, named in that file.

#include "Game/KT1/Core/IntelCoverage/CoverageState.h"
#include "Game/KT1/Core/Targeting/FalseContact.h"
#include "Game/KT1/Core/Targeting/TargetPick.h"
#include "Game/KT1/Test/KT1Test.h"

#include <array>

using namespace KT1::Core::Targeting;

namespace {

constexpr int FAKE = 10, SEEN = 11, UNSEEN = 12;

Candidate At(int id, int rank, bool seenEver, double dist) {
	Candidate c;
	c.id = id;
	c.rank = PickRank(rank, seenEver);
	c.distSq = dist * dist;
	return c;
}

int Best(std::initializer_list<Candidate> list, int current = -1) {
	Candidate best;
	for (const Candidate& c : list) if (BetterPick(c, best, current)) best = c;
	return best.id;
}

} // namespace

KT1_CASE("FALSE-PICK", "a false contact is on a gun's list until its army knows that it is false") {
	KT1::Core::IntelCoverage::Army army;
	FalseContact c;
	c.contact = army.ShowFake(FAKE, false, true, true);
	KT1_CHECK(PicksFalse(c));
	c.contact = army.ShowFake(FAKE, true, false, true);   // sight or omni came over it
	KT1_CHECK(!PicksFalse(c));
	c.contact = army.ShowFake(FAKE, false, true, true);   // and went: it stays known
	c.known = army.known.count(FAKE) != 0;
	KT1_CHECK(c.known && !PicksFalse(c));
}

KT1_CASE("FALSE-RANK", "it ranks as a contact nobody has seen: behind any seen target on the list, by distance among the unseen") {
	const Candidate fake = At(FAKE, 1, false, 10);
	KT1_CHECK_EQ(Best({fake}), FAKE);                                          // alone it is taken
	KT1_CHECK_EQ(Best({fake, At(SEEN, 5, true, 90)}), SEEN);                   // a worse class, further off, but seen
	KT1_CHECK_EQ(Best({At(SEEN, 5, true, 90), fake}), SEEN);
	KT1_CHECK_EQ(Best({fake, At(UNSEEN, 1, false, 20)}), FAKE);                // against a real contact the nearer one
	KT1_CHECK_EQ(Best({fake, At(UNSEEN, 1, false, 5)}), UNSEEN);
	KT1_CHECK_EQ(PickRank(0, false), 0);                                       // a jammer the gun has no class for gives no target
}

KT1_CASE("FALSE-AIM", "the aim is the jammer's own point moved by the offset, and goes where the jammer goes") {
	const std::array<float, 2> offset{40, -24};
	const auto a = FalsePoint(std::array<float, 3>{100, 12, 200}, offset);
	KT1_CHECK(a[0] == 140 && a[1] == 12 && a[2] == 176);
	const auto b = FalsePoint(std::array<float, 3>{108, 15, 200}, offset);     // the jammer went 8 on and 3 up
	KT1_CHECK(b[0] - a[0] == 8 && b[1] - a[1] == 3 && b[2] == a[2]);
}

KT1_CASE("FALSE-SCAN", "the jammer must be in the unit's scan: its longest weapon range, on guard or patrol the guard scan") {
	KT1_CHECK_EQ(ScanRadius(false, 300, 200), 200.0);
	KT1_CHECK_EQ(ScanRadius(true, 300, 200), 300.0);
	KT1_CHECK_EQ(ScanRadius(true, 160, 200), 160.0);   // land anti-air scans less far than it shoots
	KT1_CHECK_EQ(ScanRadius(true, 0, 200), 200.0);     // a type with no guard scan
}

KT1_CASE("FALSE-HOLD", "a gun keeps the one it has when the army comes to know it") {
	const FalseContact taken{true, false, true, true}, known{false, true, true, true};
	KT1_CHECK(HoldsFalse(taken, true) && HoldsFalse(taken, false));
	KT1_CHECK(!PicksFalse(known) && HoldsFalse(known, true) && HoldsFalse(known, false));
	const FalseContact dark{false, true, true, false};   // no sense covers its place
	KT1_CHECK(HoldsFalse(dark, true));
	KT1_CHECK(!HoldsFalse(dark, false));                 // an immobile unit lets go
	const FalseContact gone{false, true, false, true};   // the jammer is no longer found: no contact is left
	KT1_CHECK(!HoldsFalse(gone, true) && !HoldsFalse(gone, false));
	const FalseContact lost{false, false, true, false};  // out of radar before it was known: gone as any contact is
	KT1_CHECK(!HoldsFalse(lost, true));
}

KT1_CASE("FALSE-ORDER", "a player's attack order stays on the contact: known or not, on radar or not, until its jammer is lost") {
	const FalseContact taken{true, false, false, false}, known{false, true, true, true};
	KT1_CHECK(OrderHoldsFalse(taken, true) && OrderHoldsFalse(taken, false));
	KT1_CHECK(OrderHoldsFalse(known, true) && OrderHoldsFalse(known, false));
	const FalseContact dark{false, false, true, false};  // off the radar, its jammer still found: as an order on a lost contact
	KT1_CHECK(OrderHoldsFalse(dark, true) && !OrderHoldsFalse(dark, false));
	const FalseContact gone{false, true, false, true}, none{};
	KT1_CHECK(!OrderHoldsFalse(gone, true) && !OrderHoldsFalse(gone, false) && !OrderHoldsFalse(none, true));
}

KT1_CASE("FALSE-LEAD", "the contact's movement in a step is its jammer's, so a gun leads it by the jammer's speed") {
	const std::array<float, 2> offset{40, -24};
	const std::array<float, 3> speed{1.5f, 0, -0.5f};
	std::array<float, 3> jammer{100, 12, 200}, last = FalsePoint(jammer, offset);
	for (int step = 0; step < 3; ++step) {
		for (int i = 0; i < 3; ++i) jammer[i] += speed[i];
		const auto now = FalsePoint(jammer, offset);
		for (int i = 0; i < 3; ++i) KT1_CHECK_EQ(now[i] - last[i], speed[i]);
		last = now;
	}
}

KT1_CASE("FALSE-IDLE", "an idle aircraft's own attack goes to the false contact its gun holds") {
	KT1_CHECK_EQ(AutoAttackPick(true, Best({At(FAKE, 1, false, 10)}), SEEN), FAKE);
}
