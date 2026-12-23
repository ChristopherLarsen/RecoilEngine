/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 OrderRules core cases (LUA-FREE S11, S14): the row names, the unit classes, each guard test and the guard state.

#include <array>
#include <string>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/OrderRules/GuardLogic.h"
#include "Game/KT1/Core/Orders/DefFacts.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::OrderRules;
using KT1::Core::DenseIndex;
using KT1::Core::Rate;
using KT1::Core::Orders::AcceptWord;
using KT1::Core::Orders::BitOf;
using KT1::Core::Orders::CommandKind;
using KT1::Core::Orders::DefFacts;
using KT1::Core::Orders::DefFlag;
using KT1::Core::Orders::FireState;
using KT1::Core::Orders::MaskOf;
using KT1::Core::Orders::OrderView;

namespace {

DefFacts Tank() {
	DefFacts d;
	d.Set(DefFlag::CanMove, true);
	d.speed = 60;
	return d;
}

OrderView MoveTo(float x, float z, uint8_t params = 3) {
	OrderView v;
	v.kind = CommandKind::Move;
	v.numParams = params;
	v.params = {x, 0, z};
	return v;
}

} // namespace

KT1_CASE("ORDR-INSERT-CAPS", "queue insertions check the embedded order against both capability lists without reissuing it") {
	const auto offered = [](Condition cond, CommandKind inner) {
		return CheckInsertedOrder(cond, CommandKind::Insert, 4) ? inner : CommandKind::Insert;
	};
	DefFacts d = Tank();
	d.Set(DefFlag::HasAccepts, true);
	d.Set(DefFlag::HasSpecAccepts, true);
	d.accepts = BitOf(AcceptWord::Move);
	d.specAccepts = BitOf(AcceptWord::Reclaim);
	KT1_CHECK(PackAccepts(d, offered(Condition::NotAccepted, CommandKind::Move), false));
	KT1_CHECK(!PackAccepts(d, offered(Condition::NotAccepted, CommandKind::Repair), false));
	KT1_CHECK(!DefAccepts(d, offered(Condition::NotInDefAccepts, CommandKind::Repair)));
	KT1_CHECK(DefAccepts(d, offered(Condition::NotInDefAccepts, CommandKind::Reclaim)));
	KT1_CHECK(CheckInsertedOrder(Condition::AreaReclaim, CommandKind::Insert, 7));
	KT1_CHECK(offered(Condition::EnemyUnseen, CommandKind::Capture) == CommandKind::Capture);
	KT1_CHECK(offered(Condition::EnemyTarget, CommandKind::Guard) == CommandKind::Guard);
	KT1_CHECK(offered(Condition::UnreclaimableTarget, CommandKind::Reclaim) == CommandKind::Reclaim);
	KT1_CHECK(!CheckInsertedOrder(Condition::NearQueuedMove, CommandKind::Insert, 6));
	KT1_CHECK(!CheckInsertedOrder(Condition::NotAccepted, CommandKind::Insert, 2));
	KT1_CHECK(!CheckInsertedOrder(Condition::NotAccepted, CommandKind::Move, 3));
}

KT1_CASE("ORDR-NAMES", "every row name parses to its enum and an unknown one is refused") {
	Condition c = Condition::Count;
	KT1_CHECK(ParseCondition("always", c) && c == Condition::Always);
	KT1_CHECK(ParseCondition("reclaim_while_moving", c) && c == Condition::ReclaimWhileMoving);
	KT1_CHECK(ParseCondition("indirect_known_target", c) && c == Condition::IndirectKnownTarget);
	KT1_CHECK(!ParseCondition("Always", c));
	UnitClass u = UnitClass::Count;
	KT1_CHECK(ParseUnitClass("idle_lander", u) && u == UnitClass::IdleLander);
	KT1_CHECK(ParseUnitClass("ground_not_command", u) && u == UnitClass::GroundNotCommand);
	Action a = Action::Count;
	KT1_CHECK(ParseAction("refuse_and_reissue", a) && a == Action::Reissue);
	KT1_CHECK(!ParseAction("reissue", a));
	CallIn in = CallIn::Count;
	KT1_CHECK(ParseCallIn("transport_unload", in) && in == CallIn::TransportUnload);
	KT1_CHECK(!ParseCallIn("", in));
}

