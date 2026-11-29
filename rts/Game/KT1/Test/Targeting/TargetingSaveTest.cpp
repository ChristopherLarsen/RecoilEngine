/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Targeting core cases (LUA-FREE H06 pattern): a busy targeting state, saved and loaded into a fresh state, writes the
// same bytes and keeps every unit in its slot; a state not fresh, another unit limit, a pending pre-game list, a bad
// refusal code, shots out of order and a cut chunk are refused.

#include <cstring>
#include <string>
#include <utility>

#include "Game/KT1/Core/Targeting/TargetSave.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using namespace KT1::Core::Targeting;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

constexpr int32_t UNITS = 64;

void Add(TargetState& s, int32_t id) {
	const auto slot = s.units.AddUnit(id);
	s.guns[slot].target.fill(NONE);
	s.guns[slot].scanDue.fill(NONE);
	s.focus[slot] = NONE;
}

// units 9, 3, 40 (slot order differs from id order), then 3 removed (12, the last slot, moves into its slot); a gunner; two shots
void Busy(TargetState& s) {
	s.Init(UNITS);
	Add(s, 9); Add(s, 3); Add(s, 40); Add(s, 12);
	s.units.RemoveUnit(3);
	const auto a = s.units.index.SlotOf(9);
	s.guns[a].target[0] = 40;
	s.guns[a].scanDue[0] = 33;
	s.guns[a].scanDue[2] = 31;
	s.focus[a] = 12;
	s.inFlight[a] = 1.0f / 3.0f;   // all its bits
	s.answer[a] = AllowAnswer{false, Refusal::TargetBelowWater, 27};
	const auto b = s.units.index.SlotOf(40);
	s.gunner[b] = CommandGunner{true, 9, 45};
	s.gunners.Insert(40);
	s.shots.push_back(FlightShot{101, 9, 250.5f});
	s.shots.push_back(FlightShot{117, 12, 80.0f});
}

std::string Saved(const TargetState& s, const RuleSave& r) {
	Writer w;
	SaveTargeting(s, r, w);
	return w.Bytes();
}

bool SameBits(float a, float b) { return std::memcmp(&a, &b, sizeof a) == 0; }

} // namespace

KT1_CASE("TGT-SAVE-ROUNDTRIP", "a loaded Targeting state writes the same bytes and keeps slots, guns, answers, gunners and shots") {
	TargetState a;
	Busy(a);
	RuleSave ra{true, true, false};
	const std::string bytes = Saved(a, ra);

	TargetState b;
	b.Init(UNITS);
	RuleSave rb;
	Reader r(bytes);
	KT1_CHECK(LoadTargeting(b, rb, r));
	KT1_CHECK(rb.atPlace && rb.luaStepsGuns && !rb.preGamePending);
	KT1_CHECK_EQ(b.units.index.Size(), a.units.index.Size());
	for (int32_t i = 0; i < a.units.index.Size(); ++i) KT1_CHECK_EQ(b.units.index.IdOf(i), a.units.index.IdOf(i));
	const auto s = b.units.index.SlotOf(9);
	KT1_CHECK_EQ(b.guns[s].target[0], 40);
	KT1_CHECK_EQ(b.guns[s].scanDue[2], 31);
	KT1_CHECK_EQ(b.guns[s].scanDue[1], NONE);
	KT1_CHECK_EQ(b.focus[s], 12);
	KT1_CHECK(SameBits(b.inFlight[s], 1.0f / 3.0f));
	KT1_CHECK(!b.answer[s].allow && b.answer[s].reason == Refusal::TargetBelowWater && b.answer[s].step == 27);
	KT1_CHECK(b.gunner[b.units.index.SlotOf(40)].present);
	KT1_CHECK_EQ(b.gunners.Size(), 1);
	KT1_CHECK_EQ(b.shots.size(), static_cast<size_t>(2));
	KT1_CHECK(Saved(b, rb) == bytes);
	// the loaded index goes on as the saved one: a removal moves the same slot
	b.units.RemoveUnit(9);
	a.units.RemoveUnit(9);
	KT1_CHECK(Saved(b, rb) == Saved(a, ra));
}

KT1_CASE("TGT-SAVE-REFUSALS", "Targeting refuses a used state, another unit limit, pending pre-game calls, bad codes, bad order, cut data") {
	TargetState a;
	Busy(a);
	const std::string bytes = Saved(a, RuleSave{});
	{   // not fresh
		RuleSave rb;
		Reader r(bytes);
		KT1_CHECK(!LoadTargeting(a, rb, r));
	}
	{   // another unit limit
		TargetState b; b.Init(UNITS * 2); RuleSave rb; Reader r(bytes);
		KT1_CHECK(!LoadTargeting(b, rb, r));
	}
	{   // pre-game calls still pending (check mode before step 0)
		const std::string pre = Saved(a, RuleSave{false, false, true});
		TargetState b; b.Init(UNITS); RuleSave rb; Reader r(pre);
		KT1_CHECK(!LoadTargeting(b, rb, r));
	}
	{   // a refusal code past the last
		TargetState c; Busy(c);
		c.answer[c.units.index.SlotOf(9)].reason = static_cast<Refusal>(200);
		const std::string bad = Saved(c, RuleSave{});
		TargetState b; b.Init(UNITS); RuleSave rb; Reader r(bad);
		KT1_CHECK(!LoadTargeting(b, rb, r));
	}
	{   // shots out of order
		TargetState c; Busy(c);
		std::swap(c.shots[0], c.shots[1]);
		const std::string bad = Saved(c, RuleSave{});
		TargetState b; b.Init(UNITS); RuleSave rb; Reader r(bad);
		KT1_CHECK(!LoadTargeting(b, rb, r));
	}
	for (size_t cut = 0; cut < bytes.size(); cut += 7) {   // cut anywhere, and one byte too many
		const std::string part = bytes.substr(0, cut);
		TargetState b; b.Init(UNITS); RuleSave rb; Reader r(part);
		KT1_CHECK(!LoadTargeting(b, rb, r));
	}
	{
		const std::string more = bytes + std::string(1, '\0');
		TargetState b; b.Init(UNITS); RuleSave rb; Reader r(more);
		KT1_CHECK(!LoadTargeting(b, rb, r));
	}
}
