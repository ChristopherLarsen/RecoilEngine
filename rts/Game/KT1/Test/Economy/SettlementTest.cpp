/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy core cases (S17): the settle, the rotating remainder, upkeep, the power window and the overflow.
// Amounts are chosen to be exact in float where a case compares for equality.

#include <cmath>
#include <vector>

#include "Game/KT1/Core/Economy/Settlement.h"
#include "Game/KT1/Core/Economy/Upkeep.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using namespace KT1::Core::Economy;

bool Near(float a, float b, float slack = 0.001f) { return std::fabs(a - b) <= slack; }

struct Rules: OverflowRules {
	explicit Rules(const Settlement& s): opening(s), pass(static_cast<size_t>(s.Teams())), side(pass.size()), cut(pass.size()) {}
	const Settlement& opening;
	std::vector<int> pass;
	std::vector<int> side;
	std::vector<Amounts> cut;   // stored amount a capacity loss cut off (DS-000264)
	Amounts Lost(int32_t team) const override { return cut[static_cast<size_t>(team)]; }
	Amounts Storage(int32_t team) const override { return opening.ArmyOf(team).max; }
	bool Passes(int32_t team) const override { return pass[static_cast<size_t>(team)] != 0; }
	bool Takes(int32_t from, int32_t to) const override { return side[static_cast<size_t>(from)] == side[static_cast<size_t>(to)]; }
};

// every request drawn in order, then the standing units: the shares, requests first
std::vector<float> DrawAll(Settlement& s, size_t requests, const Rules& rules) {
	std::vector<float> shares;
	for (size_t i = 0; i < requests; ++i) shares.push_back(s.Draw(i));
	s.DrawStanding();
	for (size_t i = 0; i < s.StandingUnits().size(); ++i) shares.push_back(s.ShareOfStanding(i));
	s.Overflow(rules);
	return shares;
}

} // namespace

KT1_CASE("ECOS-SHARE", "a shortage gives every consumer of the resource the same share, and a mixed consumer its smaller one") {
	Settlement s;
	s.Init(1, 4, 0);
	s.Begin();
	s.SetStore(0, {8, 100}, {1000, 1000});
	s.AddIncome(0, MASS, 2);
	std::vector<Request> list = {{0, {10, 0}}, {0, {10, 5}}, {0, {0, 20}}};
	s.AddRequests(list);
	s.Share();
	const std::vector<float> shares = DrawAll(s, list.size(), Rules(s));
	KT1_CHECK_EQ(s.ArmyOf(0).share[MASS], 0.5f);
	KT1_CHECK_EQ(s.ArmyOf(0).share[ENERGY], 1.0f);
	KT1_CHECK_EQ(shares[0], 0.5f);
	KT1_CHECK_EQ(shares[1], 0.5f);
	KT1_CHECK_EQ(shares[2], 1.0f);
	KT1_CHECK_EQ(s.Store(0).m, 0.0f);
	KT1_CHECK_EQ(s.Store(0).e, 100.0f - 2.5f - 20.0f);
}

KT1_CASE("ECOS-IDLE", "an army with nothing produced, gained or asked is not active") {
	Settlement s;
	s.Init(2, 1, 0);
	s.Begin();
	s.SetStore(0, {5, 5}, {10, 10});
	s.SetStore(1, {5, 5}, {10, 10});
	s.AddIncome(0, ENERGY, 1);
	std::vector<Request> list;
	s.AddRequests(list);
	s.Share();
	DrawAll(s, 0, Rules(s));
	KT1_CHECK(s.ArmyOf(0).active);
	KT1_CHECK(!s.ArmyOf(1).active);
	KT1_CHECK_EQ(s.Store(0).e, 6.0f);
}