KT1_CASE("ORDR-COMPILE", "a row compiles with its source index; an unknown name fails and leaves the output alone") {
	OrderRuleRow row;
	row.condition = "beyond_map";
	row.unit_class = "not_air";
	row.internal_too = true;
	CompiledRow out;
	KT1_CHECK(Compile(row, 7, out));
	KT1_CHECK(out.condition == Condition::BeyondMap && out.unitClass == UnitClass::NotAir);
	KT1_CHECK(out.callIn == CallIn::Command && out.action == Action::Refuse && out.commands == 0 && out.internalToo);
	KT1_CHECK_EQ(out.source, 7);
	row.condition = "nothing";
	KT1_CHECK(!Compile(row, 8, out));
	KT1_CHECK_EQ(out.source, 7);
}

KT1_CASE("ORDR-CLASS", "unit classes are the replaced gadgets' def filters") {
	DefFacts tank = Tank();
	KT1_CHECK(InClass(tank, UnitClass::Ground) && InClass(tank, UnitClass::GroundNotCommand));
	KT1_CHECK(InClass(tank, UnitClass::NotAir) && !InClass(tank, UnitClass::IndirectGround));
	tank.Set(DefFlag::CommandUnit, true);
	KT1_CHECK(InClass(tank, UnitClass::Ground) && !InClass(tank, UnitClass::GroundNotCommand));
	tank.speed = 0;
	KT1_CHECK(!InClass(tank, UnitClass::Ground) && InClass(tank, UnitClass::Mobile));
	DefFacts plane = Tank();
	plane.Set(DefFlag::CanFly, true);
	plane.Set(DefFlag::IndirectFire, true);
	KT1_CHECK(!InClass(plane, UnitClass::Ground) && !InClass(plane, UnitClass::IndirectGround));
	plane.landShortGap = 32;
	KT1_CHECK(!InClass(plane, UnitClass::GapTransport));
	plane.cargoShortGap = 16;
	KT1_CHECK(InClass(plane, UnitClass::GapTransport));
	DefFacts factory = Tank();
	factory.Set(DefFlag::Factory, true);
	KT1_CHECK(!InClass(factory, UnitClass::MobileNonFactory));
}

KT1_CASE("ORDR-MATCH", "a row is asked for its commands and class; internal orders pass unless it says otherwise") {
	CompiledRow row;
	row.commands = MaskOf(CommandKind::Move) | MaskOf(CommandKind::Patrol);
	row.unitClass = UnitClass::NotAir;
	const DefFacts tank = Tank();
	KT1_CHECK(Matches(row, CommandKind::Move, tank, false));
	KT1_CHECK(!Matches(row, CommandKind::Attack, tank, false));
	KT1_CHECK(!Matches(row, CommandKind::Move, tank, true));
	row.internalToo = true;
	KT1_CHECK(Matches(row, CommandKind::Move, tank, true));
	row.commands = 0;
	KT1_CHECK(Matches(row, CommandKind::Other, tank, false));
}

KT1_CASE("ORDR-MAP", "a point is beyond the map only past an edge") {
	KT1_CHECK(!BeyondMap(0, 0, 100, 200));
	KT1_CHECK(!BeyondMap(100, 200, 100, 200));
	KT1_CHECK(BeyondMap(-1, 5, 100, 200) && BeyondMap(5, 201, 100, 200) && BeyondMap(101, 5, 100, 200));
}

