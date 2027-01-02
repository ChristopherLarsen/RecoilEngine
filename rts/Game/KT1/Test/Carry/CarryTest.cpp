/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Carry core cases (LUA-FREE S13): spc_cargo.lua's and spc_staging.lua's books and sums, by hand from the Lua.

#include <cmath>
#include <cmath>
#include <cstdlib>
#include <string>

#include "Game/KT1/Core/Carry/CarryState.h"
#include "Game/KT1/Core/Carry/Attachment.h"
#include "Game/KT1/Core/Registry/SaveLists.h"
#include "Game/KT1/Test/KT1Test.h"
#include "Game/KT1/Test/TestIdent.h"

using KT1::Test::Is;
using KT1::Test::Race;

namespace {
using namespace KT1::Core::Carry;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;
}

KT1_CASE("CARRY-BOARD-EASE", "MO10: a rider starts and ends its rise slowly and is halfway at half the time") {
	const auto ease = [](float k) { return BoardEase(k, [](float half) { return std::cos(3.14159265f * half); }); };
	KT1_CHECK(ease(0) == 0 && ease(1) == 1 && ease(-1) == 0 && ease(2) == 1);
	KT1_CHECK(std::abs(ease(0.5f) - 0.5f) < 1e-4f);
	KT1_CHECK(std::abs(ease(0.25f) - 0.146447f) < 1e-4f);
}

KT1_CASE("CARRY-ATTACH", "02-014: forced transfers cannot introduce parent cycles") {
	struct Node {
		const Node* parent = nullptr;
		const Node* GetTransporter() const { return parent; }
	};
	Node root, middle{&root}, leaf{&middle}, other;
	KT1_CHECK(CanAttach(&leaf, &other));
	KT1_CHECK(!CanAttach(&leaf, &leaf));
	KT1_CHECK(!CanAttach(&leaf, &middle));
	KT1_CHECK(!CanAttach(&leaf, &root));
	root.parent = &middle;
	KT1_CHECK(!CanAttach(&leaf, &other));
}

KT1_CASE("CARRY-DAMAGED-DOCK-ENEMY", "DS-000011, ORD-004 v14 R9: an enemy in sight does not stop a damaged aircraft going to a free pad") {
	KT1_CHECK(DamagedDocks(true, true, true));
	KT1_CHECK(DamagedDocks(true, true, false));
	KT1_CHECK(!DamagedDocks(true, false, false));   // no pad: no dock
	KT1_CHECK(!DamagedDocks(false, true, false));   // already fighting: finishes the fight first
}

KT1_CASE("CARRY-LOAD-OWN", "team-sharing gap 5: a transport loads its own army's units, never an ally's or enemy's") {
	KT1_CHECK(KT1::Core::Carry::MayLoad(3, 3));
	KT1_CHECK(!KT1::Core::Carry::MayLoad(2, 3) && !KT1::Core::Carry::MayLoad(4, 3));
}

KT1_CASE("CARRY-QUEUE", "a freed slot goes by band, then health, then fuel, then id (SPC-012 v13 R1)") {
	KT1_CHECK(Before({9, 0, 1.0f, 1.0f}, {1, 1, 0.1f, 0.1f}));
	KT1_CHECK(Before({9, 1, 0.5f, 1.0f}, {1, 1, 0.6f, 0.1f}));
	KT1_CHECK(Before({9, 1, 0.5f, 0.2f}, {1, 1, 0.5f, 0.3f}));
	KT1_CHECK(Before({1, 1, 0.5f, 0.2f}, {9, 1, 0.5f, 0.2f}));
	KT1_CHECK(!Before({1, 1, 0.5f, 0.2f}, {1, 1, 0.5f, 0.2f}));
}

KT1_CASE("CARRY-TIMES", "load spacing past its list repeats the last gap; load time is the line through the two points") {
	const std::vector<float> sp{0, 2, 5};
	KT1_CHECK(SpacingAt(sp, 2) == 2.0f);
	KT1_CHECK(SpacingAt(sp, 5) == 11.0f);
	KT1_CHECK(LoadTimeAt({3, 7}, 10) == 3.0f);
	KT1_CHECK(LoadTimeAt({3, 7}, 20) == 5.0f);
	KT1_CHECK(FramesOf(0.5f, 10) == 5);
}