KT1_CASE("ECOS-ROTATE", "the units left over go one each in unit id order, from a start that moves on every settle") {
	Settlement s;
	s.Init(1, 3, 0);
	std::vector<int> topped;
	for (int step = 0; step < 4; ++step) {
		s.Begin();
		s.SetStore(0, {2.0005f, 0}, {100, 100});   // 2000 units over three requests of 1: 666 each and 2 left over
		std::vector<Request> list = {{0, {1, 0}, 30}, {0, {1, 0}, 10}, {0, {1, 0}, 20}};
		s.AddRequests(list);
		s.Share();
		const std::vector<float> shares = DrawAll(s, list.size(), Rules(s));
		int mask = 0;
		for (size_t i = 0; i < shares.size(); ++i) {
			KT1_CHECK(Near(shares[i], 2.0f / 3.0f, 0.0015f));
			if (shares[i] > 0.6665f) mask |= 1 << (list[i].unit / 10);   // bit 1..3: the unit that got one more
		}
		topped.push_back(mask);
		KT1_CHECK(s.ArmyOf(0).drawn.m <= 2.0005f);
	}
	// two of units 10, 20, 30 each settle, starting one further on
	KT1_CHECK_EQ(topped[0], (1 << 1) | (1 << 2));
	KT1_CHECK_EQ(topped[1], (1 << 2) | (1 << 3));
	KT1_CHECK_EQ(topped[2], (1 << 3) | (1 << 1));
	KT1_CHECK_EQ(topped[3], topped[0]);
}

KT1_CASE("ECOS-ROTATE-MIXED", "a rotating remainder must fit both budgets, including when their shares tie") {
	for (const bool swap : {false, true}) {
		const auto costs = [swap](float a, float b) { return swap ? Amounts{b, a} : Amounts{a, b}; };
		for (const float supply : {0.0f, 1.0f}) {
			for (const float other : {51.0f, 52.0f, 100.0f}) {
				Settlement s;
				s.Init(1, 2, 0, 1.0f);
				for (int tick = 0; tick < 2; ++tick) {
					s.Begin();
					s.SetStore(0, costs(supply, other), {200, 200});
					std::vector<Request> list = {{0, costs(1, 100), 10}, {0, costs(1, 2), 20}};
					s.AddRequests(list);
					s.Share();
					const auto grants = DrawAll(s, list.size(), Rules(s));
					const Army& a = s.ArmyOf(0);
					KT1_CHECK(a.drawn.m <= a.available.m);
					KT1_CHECK(a.drawn.e <= a.available.e);
					if (supply == 0) KT1_CHECK(grants[0] == 0 && grants[1] == 0);
					else if (other == 100) KT1_CHECK_EQ(grants[tick], 1.0f);
					else KT1_CHECK(grants[0] + grants[1] > 0);
				}
			}
		}
	}
}

KT1_CASE("ECOS-POOL-ROUNDING", "rounding a mixed build cannot spend the budget reserved for a fully supplied single-resource user") {
	for (const bool swap : {false, true}) {
		const auto costs = [swap](float a, float b) { return swap ? Amounts{b, a} : Amounts{a, b}; };
		for (const bool standing : {false, true}) {
			Settlement s;
			s.Init(1, 3, 1, 1.0f);
			for (int tick = 0; tick < 2; ++tick) {
				s.Begin();
				s.SetStore(0, costs(1, 52), {200, 200});
				std::vector<Request> list = {{0, costs(1, 100), 10}, {0, costs(1, 2), 20}};
				if (standing) s.AddStanding(30, 0, costs(0, 1));
				else list.push_back({0, costs(0, 1), 30});
				s.AddRequests(list);
				s.Share();
				const auto grants = DrawAll(s, list.size(), Rules(s));
				const Army& a = s.ArmyOf(0);
				KT1_CHECK(a.drawn.m <= a.available.m && a.drawn.e <= a.available.e);
				KT1_CHECK_EQ(grants[2], 1.0f);
				KT1_CHECK(Near(grants[tick], tick == 0 ? 0.51f : 1.0f));
				KT1_CHECK_EQ(grants[1 - tick], 0.0f);
			}
		}
	}
}