KT1_CASE("ORDR-SIGHT", "unseen enemies, known targets and their range") {
	KT1_CHECK(!EnemyUnseen(true, false, 0));
	KT1_CHECK(EnemyUnseen(false, false, 0));
	KT1_CHECK(!EnemyUnseen(false, true, 1) && !EnemyUnseen(false, true, 2));
	KT1_CHECK(EnemyUnseen(false, true, 4) && EnemyUnseen(false, true, 8));
	// INT-007 v5 R4b: an attack on a structure seen before is accepted; never seen, a mobile or no LOS state stays refused
	KT1_CHECK(!EnemyUnseen(false, true, 4, true));
	KT1_CHECK(EnemyUnseen(false, true, 4, false) && EnemyUnseen(false, true, 0, true) && EnemyUnseen(false, true, 8, true));
	KT1_CHECK(EnemyUnseen(false, false, 4, true) && !EnemyUnseen(true, true, 0, true));
	// OR1b, pr-ord-26: in sight (1) or on radar (2) the unit stays the target, seen before or not; only a remembered one (4) is a place
	KT1_CHECK(OnlyRemembered(4) && !OnlyRemembered(2) && !OnlyRemembered(6) && !OnlyRemembered(1) && !OnlyRemembered(5));
	KT1_CHECK(!OnlyRemembered(0) && !OnlyRemembered(8));
	KT1_CHECK(KnownTargetInRange(10, 100) && !KnownTargetInRange(10, 101) && !KnownTargetInRange(0, 0));
}

KT1_CASE("ORDR-TARGETS", "what may not be reclaimed, and the engine attack-move rewrite") {
	DefFacts d = Tank();
	d.Set(DefFlag::Reclaimable, true);
	KT1_CHECK(!Unreclaimable(1, 2, d) && Unreclaimable(2, 2, d));
	d.Set(DefFlag::Reclaimable, false);
	KT1_CHECK(Unreclaimable(1, 2, d));
	KT1_CHECK(AttackMoveRewrite(d) == CommandKind::Move);
	d.Set(DefFlag::Engineer, true);      // an unarmed builder keeps the order (ORD-003 v3 R9), if it has work it can do
	KT1_CHECK(AttackMoveRewrite(d) == CommandKind::Move);
	d.Set(DefFlag::Reclaims, true);
	KT1_CHECK(AttackMoveRewrite(d) == CommandKind::Move);   // OR9a: no player's reclaim order, no work along the way
	d.Set(DefFlag::PatrolHelper, true);
	KT1_CHECK(AttackMoveRewrite(d) == CommandKind::Fight);
	d.Set(DefFlag::HasAccepts, true);    // the engineers' own set has a patrol and no attack
	d.accepts = BitOf(AcceptWord::Move);
	KT1_CHECK(!PackAccepts(d, CommandKind::Fight, false));
	d.accepts = BitOf(AcceptWord::Move) | BitOf(AcceptWord::Patrol);
	KT1_CHECK(PackAccepts(d, CommandKind::Fight, false) && !PackAccepts(d, CommandKind::Attack, false));
	d.Set(DefFlag::HasAccepts, false);
	d.Set(DefFlag::Engineer, false);
	d.reach = 100;
	KT1_CHECK(AttackMoveRewrite(d) == CommandKind::AMove);
	d.Set(DefFlag::PointerOnly, true);   // a pointer-only escort: unarmed, and a Move with no halt radius
	KT1_CHECK(!d.Armed());
	KT1_CHECK(AttackMoveRewrite(d) == CommandKind::Move);
	d.escortHalt = 10;                   // with a halt radius its attack-move stays an attack-move (11-129)
	KT1_CHECK(AttackMoveRewrite(d) == CommandKind::AMove);
	d.Set(DefFlag::HasAccepts, true);
	d.accepts = BitOf(AcceptWord::Move);
	KT1_CHECK(PackAccepts(d, CommandKind::Fight, false) && PackAccepts(d, CommandKind::AMove, false));
	KT1_CHECK(!PackAccepts(d, CommandKind::Attack, false));
	d.Set(DefFlag::PointerOnly, false);
	KT1_CHECK(!PackAccepts(d, CommandKind::Fight, false));
}