KT1_CASE("CARRY-SLOTS", "the lowest slot no other occupant has; a dead unit leaves every book") {
	State s;
	s.occupants[1] = {10, 11, 12};
	s.slotOf = {{10, 1}, {11, 3}};
	KT1_CHECK(s.FreeSlot(1, 12) == 2);
	s.stored[5] = {20, 21};
	s.carrierOf = {{20, 5}, {21, 5}};
	s.ForgetCargo(20);
	KT1_CHECK(s.StoredCount(5) == 1 && s.carrierOf.count(20) == 0);
	s.ForgetCargo(5);
	KT1_CHECK(s.StoredCount(5) == 0);
}

KT1_CASE("CARRY-REPAIR", "a repair near full health asks only for what the unsettled requests leave (review 2026-11-25 #14)") {
	State s;
	KT1_CHECK(s.RepairPart(7, 90, 100, 5) == 1.0f);
	s.Asked(7, 8);
	KT1_CHECK(s.RepairPart(7, 90, 100, 4) == 0.5f);
	s.Settled({7, 80, 1, 100}, 10);
	KT1_CHECK(s.repPend.empty());
}

KT1_CASE("CARRY-REPAIR-AGAIN", "13-048: a fresh hit during refuelling restarts repairs without another attach draw") {
	State s;
	s.padOf[7] = 10;
	s.CheckPadRepair(7, 100, 100);
	KT1_CHECK(s.repairDue.empty());
	s.CheckPadRepair(7, 90, 100);
	s.CheckPadRepair(7, 89, 100);
	KT1_CHECK(s.repairDue.size() == 1 && s.repairDue.count(7) && s.extraDue.empty());
	s.padOf.erase(7);
	s.CancelRepair(7);
	s.CheckPadRepair(7, 80, 100);
	KT1_CHECK(s.repairDue.empty());
}

KT1_CASE("CARRY-CARGOSPEED", "cargo reductions slow a transport to a floor of (1 - cap) of its max speed") {
	KT1_CHECK(std::abs(TransportSpeedFactor(10, 0.15f + 0.30f, 0.70f) - 0.955f) < 1e-6f);   // the original's T1 + T2
	KT1_CHECK(std::abs(TransportSpeedFactor(10, 5 * 0.60f, 0.70f) - 0.70f) < 1e-6f);   // five T3: below the cap
	KT1_CHECK(std::abs(TransportSpeedFactor(10, 12 * 0.60f, 0.70f) - 0.30f) < 1e-6f);   // past the cap at 7: the original's 30 % floor
	KT1_CHECK(TransportSpeedFactor(10, 0, 0.70f) == 1.0f);   // no cargo: full speed
	KT1_CHECK(TransportSpeedFactor(0, 3.1f, 0.70f) == 1.0f);   // no max speed: full factor
}

KT1_CASE("CARRY-NAMED-LAUNCH", "11-071 one selected launch keeps the rest of the deck and survives a save") {
	State s;
	s.stored[5] = {20, 21, 22};
	for (int32_t a : s.stored[5]) s.carrierOf[a] = 5;
	s.dockOrdered.insert(21);
	s.launching[5].aircraft = 21;
	Writer w;
	Save(s, w);
	Reader r(w.Bytes());
	State t;
	KT1_CHECK(Load(t, 100, r) && r.AtEnd());
	KT1_CHECK_EQ(t.LaunchFront(5, 10, 1.0f, 30), 21);
	KT1_CHECK(t.stored[5] == std::vector<int32_t>({20, 22}));
	KT1_CHECK(!t.launching.count(5) && !t.carrierOf.count(21) && !t.dockOrdered.count(21));
	t.launching[5].aircraft = 21;
	KT1_CHECK_EQ(t.LaunchFront(5, 11, 1.0f, 30), -1);
	KT1_CHECK_EQ(t.StoredCount(5), 2);

	// v7 ended before the single selection and queued count, and always launched in deck order.
	Writer v9;                                                                   // the V9 to V11 tail: six empty containers
	for (int i = 0; i < 6; ++i) KT1::Core::Registry::PutCount(v9, 0);
	const std::string legacy = w.Bytes().substr(0, w.Bytes().size() - v9.Bytes().size() - sizeof(int32_t) - sizeof(uint32_t));
	Reader old(legacy);
	State u;
	KT1_CHECK(Load(u, 100, old, 7) && old.AtEnd());
	KT1_CHECK_EQ(u.LaunchFront(5, 10, 1.0f, 30), 20);
	Reader cut(legacy);
	KT1_CHECK(!Load(u, 100, cut));
}