KT1_CASE("ECOS-ROTATE-TINY", "small mixed builds all advance when only one mass unit can rotate per settle") {
	Settlement s;
	s.Init(1, 3, 0, 1.0f);
	std::vector<Request> list = {{0, {1, 2}, 10}, {0, {1, 0.5f}, 20}, {0, {1, 0.5f}, 30}};
	for (int tick = 0; tick < 12; ++tick) {
		s.Begin();
		s.SetStore(0, {1, 1.5f}, {10, 10});
		s.AddRequests(list);
		s.Share();
		const auto grants = DrawAll(s, list.size(), Rules(s));
		KT1_CHECK(grants[tick % list.size()] > 0);
		KT1_CHECK(s.ArmyOf(0).drawn.m <= 1.0f);
		KT1_CHECK(s.ArmyOf(0).drawn.e <= 1.5f);
	}
}

KT1_CASE("ECOS-ROTATE-SLIVER", "an ask of one resource for less than a unit gets its exact share, so a charge's tick is not rounded up to paid") {
	Settlement s;
	s.Init(1, 2, 0);
	for (int step = 0; step < 4; ++step) {
		s.Begin();
		s.SetStore(0, {0, 0.75f}, {100, 100});
		std::vector<Request> list = {{0, {0, 0.0004f}, 10}, {0, {0, 1}, 20}};
		s.AddRequests(list);
		s.Share();
		const std::vector<float> shares = DrawAll(s, list.size(), Rules(s));
		KT1_CHECK(Near(shares[0], 0.75f, 0.0015f));   // PARITY:faf-re CEconomy.cpp:458-459
		KT1_CHECK(Near(shares[1], 0.75f, 0.0015f));
		KT1_CHECK(s.ArmyOf(0).drawn.e <= 0.75f + 1e-5f);
	}
}

KT1_CASE("ECOS-ROTATE-LONE", "a lone ask between one unit and two at half supply gets its exact share, so a charge's tick goes on to its end") {
	// PARITY:faf-re CEconomy.cpp:438-459, CEconomyEvent.cpp:708-744: every settle grants the share of the tick's rest
	for (const float share : {0.75f, 0.5f, 0.3f}) {
		Settlement s;
		s.Init(1, 2, 0);
		const float crowd = 900;
		float rest = 10;
		for (int settle = 1; settle <= 60 && rest > 1e-6f; ++settle) {
			s.Begin();
			s.SetStore(0, {0, crowd * share}, {1000, 1000});
			std::vector<Request> list = {{0, {0, crowd}}, {0, {0, rest}, 20}};
			s.AddRequests(list);
			s.Share();
			const std::vector<float> shares = DrawAll(s, list.size(), Rules(s));
			KT1_CHECK(shares[1] > 0);
			rest -= rest * shares[1];
		}
		KT1_CHECK(rest <= 1e-6f);
	}
}

KT1_CASE("ECOS-REFUND", "a failed grant is not charged") {
	Settlement s;
	s.Init(1, 2, 0);
	s.Begin();
	s.SetStore(0, {100, 100}, {100, 100});
	std::vector<Request> list = {{0, {10, 4}}, {0, {1, 1}}};
	s.AddRequests(list);
	s.Share();
	KT1_CHECK_EQ(s.Draw(0), 1.0f);
	s.Refund(0);
	s.Draw(1);
	s.DrawStanding();
	s.Overflow(Rules(s));
	KT1_CHECK_EQ(s.Store(0).m, 99.0f);
	KT1_CHECK_EQ(s.Store(0).e, 99.0f);
}

KT1_CASE("ECOS-STANDING", "upkeep is drawn in one sum at full supply and unit by unit in a shortage") {
	Settlement s;
	s.Init(1, 1, 2);
	for (const float stored : {100.0f, 3.0f}) {
		s.Begin();
		s.SetStore(0, {0, stored}, {100, 100});
		s.AddStanding(5, 0, {0, 4});
		s.AddStanding(9, 0, {0, 2});
		std::vector<Request> list;
		s.AddRequests(list);
		s.Share();
		const std::vector<float> shares = DrawAll(s, 0, Rules(s));
		if (stored > 6) {
			KT1_CHECK(s.ArmyOf(0).standingFull);
			KT1_CHECK_EQ(s.Store(0).e, 94.0f);
			KT1_CHECK_EQ(shares[1], 1.0f);
		} else {
			KT1_CHECK(!s.ArmyOf(0).standingFull);
			KT1_CHECK(Near(shares[0], 0.5f, 0.0015f));   // whole units (R9): a share may be one unit off
			KT1_CHECK(Near(shares[1], 0.5f, 0.0015f));
			KT1_CHECK(Near(s.Store(0).e, 0.0f));
		}
	}
}