KT1_CASE("ORDR-DEFACCEPTS", "a def's accepted set refuses only the seven kinds it names") {
	DefFacts d = Tank();
	KT1_CHECK(DefAccepts(d, CommandKind::Attack));
	d.Set(DefFlag::HasSpecAccepts, true);
	d.specAccepts = BitOf(AcceptWord::Patrol);
	KT1_CHECK(DefAccepts(d, CommandKind::Patrol));
	KT1_CHECK(!DefAccepts(d, CommandKind::Attack) && !DefAccepts(d, CommandKind::FireState));
	KT1_CHECK(DefAccepts(d, CommandKind::Move) && DefAccepts(d, CommandKind::AMove) && DefAccepts(d, CommandKind::Stop));
}

KT1_CASE("ORDR-FIRE", "fire states cycle, take a floored parameter and follow an engine order") {
	KT1_CHECK(NextFireState(FireState::Free, false, 0) == FireState::Hold);     // the original's cycle: return, hold, ground
	KT1_CHECK(NextFireState(FireState::Hold, false, 0) == FireState::Ground);
	KT1_CHECK(NextFireState(FireState::Ground, false, 0) == FireState::Free);
	{   // a factory's build takes the factory's state; another build keeps its own default
		const FireState hold = FireState::Hold;
		KT1_CHECK(KT1::Core::Orders::BuiltFireState(FireState::Free, &hold) == FireState::Hold);
		KT1_CHECK(KT1::Core::Orders::BuiltFireState(FireState::Ground, nullptr) == FireState::Ground);
	}
	KT1_CHECK(NextFireState(FireState::Hold, true, 2.7f) == FireState::Ground);
	KT1_CHECK(NextFireState(FireState::Hold, true, 4) == FireState::Free);
	KT1_CHECK(NextFireState(FireState::Hold, true, -1) == FireState::Ground);
	KT1_CHECK(FireFromEngine(0, 0) == FireState::Hold && FireFromEngine(1, 0) == FireState::Free);
	KT1_CHECK(DiveWanted(true, 1, true) && !DiveWanted(true, 0, false));
	KT1_CHECK(DiveWanted(false, 0, false) && !DiveWanted(false, 0, true));
	KT1_CHECK(DiveClearsQueue(true, false) && DiveClearsQueue(false, true));   // OR3c: down and up
	KT1_CHECK(!DiveClearsQueue(true, true) && !DiveClearsQueue(false, false));   // already there; Shift makes no difference (keyactions.lua:1470-1473)
}

KT1_CASE("ORDR-SHORT", "short moves and queued moves near each other") {
	KT1_CHECK(ShortMove(3, 0, 4) && !ShortMove(4, 0, 4) && !ShortMove(0, 0, 0));
	const std::array<OrderView, 2> queue = {MoveTo(100, 100), MoveTo(200, 200, 1)};
	KT1_CHECK(NearQueuedMove(queue, 110, 100, 17));
	KT1_CHECK(!NearQueuedMove(queue, 117, 100, 17));
	KT1_CHECK(!NearQueuedMove(queue, 200, 200, 17));
}

KT1_CASE("ORDR-REST", "a goal goes to its cell's centre, short of it along the approach") {
	float x = 0, z = 0;
	RestPoint(13, 27, 5, 25, 10, 2, x, z);
	KT1_CHECK_EQ(x, 13.0f);
	KT1_CHECK_EQ(z, 25.0f);
	RestPoint(13, 27, 15, 24, 10, 2, x, z);   // nearer the centre than the rest distance: the centre itself
	KT1_CHECK_EQ(x, 15.0f);
	KT1_CHECK_EQ(z, 25.0f);
}