KT1_CASE("CARRY-SHIFT-LAUNCH", "11-071 selected launches keep order, destination and cooldown across a save") {
	State s;
	s.stored[5] = {20, 21, 22};
	for (int32_t a : s.stored[5]) s.carrierOf[a] = 5;
	s.QueueLaunch(5, {true, 1, 0, 1, 22}, false, 10);
	s.QueueLaunch(5, {true, 2, 0, 3, 20}, true, 10);
	s.QueueLaunch(5, {true, 4, 0, 4, 20}, true, 10);
	Writer w;
	Save(s, w);
	Reader r(w.Bytes());
	State t;
	KT1_CHECK(Load(t, 100, r) && r.AtEnd());
	KT1_CHECK_EQ(t.LaunchFront(5, 10, 1, 30), 22);
	KT1_CHECK(t.launching[5].x == 2 && t.launching[5].z == 3 && t.launching[5].queued.empty());
	KT1_CHECK_EQ(t.LaunchFront(5, 39, 1, 30), -1);
	KT1_CHECK_EQ(t.LaunchFront(5, 40, 1, 30), 20);
	KT1_CHECK(!t.launching.count(5) && t.stored[5] == std::vector<int32_t>({21}));
	s.ForgetCargo(22);
	KT1_CHECK_EQ(s.LaunchFront(5, 10, 1, 30), 20);
}

KT1_CASE("CARRY-DS143-HIDDEN-AFTER-LOAD", "a loaded game knows every stored aircraft to hide again, and none that left") {
	State s;
	s.stored[5] = {20, 21};
	s.stored[7] = {30};
	s.stored[8] = {};
	for (int32_t a : s.stored[5]) s.carrierOf[a] = 5;
	s.carrierOf[30] = 7;
	s.launching[5].aircraft = 20;
	KT1_CHECK_EQ(s.LaunchFront(5, 10, 1.0f, 30), 20);
	Writer w;
	Save(s, w);
	Reader r(w.Bytes());
	State t;
	KT1_CHECK(Load(t, 100, r) && r.AtEnd());
	KT1_CHECK(t.HiddenUnits() == std::vector<int32_t>({21, 30}));
	KT1_CHECK(State{}.HiddenUnits().empty());
	KT1_CHECK(t.Hidden(21) && t.Hidden(30) && !t.Hidden(20) && !t.Hidden(99) && !State{}.Hidden(21));
}

KT1_CASE("CARRY-DS204-REPAIR-BANK", "DS-000204: the part of a repair step already paid for survives a save; an older save has none") {
	State s;
	KT1_CHECK_EQ(s.Bank(7, 0.5f), 0.0f);
	KT1_CHECK_EQ(s.Bank(8, 0.25f), 0.0f);
	Writer w;
	Save(s, w);
	Reader r(w.Bytes());
	State t;
	KT1_CHECK(Load(t, 100, r) && r.AtEnd());
	KT1_CHECK_EQ(t.Bank(7, 0.5f), 1.0f);     // the two halves pay one step, with nothing left over
	KT1_CHECK(!t.repairBank.count(7));
	KT1_CHECK_EQ(t.Bank(8, 0.5f), 0.0f);
	KT1_CHECK_EQ(t.Bank(8, 0.5f), 1.0f);
	KT1_CHECK_EQ(t.repairBank[8], 0.25f);    // the rest stays

	Writer full, bank;
	Save(State{}, full);
	KT1::Core::Registry::PutCount(bank, 0);
	const std::string v10 = full.Bytes().substr(0, full.Bytes().size() - bank.Bytes().size());
	Reader old(v10);
	State u;
	KT1_CHECK(Load(u, 100, old, 10) && old.AtEnd() && u.repairBank.empty());

	s.repairBank[9] = 1.5f;                  // never a value the rule leaves behind
	Writer bad;
	Save(s, bad);
	Reader b(bad.Bytes());
	State v;
	KT1_CHECK(!Load(v, 100, b));
}