KT1_CASE("ECOS-OVERFLOW", "a surplus goes to allies with room in equal parts up to their room; the rest is lost") {
	Settlement s;
	s.Init(4, 1, 0);
	s.Begin();
	s.SetStore(0, {100, 0}, {100, 10});
	s.SetStore(1, {99, 0}, {100, 10});
	s.SetStore(2, {0, 0}, {100, 10});
	s.SetStore(3, {0, 0}, {100, 10});   // another side
	s.AddIncome(0, MASS, 20);
	for (int team = 1; team < 4; ++team) s.AddIncome(team, ENERGY, 0);
	std::vector<Request> list;
	s.AddRequests(list);
	s.Share();
	Rules rules(s);
	rules.pass[0] = 1;
	rules.side[3] = 1;
	DrawAll(s, 0, rules);
	KT1_CHECK_EQ(s.ArmyOf(0).given.m, 20.0f);
	KT1_CHECK_EQ(s.ArmyOf(1).received.m, 1.0f);
	KT1_CHECK_EQ(s.ArmyOf(2).received.m, 19.0f);
	KT1_CHECK_EQ(s.ArmyOf(3).received.m, 0.0f);
	KT1_CHECK_EQ(s.Store(0).m, 100.0f);
	KT1_CHECK_EQ(s.Store(1).m, 100.0f);
	KT1_CHECK_EQ(s.Store(2).m, 19.0f);
	KT1_CHECK_EQ(s.Store(3).m, 0.0f);
}

// PARITY:faf-re src/moho/sim/CEconomy.cpp:483-530
KT1_CASE("ECOS-OVERFLOW-ORDER", "one ordered pass: ally i of n is offered 1/(n-i) of what is left; the last one's shortfall is lost") {
	Settlement s;
	s.Init(3, 1, 0);
	s.Begin();
	s.SetStore(0, {100, 0}, {100, 10});
	s.SetStore(1, {0, 0}, {100, 10});    // plenty of room, first in order
	s.SetStore(2, {99, 10}, {100, 10});  // room for one mass, last
	s.AddIncome(0, MASS, 20);
	for (int team = 1; team < 3; ++team) s.AddIncome(team, ENERGY, 0);
	std::vector<Request> list;
	s.AddRequests(list);
	s.Share();
	Rules rules(s);
	rules.pass[0] = 1;
	DrawAll(s, 0, rules);
	KT1_CHECK_EQ(s.ArmyOf(1).received.m, 10.0f);   // half of 20
	KT1_CHECK_EQ(s.ArmyOf(2).received.m, 1.0f);    // all of the 10 left offered, one fits
	KT1_CHECK_EQ(s.ArmyOf(0).given.m, 11.0f);      // 9 lost: no second round back to army 1
	KT1_CHECK_EQ(s.Store(0).m, 100.0f);
	KT1_CHECK_EQ(s.Store(1).m, 10.0f);
}