KT1_CASE("ORDR-UNLOAD", "set-down short of a held spot") {
	UnloadPoints p;
	KT1_CHECK(PlanUnloadPoints(0, 0, 100, 0, 20, 10, 0.000001f, p));
	KT1_CHECK_EQ(p.landX, 80.0f);
	KT1_CHECK_EQ(p.cargoX, 90.0f);
	KT1_CHECK(!PlanUnloadPoints(100, 0, 100, 0, 20, 10, 0.000001f, p));
	KT1_CHECK(!PlanUnloadPoints(100, 0, 100, 0, 20, 10, 0, p));
	KT1_CHECK(HoldsSpot(0, 0, 5, 9, 0, 5) && !HoldsSpot(0, 0, 5, 10, 0, 5));
}

KT1_CASE("ORDR-UNLOAD-BATCH", "03-114 a second passenger avoids the first and a blocked drop keeps the engine location") {
	int visits = 0;
	KT1_CHECK(ShortDropSpot(90, 100, 10, [&](float x, float z) { ++visits; return x == 90 && z == 100; }));
	KT1_CHECK_EQ(visits, 1);
	// A parked unit at the target overlaps a nominal 16-elmo gap by nine elmos.
	float dropX = 0, dropZ = 0;
	KT1_CHECK(ShortDropSpot(84, 100, 25, [&](float x, float z) {
		dropX = x; dropZ = z;
		return !HoldsSpot(x, z, 12.5f, 100, 100, 12.5f);
	}));
	KT1_CHECK(dropX == 71.5f && dropZ == 100);
	KT1_CHECK(ShortDropSpot(90, 100, 10, [](float x, float z) { return x == 90 && z == 110; }));
	KT1_CHECK(!ShortDropSpot(90, 100, 10, [](float, float) { return false; }));
}

KT1_RATE_CASE("ORDR-STILL", "reclaim starts a latency after the builder stands still; moving or a gap restarts it") {
	Rate::SetStepsPerSecond(testCase.StepsPerSecond());
	const auto latency = Rate::Steps(0.1);
	ReclaimStill record;
	for (int step = 0; step < latency; ++step) KT1_CHECK(!AskReclaim(record, true, step, latency));
	KT1_CHECK(AskReclaim(record, true, latency, latency));
	KT1_CHECK(!AskReclaim(record, false, latency + 1, latency));
	ReclaimStill gap;
	AskReclaim(gap, true, 0, latency);
	KT1_CHECK(!AskReclaim(gap, true, latency + 2, latency));
	KT1_CHECK(Still(0.05f, 0, 0.05f) && !Still(0.05f, 0.01f, 0.05f));
}

KT1_CASE("ORDR-TRANSFER-TARGET", "02-115 remove attack, repair and guard on the transferred unit, never coordinates") {
	OrderView order;
	order.numParams = 1;
	order.params[0] = 17;
	for (const auto kind : {CommandKind::Guard, CommandKind::Attack, CommandKind::Repair}) {
		order.kind = kind;
		KT1_CHECK(EndsOnTransfer(order, 17) && !EndsOnTransfer(order, 18));
	}
	order.kind = CommandKind::Reclaim;
	KT1_CHECK(!EndsOnTransfer(order, 17));
	order.kind = CommandKind::Attack;
	order.numParams = 3;
	KT1_CHECK(!EndsOnTransfer(order, 17));
}

KT1_CASE("ORDR-TRANSFER", "a transferred factory keeps only the item in progress") {
	KT1_CHECK_EQ(TransferKeep(true, 5), 1);
	KT1_CHECK_EQ(TransferKeep(false, 5), 0);
	KT1_CHECK_EQ(TransferKeep(true, 0), 0);
}

KT1_CASE("ORDR-TRANSFER-PAUSE", "a factory given mid-build comes out paused, as the original; an idle one does not") {
	KT1_CHECK(PauseAfterTransfer(false, true));    // a factory building B, paused before the gift or not
	KT1_CHECK(!PauseAfterTransfer(false, false));  // a factory with nothing in progress
	KT1_CHECK(PauseAfterTransfer(true, false));    // 15-037 station or drone
}