KT1_CASE("CARRY-SAVE", "a save that reads back to the same bytes; a cut one is refused") {
	State s;
	s.defs.resize(3);
	s.defs[1].storage = 4.0f;
	s.defs[2].spacing = {0, 1};
	s.defs[2].transportReduction = 1.28f;
	s.defs[2].transportHoverHeight = 16.5f;
	s.cargoCap = 0.5f;
	s.speedBase[9] = {10.0f, 9.0f};
	s.cargoFactor[9] = 0.8f;
	s.stored[5] = {20};
	s.refused[3] = {1, 2};
	s.emptied[8][2] = 1.5f;
	s.callDue.push_back({4, 5});
	s.asks[1] = {7, 1, 1, 2};
	s.launching[5].hasZ = true;
	Writer w;
	Save(s, w);
	Reader r(w.Bytes());
	State t;
	KT1_CHECK(Load(t, 100, r) && r.AtEnd());
	KT1_CHECK(t.defs[2].transportReduction == 1.28f && t.defs[2].transportHoverHeight == 16.5f && t.cargoCap == 0.5f && t.speedBase[9][1] == 9.0f && t.cargoFactor[9] == 0.8f);
	Writer again;
	Save(t, again);
	KT1_CHECK(again.Bytes() == w.Bytes());
	const std::string half = w.Bytes().substr(0, w.Bytes().size() / 2);
	Reader cut(half);
	State u;
	KT1_CHECK(!Load(u, 100, cut));
}

KT1_CASE("CARRY-BREAKOFF-GUARD", "11-079: a guarding aircraft breaks off to a pad; a patrol only with its patrol queued") {
	KT1_CHECK(BreaksOffToPad(DockFront::Guard, false, false));
	KT1_CHECK(BreaksOffToPad(DockFront::Patrol, true, false));
	KT1_CHECK(BreaksOffToPad(DockFront::Fight, true, true));
	KT1_CHECK(!BreaksOffToPad(DockFront::Fight, true, false));   // player's fight, with patrol queued behind it
	KT1_CHECK(!BreaksOffToPad(DockFront::Fight, false, true));
	KT1_CHECK(!BreaksOffToPad(DockFront::Other, true, false));
	KT1_CHECK(BreaksOffToPad(DockFront::Move, false, true, true));
	KT1_CHECK(!BreaksOffToPad(DockFront::Move, false, false, true));
	KT1_CHECK(!BreaksOffToPad(DockFront::Move, false, true, false));
}

KT1_CASE("CARRY-PAD-ORDER", "SPC-012-I a dock order chooses the nearest free pad, then the nearest busy pad") {
	constexpr float scan = 37.5f * 8.0f;   // parity carry.json
	constexpr auto order = PadSearch::DockOrder;
	PadChoice best;
	// The aircraft at x=20 MU sees a full g at x=0 and a free h at x=200.
	best.Consider(order, scan, 1, 20.0f * 8.0f, false);
	best.Consider(order, scan, 2, 180.0f * 8.0f, true);
	KT1_CHECK_EQ(best.unit, 2);
	best.Consider(order, scan, 3, 80.0f, true);
	best.Consider(order, scan, 4, 20.0f, false);
	KT1_CHECK_EQ(best.unit, 3);
	PadChoice busy;
	busy.Consider(order, scan, 7, 400.0f, false);
	busy.Consider(order, scan, 5, 400.0f, false);
	KT1_CHECK_EQ(busy.unit, 5);
	busy.Consider(order, scan, 9, 350.0f, false);
	KT1_CHECK_EQ(busy.unit, 9);
}