KT1_CASE("ECOS-OVERFLOW-EITHER", "an ally with room in either resource is a recipient; full in both it is not") {
	Settlement s;
	s.Init(4, 1, 0);
	s.Begin();
	s.SetStore(0, {100, 0}, {100, 10});
	s.SetStore(1, {100, 10}, {100, 10});  // full in both: skipped
	s.SetStore(2, {100, 0}, {100, 10});   // mass full, energy room: takes a turn, gets no mass
	s.SetStore(3, {90, 10}, {100, 10});   // room for ten mass
	s.AddIncome(0, MASS, 20);
	for (int team = 1; team < 4; ++team) s.AddIncome(team, ENERGY, 0);
	std::vector<Request> list;
	s.AddRequests(list);
	s.Share();
	Rules rules(s);
	rules.pass[0] = 1;
	DrawAll(s, 0, rules);
	KT1_CHECK_EQ(s.ArmyOf(1).received.m, 0.0f);
	KT1_CHECK_EQ(s.ArmyOf(2).received.m, 0.0f);    // offered half, no room: all 20 rolls on
	KT1_CHECK_EQ(s.ArmyOf(3).received.m, 10.0f);   // offered 20, room for 10
	KT1_CHECK_EQ(s.ArmyOf(0).given.m, 10.0f);
	KT1_CHECK_EQ(s.Store(3).m, 100.0f);
}

KT1_CASE("ECOS-ARMY-TOTALS", "count upkeep and requested work before rationing, record excess after refunds and sharing, keep peak capacity while idle") {
	Settlement s;
	s.Init(2, 1, 1);
	ArmyTotals totals;
	s.Begin();
	s.SetStore(0, {100, 2}, {100, 10});
	s.SetStore(1, {97, 0}, {100, 10});
	s.AddIncome(0, MASS, 12);
	s.AddStanding(10, 0, {4, 0});
	std::vector<Request> list = {{0, {6, 4}}};
	s.AddRequests(list);
	s.Share();
	KT1_CHECK_EQ(s.Draw(0), 0.5f);
	s.Refund(0);
	Rules rules(s);
	rules.pass[0] = 1;
	DrawAll(s, 0, rules);
	const Army& a = s.ArmyOf(0);
	totals.Include(a);
	KT1_CHECK_EQ(a.drawn.m, 4.0f);
	KT1_CHECK_EQ(a.given.m, 3.0f);
	KT1_CHECK_EQ(a.Excess().m, 5.0f);
	KT1_CHECK_EQ(a.Excess().e, 0.0f);
	KT1_CHECK_EQ(s.Store(0).m, 100.0f);
	KT1_CHECK_EQ(s.Store(0).e, 2.0f);
	s.Begin();
	s.SetStore(0, {40, 2}, {40, 20});
	s.Share();
	DrawAll(s, 0, rules);
	totals.Include(s.ArmyOf(0));
	KT1_CHECK(totals.requested.m == 10 && totals.requested.e == 4);
	KT1_CHECK(totals.peakStorage.m == 100 && totals.peakStorage.e == 20);
}

KT1_CASE("ECOS-OVERFLOW-IDLE", "an idle ally keeps its balances and accepts only the surplus that fits") {
	Settlement s;
	s.Init(3, 0, 0);
	Rules rules(s);
	rules.side[2] = 1;
	for (const bool sharing : {false, true}) {
		s.Begin();
		s.SetStore(0, {7, 8}, {10, 10});
		s.SetStore(1, {10, 10}, {10, 10});
		s.SetStore(2, {}, {10, 10});
		s.AddIncome(1, ENERGY, 5);
		s.Share();
		rules.pass[1] = sharing;
		DrawAll(s, 0, rules);
		KT1_CHECK_EQ(s.ArmyOf(0).active, sharing);
		KT1_CHECK_EQ(s.Store(0).m, 7.0f);
		KT1_CHECK_EQ(s.Store(0).e, sharing ? 10.0f : 8.0f);
		KT1_CHECK_EQ(s.ArmyOf(1).given.e, sharing ? 2.0f : 0.0f);
		KT1_CHECK_EQ(s.ArmyOf(0).received.e, s.ArmyOf(1).given.e);
		KT1_CHECK_EQ(s.ArmyOf(1).Excess().e, sharing ? 3.0f : 5.0f);
		KT1_CHECK_EQ(s.Store(1).e, 10.0f);
		KT1_CHECK(!s.ArmyOf(2).active);
	}
}