KT1_CASE("ORDR-STATE", "guard state follows removals, and the re-issue guard is one bit per row") {
	State state;
	state.Init(64);
	state.SetReissuing(10, 0, true);
	state.SetReissuing(10, 63, true);
	state.SetReissuing(20, 5, true);
	state.SetReissuing(20, 64, true);   // past the last row: ignored
	KT1_CHECK(state.Reissuing(10, 0) && state.Reissuing(10, 63) && !state.Reissuing(10, 5));
	KT1_CHECK(!state.Reissuing(20, 64) && !state.Reissuing(30, 0));
	state.landers.Insert(10);
	state.transfers.Insert(10);
	state.Forget(10);
	KT1_CHECK(state.Reissuing(20, 5) && !state.Reissuing(10, 0));
	KT1_CHECK(state.landers.Empty() && state.transfers.Empty());
	state.SetReissuing(20, 5, false);
	KT1_CHECK(!state.Reissuing(20, 5));
	KT1_CHECK(state.Track(100) == DenseIndex::NONE);
}

KT1_CASE("ORD-RULES-FACTORY-ASSIST", "an idle guarding factory takes one slot of the guarded queue (11-052)") {
	const std::array<int32_t, 3> q{7, 7, 9};
	const std::array<uint8_t, 3> all{1, 1, 1};
	const std::array<uint32_t, 3> tags{10, 22, 35};
	AssistPick p = PickAssistSlot(q, all, false);
	KT1_CHECK(p.TransferredTag(tags, true) == 22 && p.TransferredTag(tags, false) == 0);
	KT1_CHECK(p.TransferredTag({}, true) == 0);
	KT1_CHECK(p.index == 1 && p.remove);                 // never the front, which is being built
	p = PickAssistSlot(q, all, true);
	KT1_CHECK(p.TransferredTag(tags, true) == 0);
	KT1_CHECK(p.index == 1 && !p.remove);                // under repeat the slot stays
	const std::array<uint8_t, 3> onlyLast{1, 0, 1};
	KT1_CHECK(PickAssistSlot(q, onlyLast, false).index == 2);   // only what the helper can build
	const std::array<int32_t, 1> one{7};
	const std::array<uint8_t, 1> yes{1};
	KT1_CHECK(PickAssistSlot(one, yes, false).index == -1);     // a lone slot is the guarded factory's own
	KT1_CHECK(PickAssistSlot(one, yes, true).index == 0);       // unless it repeats
	KT1_CHECK(PickAssistSlot(std::span<const int32_t>{}, std::span<const uint8_t>{}, true).index == -1);
}

KT1_CASE("ORD-DS37-ASSIST-ROTATE", "DS-000037, PARITY:faf-re CUnitGuardTask: under repeat a taken slot goes to the back, so helpers work the whole loop") {
	std::vector<int32_t> q{5, 7, 9};   // the front (5) is being built
	const std::vector<uint8_t> all{1, 1, 1};
	std::vector<int32_t> taken;
	for (int i = 0; i < 4; ++i) {
		const AssistPick p = PickAssistSlot(q, all, true);
		KT1_CHECK(p.toBack && !p.remove && p.Rotates(true) && !p.Rotates(false));
		taken.push_back(q[p.index]);
		ApplyAssistTake(q, p);
		KT1_CHECK(q.size() == 3);   // the loop keeps every item
	}
	KT1_CHECK((taken == std::vector<int32_t>{7, 9, 7, 9}));   // not 7, 7, 7, 7; the front (5) is never taken
	std::vector<int32_t> once{5, 7, 9};
	ApplyAssistTake(once, PickAssistSlot(once, all, false));
	KT1_CHECK((once == std::vector<int32_t>{5, 9}));          // without repeat the slot is removed
	std::vector<int32_t> lone{5};
	const std::vector<uint8_t> yes{1};
	const AssistPick l = PickAssistSlot(lone, yes, true);
	KT1_CHECK(l.index == 0 && !l.Rotates(true));
	ApplyAssistTake(lone, l);
	KT1_CHECK((lone == std::vector<int32_t>{5}));             // a lone repeat slot stays put
}