KT1_CASE("CARRY-PAD-ANSWER", "SF1, UI9: a dock order is answered 'none' without a platform, 'busy' when none has room") {
	using Answer = PadCensus::Answer;
	PadCensus pads;
	KT1_CHECK(pads.Says() == Answer::None);
	pads.Count(false);
	KT1_CHECK(pads.Says() == Answer::Busy);
	pads.Count(true);
	pads.Count(false);
	KT1_CHECK(pads.Says() == Answer::Room);
}

KT1_CASE("CARRY-PAD-PATROL", "SPC-012-loop low fuel and damage both keep the local scan: no pad beyond it (Unit.cpp:14690-14788)") {
	constexpr float scan = 37.5f * 8.0f;
	constexpr float patrol = 60.0f * 8.0f;
	PadChoice fuel, damage;
	KT1_CHECK(BreaksOffToPad(DockFront::Fight, true, true));
	fuel.Consider(PadSearch::LowFuel, scan, 1, 100.0f, false);
	fuel.Consider(PadSearch::LowFuel, scan, 7, patrol, true);
	damage.Consider(PadSearch::Damage, scan, 7, patrol, true);
	KT1_CHECK_EQ(fuel.unit, -1);
	KT1_CHECK_EQ(damage.unit, -1);
	// Local automatic selection retains the lowest eligible id, including the scan boundary.
	for (auto search : {PadSearch::LowFuel, PadSearch::Damage}) {
		PadChoice local;
		local.Consider(search, scan, 3, 100.0f, true);
		local.Consider(search, scan, 2, scan, true);
		local.Consider(search, scan, 1, 50.0f, false);
		local.Consider(search, scan, 0, scan + 1.0f, true);
		KT1_CHECK_EQ(local.unit, 2);
	}
}

KT1_CASE("CARRY-PAD-COST", "11-046: a pad's own per-aircraft size wins; the staging cruiser takes a fighter, bomber or class-2 fighter in its one slot") {
	Def cruiser;
	cruiser.padSlots = 1.0f;     // PARITY:G0-SPC the original cruiser's one docking slot
	cruiser.padEach = 1.0f;      // PARITY:G0-SPC its class 1, 2 and 3 attach sizes are all 1
	Def pad;
	pad.padSlots = 4.0f;         // PARITY:G0-SPC an air staging platform
	Def fighter, bomber, heavy, none;
	fighter.padSize = 2.0f;      // PARITY:REF-ANSWERS-2026-11-10 slot_size fight
	bomber.padSize = 2.0f;       // PARITY:REF-ANSWERS-2026-11-10 slot_size bomb
	heavy.padSize = 4.0f;        // PARITY:REF-ANSWERS-2026-11-10 slot_size hbomb
	for (const Def* a : {&fighter, &bomber, &heavy, &none}) KT1_CHECK(PadCost(cruiser, *a) <= *cruiser.padSlots);
	KT1_CHECK(PadCost(pad, fighter) == 2.0f);
	KT1_CHECK(PadCost(pad, heavy) == 4.0f);
	KT1_CHECK(PadCost(pad, none) == 1.0f);
	KT1_CHECK(PadCost(cruiser, heavy) == 1.0f);
}

KT1_CASE("CARRY-PAD-PATROLTICK", "airpad: the low-fuel return is checked on the patrol task's 0.7 s tick, as the original") {
	KT1::Core::Rate::SetStepsPerSecond(30);   // KT1 lint: allow frame-literal its numbers are frames of 30
	KT1_CHECK(PatrolCheckDue(100, 100));
	KT1_CHECK(PatrolCheckDue(121, 100));
	KT1_CHECK(!PatrolCheckDue(120, 100));
	KT1_CHECK(!PatrolCheckDue(99, 100));
}

KT1_CASE("CARRY-PAD-APPROACH", "airpad: the landing moves at most one step a frame and ends exactly on the slot") {
	const ApproachPos a = ApproachStep(0, 167, 0, 0, 36, 170, 10);
	KT1_CHECK(!a.there);
	KT1_CHECK(std::fabs(std::sqrt(a.x * a.x + (a.y - 167) * (a.y - 167) + a.z * a.z) - 10.0f) < 1e-3f);
	const ApproachPos b = ApproachStep(0, 40, 165, 0, 36, 170, 10);
	KT1_CHECK(b.there && b.x == 0 && b.y == 36 && b.z == 170);
}