KT1_CASE("ECOS-UPKEEP-TOGGLES", "ability switches control upkeep even when engine activation stays on") {
	namespace TC = KT1::Core::Toggles;
	using TC::Cap;
	const auto active = [](uint32_t caps, uint32_t bits, bool activated) {
		return UpkeepActive(7, activated,
			[caps](UnitId, Cap cap) { return TC::Test(caps, cap); },
			[bits](UnitId, Cap cap) { return TC::Working(bits, cap); });
	};
	for (const Cap cap : {Cap::Shield, Cap::Intel, Cap::Jamming, Cap::Stealth, Cap::Cloak, Cap::Production}) {
		const uint32_t on = TC::Set(0, cap, !TC::Inverted(cap));
		KT1_CHECK(active(TC::Value(cap), on, true));
		KT1_CHECK(!active(TC::Value(cap), TC::Flip(on, cap), true));
	}
	const uint32_t pair = TC::Value(Cap::Stealth) | TC::Value(Cap::Jamming);
	KT1_CHECK(active(pair, TC::Value(Cap::Stealth), true));
	KT1_CHECK(!active(pair, pair, true));
	KT1_CHECK(active(0, 0, true));
	KT1_CHECK(!active(0, 0, false));
}

KT1_CASE("ECOS-UPKEEP-TAKEN", "V19: with stealth's switch taken, the cloak switch alone decides the upkeep") {
	namespace TC = KT1::Core::Toggles;
	using TC::Cap;
	const uint32_t offered = TC::Offered(TC::MaskFromKinds("stealth, cloak"), false, TC::Value(Cap::Stealth));
	const auto active = [offered](uint32_t bits) {
		return UpkeepActive(7, true,
			[offered](UnitId, Cap cap) { return TC::Test(offered, cap); },
			[bits](UnitId, Cap cap) { return TC::Working(bits, cap); });
	};
	const uint32_t on = TC::Set(0, Cap::Cloak, !TC::Inverted(Cap::Cloak));
	KT1_CHECK(active(on));
	KT1_CHECK(!active(TC::Flip(on, Cap::Cloak)));             // stealth still on, and free
}

KT1_CASE("ECOS-UPKEEP", "a stalled unit waits its restart delay once supply returns; a field does not") {
	Upkeep unit, field;
	unit.perSecond = field.perSecond = {0, 20};
	Amounts per;
	KT1_CHECK(BeginUpkeep(unit, true, 0, false, 0.5f, 10, per));
	KT1_CHECK_EQ(per.e, 1.0f);
	EndUpkeep(unit, 0, 0, false, 30);
	EndUpkeep(field, 0, 0, true, 30);
	KT1_CHECK(!unit.on && !field.on);
	EndUpkeep(unit, 1, 3, false, 30);
	EndUpkeep(field, 1, 3, true, 30);
	KT1_CHECK(!unit.on);
	KT1_CHECK(field.on);
	KT1_CHECK(!BeginUpkeep(unit, true, 32, false, 1, 10, per));
	KT1_CHECK(BeginUpkeep(unit, true, 33, false, 1, 10, per));
	EndUpkeep(unit, 1, 33, false, 30);
	KT1_CHECK(unit.on);
	KT1_CHECK(!BeginUpkeep(unit, false, 36, false, 1, 10, per));
	KT1_CHECK(!unit.pay);
	KT1_CHECK(!BeginUpkeep(unit, true, 39, true, 1, 10, per));   // a free army: on, full share, no consumer
	KT1_CHECK(unit.on && unit.share == 1);
}

KT1_CASE("ECOS-POWER", "the power fraction is the window's mean; fields also wait after a share of zero") {
	PowerWindow p;
	for (int i = 0; i < 2; ++i) p.Settle(0, i, 4, 5);
	KT1_CHECK_EQ(p.Fraction(), 0.5f);
	KT1_CHECK_EQ(p.RawFraction(), 0.5f);
	KT1_CHECK(Near(p.Scale(), 0.71f));
	p.Settle(1, 2, 4, 5);   // returns at step 2: fields are fed from step 7 on
	KT1_CHECK_EQ(p.Fraction(), 0.25f);
	KT1_CHECK_EQ(p.RawFraction(), 0.5f);
	for (int i = 3; i < 7; ++i) p.Settle(1, i, 4, 5);
	KT1_CHECK_EQ(p.Fraction(), 0.0f);
	KT1_CHECK_EQ(p.RawFraction(), 1.0f);
	p.Settle(1, 7, 4, 5);
	KT1_CHECK_EQ(p.Fraction(), 0.25f);
}

KT1_CASE("ECOS-FIELD", "a field range is written when it moves a step, or reaches nothing or full") {
	float range = -1;
	KT1_CHECK(FieldRange(100, 0.25f, false, 0, 1, range));
	KT1_CHECK_EQ(range, 50.0f);
	KT1_CHECK(!FieldRange(100, 0.2501f, true, 50, 1, range));
	KT1_CHECK(FieldRange(100, 1, true, 99.5f, 1, range));
	KT1_CHECK_EQ(range, 100.0f);
	KT1_CHECK(FieldRange(100, 0, true, 0.5f, 1, range));
	KT1_CHECK(!FieldRange(100, 0, true, 0, 1, range));
}

KT1_CASE("ECOS-BOOKED", "booked output is the base times adjacency plus the extra, and nothing while off") {
	const Amounts on = Booked({2, 10}, {0, 1}, {1.5f, 2}, {1, -1}, false);
	KT1_CHECK_EQ(on.m, 4.0f);
	KT1_CHECK_EQ(on.e, 21.0f);
	KT1_CHECK_EQ(Booked({2, 10}, {}, {1, 1}, {}, true).e, 0.0f);
}

KT1_CASE("ECO-POOL", "what a slowed consumer of both resources leaves goes to those that ask for one alone") {
	KT1::Core::Economy::Settlement s;
	s.Init(1, 2, 0);
	s.Begin();
	s.AddIncome(0, KT1::Core::Economy::MASS, 2);
	s.AddIncome(0, KT1::Core::Economy::ENERGY, 10);
	std::vector<KT1::Core::Economy::Request> list(2);
	list[0].team = list[1].team = 0;
	list[0].amount = {10, 10};
	list[1].amount = {0, 10};
	s.AddRequests(list);
	s.Share();
	KT1_CHECK_EQ(s.Draw(0), 0.2f);
	KT1_CHECK_EQ(s.Draw(1), 0.8f);
}

// PARITY:faf-re src/moho/sim/CEconomy.cpp:483-538: a fall in max storage leaves mStored alone; the amount above the new cap is
// excess offered to allies with room before the own clamp.
KT1_CASE("DS-000264", "a capacity loss offers the cut amount to allies with room; with the switch off or no room it is lost") {
	struct Case { float cutAmount, income, allyStored; bool pass; float allyGets, own; };
	const Case cases[] = {
		{500, 0, 0, true, 500, 650},     // the finding's setup: full 1150, store lost, ally empty
		{500, 100, 0, true, 600, 650},   // plus this settle's income
		{500, 0, 450, true, 200, 650},   // the ally has 200 room: 300 lost
		{500, 0, 0, false, 0, 650},      // overflow off: lost
		{250, 0, 0, true, 250, 650},     // stored 900 before the loss
		{0, 0, 0, true, 0, 650},         // no loss, nothing to share
	};
	for (const Case& c : cases) {
		Settlement s;
		s.Init(2, 1, 0);
		s.Begin();
		s.SetStore(0, {650, 0}, {650, 10});   // the engine already cut the store to the new cap
		s.SetStore(1, {c.allyStored, 0}, {650, 10});
		if (c.income > 0) s.AddIncome(0, MASS, c.income);
		std::vector<Request> list;
		s.AddRequests(list);
		s.Share();
		Rules rules(s);
		rules.pass[0] = c.pass ? 1 : 0;
		rules.cut[0] = {c.cutAmount, 0};
		DrawAll(s, 0, rules);
		KT1_CHECK(Near(s.ArmyOf(1).received.m, c.allyGets));
		KT1_CHECK(Near(s.Store(1).m, c.allyStored + c.allyGets));
		KT1_CHECK(Near(s.Store(0).m, c.own));
	}
	// not allied: the cut amount is lost
	Settlement s;
	s.Init(2, 1, 0);
	s.Begin();
	s.SetStore(0, {650, 0}, {650, 10});
	s.SetStore(1, {0, 0}, {650, 10});
	std::vector<Request> list;
	s.AddRequests(list);
	s.Share();
	Rules rules(s);
	rules.pass[0] = 1;
	rules.side[1] = 1;
	rules.cut[0] = {500, 0};
	DrawAll(s, 0, rules);
	KT1_CHECK(Near(s.ArmyOf(1).received.m, 0.0f));
	KT1_CHECK(Near(s.Store(0).m, 650.0f));
}