KT1_CASE("CARRY-PAD-GLIDE", "airpad: level flight while the pad is far, then a glide down onto the slot, as FAF-air02") {
	const ApproachPos far = GlideStep(0, 167, 0, 0, 36, 500, 10);
	KT1_CHECK(!far.there && far.y == 167 && std::fabs(far.z - 10) < 1e-3f);
	const ApproachPos near = GlideStep(0, 167, 0, 0, 36, 100, 10);
	KT1_CHECK(!near.there && near.y < 167 && near.z > 0);
	const ApproachPos end = GlideStep(0, 40, 99, 0, 36, 100, 10);
	KT1_CHECK(end.there && end.y == 36 && end.z == 100);
}

KT1_CASE("CARRY-PAD-QUEUE-LANDS", "DS-000090: a waiting aircraft called to a free slot reserves it and flies down; it is not docked yet") {
	State s;
	s.occupants[1] = {7};
	s.slotOf[7] = 1;
	s.padOf[7] = 1;
	s.waiting[1] = {8, 9};
	s.BeginLanding(1, 8);
	KT1_CHECK(!s.WaitsAt(1, 8) && s.WaitsAt(1, 9));       // the queue moves up
	KT1_CHECK(s.landing.at(8) == 1 && s.slotOf.at(8) == 2);
	KT1_CHECK_EQ(s.occupants.at(1).size(), 2u);           // the slot is taken while it flies down
	KT1_CHECK(s.padOf.count(8) == 0 && s.repairDue.count(8) == 0);
}

KT1_CASE("CARRY-LOAD-CLASS", "DS-000257: a carrier or pad takes only aircraft that may dock, a slot transport no aircraft") {
	const ClassFacts tank, plane{false, false, true, true}, lifter{false, false, true, false};
	const auto On = [](ClassFacts f, bool platform, bool slots) { f.platform = platform; f.slots = slots; return f; };
	KT1_CHECK(TakesClass(On(plane, true, false)) && !TakesClass(On(lifter, true, false)) && !TakesClass(On(tank, true, false)));
	KT1_CHECK(TakesClass(On(tank, false, true)) && !TakesClass(On(plane, false, true)));
	KT1_CHECK(TakesClass(On(tank, true, true)) && TakesClass(On(plane, true, true)));       // both kinds of room
	KT1_CHECK(TakesClass(On(tank, false, false)) && TakesClass(On(plane, false, false)));   // not ours to judge
}

KT1_CASE("CARRY-LOAD-ONTO", "DS-000257: the cargo's own load order lands on a carrier, docks on a pad, is refused by the wrong transport") {
	const ClassFacts platform{true, false, true, true}, slots{false, true, false, false};
	KT1_CHECK(LoadOnto(platform, true) == Onto::Land);
	KT1_CHECK(LoadOnto(platform, false) == Onto::Dock);
	KT1_CHECK(LoadOnto({true, false, true, false}, true) == Onto::Refuse);
	KT1_CHECK(LoadOnto({true, false, false, false}, true) == Onto::Refuse);   // a tank onto a carrier
	KT1_CHECK(LoadOnto(slots, false) == Onto::Pass);                          // the pickup rule checks the room
	KT1_CHECK(LoadOnto({false, true, true, true}, false) == Onto::Refuse);    // an aircraft into a transport
	KT1_CHECK(LoadOnto({}, false) == Onto::Pass);
}

KT1_CASE("CARRY-SHIFT-LOAD-WAITS", "DS-000091: a Shift-loaded aircraft runs its earlier orders before it flies to the carrier; a plain load does not wait") {
	State s;
	s.QueueArrival(5, 20, true, false);
	s.NoteLoad(5, 20, true, true);
	KT1_CHECK(s.HoldsLoad(20, true));
	Writer w;
	Save(s, w);
	Reader r(w.Bytes());
	State t;
	KT1_CHECK(Load(t, 100, r) && r.AtEnd() && t.HoldsLoad(20, true));
	KT1_CHECK(!s.HoldsLoad(20, false));   // its queue ran out: it comes in now
	KT1_CHECK(!s.HoldsLoad(20, true));    // and the approach order we give it does not hold it again
	s.NoteLoad(5, 20, false, true);
	KT1_CHECK(!s.HoldsLoad(20, true));    // a plain load replaces its orders
	s.NoteLoad(5, 20, true, false);
	KT1_CHECK(!s.HoldsLoad(20, true));    // nothing queued: it comes at once
	s.NoteLoad(5, 20, true, true);
	s.CancelArrival(20);
	KT1_CHECK(!s.HoldsLoad(20, true));    // no longer on its way
	s.NoteLoad(6, 20, true, true);
	KT1_CHECK(!s.HoldsLoad(20, true));    // the carrier did not take it
}

KT1_CASE("CARRY-DECK-SHUT", "a deck is shut in the submerged layers") {
	KT1_CHECK(DeckShut("sub") && DeckShut("seabed"));
	KT1_CHECK(!DeckShut("water") && !DeckShut("land") && !DeckShut("air"));
}

KT1_CASE("CARRY-DECK-LANDING", "DS-000158: an aircraft in reach flies down to the carrier's deck and is stored only there, at its turn") {
	KT1_CHECK(!DeckStart(161, 160, false, false, 0, 0, 0));    // out of reach
	KT1_CHECK(DeckStart(160, 160, false, false, 0, 0, 50));    // unpaced: at once
	KT1_CHECK(!DeckStart(100, 160, true, true, 90, 20, 100));  // a dived carrier's deck is shut
	KT1_CHECK(!DeckStart(100, 160, false, true, 79, 20, 100) && DeckStart(100, 160, false, true, 80, 20, 100));

	float x = 160, y = 180;
	int32_t f = 0;
	for (; f < 1000; ++f) {
		const ApproachPos at = GlideStep(x, y, 0, 0, 20, 0, 8);
		const DeckStep turn = DeckTurn(true, false, at.there, f, 0);
		if (turn == DeckStep::Store) break;
		KT1_CHECK(turn == DeckStep::Descend);
		x = at.x; y = at.y;
	}
	KT1_CHECK(f > 10 && f < 1000);                             // not at cruise height, not on the first frame
	KT1_CHECK(std::fabs(x) <= 12 && std::fabs(y - 20) <= 12);  // within one glide step of the deck
	KT1_CHECK(std::abs(f - GlideFrames(160, 160, 8)) <= 2);

	KT1_CHECK(DeckTurn(true, false, true, 99, 100) == DeckStep::Descend);   // on the deck before its turn
	KT1_CHECK(DeckTurn(false, false, true, 100, 100) == DeckStep::BreakOff);
	KT1_CHECK(DeckTurn(true, true, false, 100, 100) == DeckStep::BreakOff);

	State s;
	s.QueueArrival(5, 20, true, true);
	KT1_CHECK(s.Inbound(5, 20) && !s.Inbound(6, 20));
	s.CancelArrival(20);
	KT1_CHECK(!s.Inbound(5, 20));
}

KT1_CASE("CARRY-DOCK-REDIRECTED", "DS-000157: a new Dock on another pad ends the descent; the same pad, no pad or a queued Dock keeps it") {
	State s;
	s.landing[20] = 5;                               // flying down to pad 5
	KT1_CHECK(s.Redirected(20, 6));                  // Dock on pad 6: the landing on 5 is dropped
	KT1_CHECK(!s.Redirected(20, 5) && !s.Redirected(21, 6));
	KT1_CHECK(s.Destination(20) == 5);               // a Dock that names no pad stays with 5
	KT1_CHECK(DockAsksFor(true, true, 5, 5));        // also with Dock 6 queued behind it: the front order counts
	KT1_CHECK(DockAsksFor(true, false, -1, 5));
	KT1_CHECK(!DockAsksFor(true, true, 6, 5));       // redirected: no attach on 5
	KT1_CHECK(!DockAsksFor(false, true, 5, 5));      // Move or Stop

	s.QueueArrival(6, 20, false, true);
	KT1_CHECK(s.Destination(20) == 6);               // the new approach wins over the old landing
	s.landing.erase(20);
	KT1_CHECK(!s.Redirected(20, 6) && s.Destination(20) == 6);
}