KT1_CASE("ECOS-DRY-ROTATE", "exact upkeep still advances the turn for the next fractional split") {
	Settlement s;
	s.Init(1, 0, 2);
	for (int tick = 0; tick < 3; ++tick) {
		s.Begin();
		s.SetStore(0, {0, tick == 0 ? 2.0f : 2.0015f}, {100, 100});
		for (int id = 0; id < 2; ++id) s.AddStanding(id, 0, {0, 10});
		s.Share();
		const auto grants = DrawAll(s, 0, Rules(s));
		if (tick == 0) {
			KT1_CHECK(s.ArmyOf(0).drawn.e == 2 && s.Store(0).e == 0);
			KT1_CHECK(grants[0] == 0.1f && grants[1] == 0.1f);
		} else {
			KT1_CHECK(grants[tick % 2] > grants[1 - tick % 2]);
			KT1_CHECK(s.Store(0).e > 0 && s.ArmyOf(0).drawn.e < 2.0015f);
		}
	}
}

KT1_CASE("ECOS-DRY-BOUNDS", "keep real fractions, mixed-job leftovers, refunds and custom accounting units") {
	Settlement s;
	s.Init(1, 1, 1);
	for (float energy : {std::nextafter(2.0f, 0.0f), 2.0005f}) {
		s.Begin();
		s.SetStore(0, {0, energy}, {100, 100});
		s.AddStanding(3, 0, {0, 10});
		s.Share();
		DrawAll(s, 0, Rules(s));
		KT1_CHECK(s.Store(0).e > 0 && s.ArmyOf(0).drawn.e < energy);
	}
	// A rotating extra unit fits only one turn after rounding. Keep both original splits.
	for (int turn = 0; turn < 2; ++turn) {
		s.Begin();
		s.SetStore(0, {0, 2}, {100, 100});
		s.AddStanding(1, 0, {0, 0.1f});
		s.AddStanding(2, 0, {0, 2.3f});
		s.Share();
		const auto grants = DrawAll(s, 0, Rules(s));
		KT1_CHECK(grants[0] == 83 * 0.001f / 0.1f && grants[1] == 1916 * 0.001f / 2.3f);
		KT1_CHECK(s.Store(0).e > 0 && s.ArmyOf(0).drawn.e < 2);
	}
	s.Begin();
	s.SetStore(0, {0, 2}, {100, 100});
	s.AddStanding(3, 0, {1, 10});
	s.Share();
	DrawAll(s, 0, Rules(s));
	KT1_CHECK_EQ(s.Store(0).e, 2.0f);
	s.Begin();
	s.SetStore(0, {0, 2}, {100, 100});
	std::vector<Request> list = {{0, {0, 10}, 3}};
	s.AddRequests(list);
	s.Share();
	s.Draw(0);
	s.Refund(0);
	s.Overflow(Rules(s));
	KT1_CHECK_EQ(s.Store(0).e, 2.0f);
	s.Init(1, 0, 1, 1.0f);
	s.Begin();
	s.SetStore(0, {0, 2.5f}, {100, 100});
	s.AddStanding(3, 0, {0, 10});
	s.Share();
	DrawAll(s, 0, Rules(s));
	KT1_CHECK_EQ(s.Store(0).e, 0.5f);
}