KT1_CASE("CARRY-LOAD-STOPS-BUILD", "owner 2026-12-19: a builder picked up by a transport stops building and keeps no queued work") {
	KT1_CHECK(StopsWorkOnLoad(true, true, false));    // building now
	KT1_CHECK(StopsWorkOnLoad(true, false, true));    // a queued build would start from the air
	KT1_CHECK(!StopsWorkOnLoad(true, false, false));  // idle builder: nothing to stop
	KT1_CHECK(!StopsWorkOnLoad(false, true, true));   // not a builder: its queue is left alone
}

KT1_CASE("CARRY-REPAIR-STALL", "pad repair when energy is short: a step is paid only once the granted share adds up to a whole one, as the original's request") {
	KT1::Core::Carry::State s;
	KT1_CHECK(s.Bank(7, 1.0f) == 1.0f && s.repairBank.count(7) == 0);
	KT1_CHECK(s.Bank(7, 0.4f) == 0.0f);
	KT1_CHECK(s.Bank(7, 0.4f) == 0.0f);
	KT1_CHECK(s.Bank(7, 0.4f) == 1.0f);   // 1.2: one step, 0.2 kept
	KT1_CHECK(s.repairBank.count(7) == 1);
	s.CancelRepair(7);
	KT1_CHECK(s.repairBank.count(7) == 0);
}

KT1_CASE("CARRY-PAD-COST-CLASS", "owner 2026-12-19: pad slots by the original's size class; a code entry beats its kind, an unknown kind costs big") {
	const std::map<std::string, float> slots{{"fight", 1}, {"gun", 1}, {"bomb", 2}, {"t3-air-bomb", 4}, {"t3-air-gun-a", 2}, {"t2-air-bomb-y", 1}};
	KT1_CHECK(PadCost(slots, "t1-air-fight-a", Is("T1-AIR-FIGHT"), 5) == 1);   // 4 interceptors on a 4-slot pad
	KT1_CHECK(PadCost(slots, "t3-air-gun-a", Is("T3-AIR-GUN"), 5) == 2);
	KT1_CHECK(PadCost(slots, "t2-air-bomb-y", Is("T2-AIR-BOMB", Race::Grey), 5) == 1);
	KT1_CHECK(PadCost(slots, "t1-air-bomb-a", Is("T1-AIR-BOMB"), 5) == 2);
	KT1_CHECK(PadCost(slots, "t3-air-hbomb-a", Is("T3-AIR-BOMB"), 5) == 4);
	KT1_CHECK(PadCost(slots, "t4-air-mega-z", Is("T4-AIR-GIANT", Race::Arachnid), 5) == 5);
}


KT1_CASE("CARRY-STORED-CARGO-OFF", "DS-000013: a naval carrier switches its stored aircraft's intel and upkeep off, a flying one does not") {
	KT1_CHECK(StorageDisablesCargo(true));
	KT1_CHECK(!StorageDisablesCargo(false));   // the CZAR's cargo keeps both
}

KT1_CASE("CARRY-RELEASE-FALLS", "owner 2026-12-19: cargo let go above the ground falls to it, never hangs") {
	KT1_CHECK(FallsOnRelease(false, 120.0f));   // the Commander let go at flight height
	KT1_CHECK(!FallsOnRelease(false, 0.5f));    // set down on the ground: stays put
	KT1_CHECK(!FallsOnRelease(true, 120.0f));   // an aircraft let go flies on
}

KT1_CASE("CARRY-RELEASE-AT-GROUND", "coordinator 2026-12-19: an air transport lets go of a ground unit only near ground contact") {
	KT1_CHECK(!MayRelease(false, 120.0f));   // still at flight height: keep descending
	KT1_CHECK(MayRelease(false, 2.0f));      // down at the ground
	KT1_CHECK(MayRelease(true, 120.0f));     // an aircraft cargo may leave at any height
	KT1_CHECK(MayRelease(false, 20.0f, 10.0f));   // a transport holding its designed load hover
	KT1_CHECK(!MayRelease(false, 120.0f, 10.0f));
}
