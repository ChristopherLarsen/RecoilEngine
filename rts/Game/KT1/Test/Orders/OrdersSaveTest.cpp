/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Orders/OrdersSave, engine-free (LUA-FREE H06 part 2): system Orders' state saved and loaded into a fresh one
// writes the same bytes, gives every unit its old slot and turn place, and goes on as the unbroken one; another unit
// limit, a used state, a cut chunk and a bad value are refused. The rule's part (what the game handed over) likewise.

#include "../KT1Test.h"

#include <string>
#include <utility>
#include <vector>

#include "Game/KT1/Core/Common/Rate.h"
#include "Game/KT1/Core/Orders/MoveTracking.h"
#include "Game/KT1/Core/Orders/OrdersConfig.h"
#include "Game/KT1/Core/Orders/OrdersSave.h"
#include "Game/KT1/Core/Orders/QueueHandling.h"
#include "Game/KT1/Core/Orders/TrackRecord.h"
#include "Game/KT1/Core/Registry/SaveBlock.h"

using namespace KT1::Core::Orders;
using KT1::Core::DenseIndex;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

namespace {

constexpr int32_t MAX_UNITS = 64;
constexpr int32_t DEFS = 5;
constexpr float MAP = 2048;

void Fresh(State& s, int32_t maxUnits = MAX_UNITS) { s.Init(maxUnits, DEFS, MAP, MAP, OrdersConfig{}); }

TrackEvent Event(TrackEventKind kind, UnitId unit, int32_t def, float x, float z, Step step) {
	TrackEvent e;
	e.kind = kind;
	e.unit = unit;
	e.defId = def;
	e.x = x;
	e.z = z;
	e.radius = 16;
	e.step = step;
	return e;
}

// a state as a game leaves it between steps: units joined and gone (slots out of id order), the turn list after a
// leave, a tracked move, a stalled builder, a ferry, a self-destruct, goal cells, a structure and blocking changes
void Busy(State& s) {
	Fresh(s);
	for (int32_t d = 1; d <= DEFS; ++d) s.defs[d].Set(DefFlag::CanMove, true);   // ground movers: a move is fresh
	for (const UnitId u : {3, 9, 5, 12, 20}) s.Track(u, 1 + u % DEFS);
	for (const UnitId u : {5, 3, 9, 12, 20}) s.turn.Add(u);
	ApplyTrackEvent(s, Event(TrackEventKind::Leave, 9, 0, 0, 0, 30));   // slot 1 now holds unit 20, turn slot 2 too
	ApplyTrackEvent(s, Event(TrackEventKind::Fresh, 5, 1, 0, 0, 40));
	ApplyTrackEvent(s, Event(TrackEventKind::Mark, -1, 0, 100, 200, 41));
	ApplyTrackEvent(s, Event(TrackEventKind::Mark, -1, 0, 900, 50, 42));
	s.structures.Add(12, 300, 400);
	s.structures.Add(20, 310, 405);

	const DenseIndex::Slot a = s.SlotOf(3);
	s.own[a] = OwnStep{77, OwnKind::Repair, 12};
	s.nextCheck[a] = 90;
	s.frontClass[a] = static_cast<uint8_t>(FrontClass::OwnFightOrPatrol);
	s.given[a].push_back({CommandKind::Repair, 12});
	s.stall[a].active = true;
	s.stall[a].kind = CommandKind::Reclaim;
	s.stall[a].tried = 2;
	s.stall[a].spots[1] = {1.5f, -2.25f};
	s.pending[a] = {true, CommandKind::Reclaim, OwnKind::Reclaim, 1009};
	s.walk[a].active = true;
	s.walk[a].count = 1;
	s.walk[a].tags[0] = 501;
	s.move[a].active = true;
	s.move[a].gx = 123.25f;
	s.move[a].best = 0.1f;
	s.move[a].lastReach = Reach::Unreachable;
	s.moveUnits.Insert(3);
	s.selfDestruct[a] = 500;
	s.selfDestructUnits.Insert(3);
	GoalCellRecord cell;
	cell.x = 4;
	cell.z = 5;
	AddGoalCell(s.goalCells[a], cell, 4);
	s.fireState[a] = static_cast<uint8_t>(FireState::Hold);

	const DenseIndex::Slot t = s.SlotOf(12);
	s.ferry[t].active = true;
	s.ferry[t].marker = 33;
	s.ferry[t].arrived.push_back({5, 44});
	s.ferry[t].waiting = {5, 3};
	s.ferry[t].helper = true;
	s.ferryUnits.Insert(12);
	s.loading[t].active = true;
	s.loading[t].intervalS = 0.75f;
	s.orderClock[t] = OrderClock{ClockKind::Unload, 41, true};
	s.loadOrder[t] = {5};
	s.waypointDue[s.SlotOf(5)] = WaypointDue{true, 1, 2, 3};
	s.waypointUnits.Insert(5);

	s.defs[1].reach = 300;
	s.defs[2].tier = 3;
	s.defs[2].escortHalt = 228;
	s.defs[2].Set(DefFlag::PointerOnly, true);
	s.failures.push_back({5, 44, FailReason::BoxedIn});
	s.riderOrders.push_back({5, 12, true, {{10, 32, {1.5f, 2, 3}}, {0, 0, {}}}});
	s.routeEngine = 1;
	s.fillSquaresUsed = 17;
	s.refillTurn = 23;
	s.fillTurn = 21;
	s.ferrySpots.push_back({5, 20, 1.5f, 2, 3});
	s.ferry[t].single = true;
	s.ferryMoves.push_back({33, 4.5f, 5, 6, {{12, -3}}});
	s.ferry[t].held = {{5, 1}, {20, 2}};
	s.move[a].area = KeepArea(s, {2, 5, 6});
	s.move[a].shape = 2;
	s.move[a].offGrid = true;
	s.wide.Add({4, 3, 5, 12, 20.5f, true}, 77, 64, {130, 131, 195, 260}, {3, 8});
}

// what a block before version 18, before 17 and before 16 does not have
void NoVersion18(State& s) { s.wide.areas.clear(); }
void NoVersion17(State& s) {
	NoVersion18(s);
	s.ferry[s.SlotOf(12)].held.clear();
}
void NoVersion16(State& s) {
	NoVersion17(s);
	s.ferry[s.SlotOf(12)].single = false;
	s.ferryMoves.clear();
}

// the bytes of version 17: without Busy's one wide area, which version 18 writes last
std::string BeforeVersion18(std::string bytes) {
	bytes.resize(bytes.size() - (4 + 21 + 20 + 12 + 4));   // the count; the key, its flag a byte; since and the box; two cells and their count; the squares' bits
	return bytes;
}

// the bytes of version 16: also without the two loads that wait behind Busy's ferry, which version 17 writes last
std::string BeforeVersion17(std::string bytes) {
	bytes = BeforeVersion18(std::move(bytes));
	bytes.resize(bytes.size() - 7 * sizeof(int32_t));   // a count; the transport, the unit, its load, twice
	return bytes;
}

// the bytes of version 15: also without the one route of a beacon alone and the one dragged beacon of Busy, which version 16 writes last
std::string BeforeVersion16(std::string bytes) {
	bytes = BeforeVersion17(std::move(bytes));
	bytes.resize(bytes.size() - 10 * sizeof(int32_t));   // a count, the transport; a count, the beacon, x, y, z, a count, the transport, its leg
	return bytes;
}

// the bytes of version 14: also without the one ferry spot of Busy, which version 15 writes at the end
std::string BeforeVersion15(std::string bytes) {
	bytes = BeforeVersion16(std::move(bytes));
	bytes.resize(bytes.size() - 6 * sizeof(int32_t));   // the count, the unit, the beacon, x, y, z
	return bytes;
}

// the bytes of version 13: also without fillTurn, which version 14 writes at the end
std::string BeforeVersion14(std::string bytes) {
	bytes = BeforeVersion15(std::move(bytes));
	bytes.resize(bytes.size() - sizeof(int32_t));
	return bytes;
}

// the bytes of versions 11 and 12: also without what version 13 writes at the end (refillTurn, the closed areas, 7 bytes a unit)
std::string BeforeVersion13(std::string bytes, const State& s) {
	bytes = BeforeVersion14(std::move(bytes));
	size_t words = 3;   // refillTurn, lastArea, the area count
	for (const ClosedArea& a : s.areas) words += 2 + a.cells.size();
	bytes.resize(bytes.size() - words * sizeof(int32_t) - static_cast<size_t>(s.units.index.Size()) * 7);
	return bytes;
}

std::string Saved(const State& s) {
	Writer w;
	SaveState(s, w);
	return w.Bytes();
}

RuleSave Handed() {
	RuleSave k;
	k.hasHanded = true;
	k.handed = {2, 3, 1.5f, 0.6f, 1.2f, 5, true};
	k.accepts = {"", "move,stop", "", "guard"};
	k.advance = {0, 0, 24.5f};
	k.transport.resize(3);
	k.transport[2] = {true, {1.5f, 2, 8, -1}};
	k.rings = {{4, {12, 3.5f, -1, true}}, {7, {NO_UNIT, 0, 0, false}}};
	k.taken = true;
	k.paramsStale = false;
	k.guardCheckS = 2;
	k.guardRadius = 40;
	k.track.giveUpS = 6;
	k.track.terrainDeforms = true;
	k.coordinated = {{{true, {{4, 70}, {9, 71}}}, {false, {{5, 12}}}}};
	k.hasState = true;
	return k;
}

std::string Saved(const RuleSave& k) {
	Writer w;
	SaveRule(k, w);
	return w.Bytes();
}

} // namespace

KT1_CASE("ORDS-SAVE-ROUNDTRIP", "a loaded state writes the same bytes, keeps slots and turn order, and goes on as the unbroken one") {
	State a;
	Busy(a);
	const std::string bytes = Saved(a);

	State b;
	Fresh(b);
	Reader r(bytes);
	KT1_CHECK(LoadState(b, r));
	KT1_CHECK(r.Ok() && r.AtEnd());
	KT1_CHECK(Saved(b) == bytes);
	const PatrolPending& job = b.pending[b.SlotOf(3)];   // DS-000245
	KT1_CHECK(job.active && job.kind == CommandKind::Reclaim && job.own == OwnKind::Reclaim && job.param == 1009);
	const RiderOrders& rider = b.riderOrders[0];
	KT1_CHECK(b.ferry[b.SlotOf(12)].helper && b.riderOrders.size() == 1 && rider.unit == 5 && rider.transport == 12 && rider.down);
	KT1_CHECK(rider.orders.size() == 2 && rider.orders[0].command == 10 && (rider.orders[0].params == std::vector<float>{1.5f, 2, 3}));
	const MoveTrack& moved = b.move[b.SlotOf(3)];
	KT1_CHECK(b.areas.size() == 1 && b.areas[0].cells == a.areas[0].cells && moved.area == b.areas[0].id && moved.shape == 2 && moved.offGrid);
	KT1_CHECK(b.wide.areas.size() == 1 && b.wide.areas[0].since == 77 && b.wide.areas[0].cells == a.wide.areas[0].cells);
	KT1_CHECK(b.wide.Holds({4, 3, 5, 12, 20.5f, true}, 3, 3, 8) && !b.wide.Holds({4, 3, 5, 12, 20.5f, true}, 4, 3, 8));
	KT1_CHECK(b.refillTurn == 23 && b.fillTurn == 21 && b.fillSquaresUsed == 17);
	KT1_CHECK(b.ferrySpots.size() == 1 && b.ferrySpots[0].unit == 5 && b.ferrySpots[0].marker == 20 && b.ferrySpots[0].x == 1.5f && b.ferrySpots[0].z == 3);
	const std::vector<FerryHeld>& held = b.ferry[b.SlotOf(12)].held;
	KT1_CHECK(held.size() == 2 && held[0].unit == 5 && held[0].load == 1 && held[1].unit == 20 && held[1].load == 2);
	KT1_CHECK(b.ferry[b.SlotOf(12)].single && b.ferryMoves.size() == 1 && b.ferryMoves[0].marker == 33 && b.ferryMoves[0].x == 4.5f && b.ferryMoves[0].legs[0].leg == -3);
	KT1_CHECK(b.defs[2].escortHalt == a.defs[2].escortHalt && b.defs[2].Has(DefFlag::PointerOnly));
	for (const UnitId u : {3, 5, 9, 12, 20}) KT1_CHECK_EQ(b.SlotOf(u), a.SlotOf(u));
	KT1_CHECK_EQ(b.turn.Size(), a.turn.Size());
	for (int32_t i = 0; i < a.turn.Size(); ++i) KT1_CHECK_EQ(b.turn.At(i), a.turn.At(i));
	KT1_CHECK(b.changes.Near(100, 200, 4, 41) && !b.changes.Near(1900, 1900, 4, 0));
	std::vector<UnitId> near;
	b.structures.Candidates(305, 402, 10, near);
	KT1_CHECK_EQ(near.size(), size_t(2));

	// the same events after the load leave the same state (a leave moves the same slots)
	for (State* s : {&a, &b}) {
		ApplyTrackEvent(*s, Event(TrackEventKind::Leave, 3, 0, 0, 0, 50));
		s->turn.Remove(5);
		s->structures.Remove(12);
		ApplyTrackEvent(*s, Event(TrackEventKind::Fresh, 30, 2, 0, 0, 51));
	}
	KT1_CHECK(Saved(a) == Saved(b));
}

KT1_CASE("ORDS-SAVE-V11", "a version 11 block keeps every order; a waypoint step's count of calls at rest becomes a clock not yet started") {
	State old;
	Busy(old);
	const DenseIndex::Slot slot = old.SlotOf(5);
	WaypointStep& was = old.waypointStep[slot];
	was.active = true;
	was.x = 100;
	was.since = 900;
	was.hasBest = true;
	was.best = 300;
	was.bestAt = 990;
	was.still = 7;                                            // version 11: calls in a row at rest; the layout is the same
	for (const UnitId u : {3, 12, 20}) old.waypointStep[old.SlotOf(u)].still = 0;   // version 11's default
	const std::string bytes = BeforeVersion13(Saved(old), old);

	State now;
	Fresh(now);
	Reader r(bytes);
	KT1_CHECK(LoadState(now, r, 11));
	KT1_CHECK(r.Ok() && r.AtEnd());
	for (const UnitId u : {3, 5, 12, 20}) KT1_CHECK_EQ(now.waypointStep[now.SlotOf(u)].still, NO_STEP);
	const WaypointStep& is = now.waypointStep[now.SlotOf(5)];
	KT1_CHECK(is.active && is.x == 100 && is.since == 900 && is.hasBest && is.best == 300 && is.bestAt == 990);

	KT1_CHECK_EQ(now.refillTurn, NO_STEP);
	KT1_CHECK_EQ(now.fillTurn, NO_STEP);
	KT1_CHECK(now.areas.empty() && now.move[now.SlotOf(3)].area == 0);   // unknown: the next refill is run
	old.ferrySpots.clear();
	NoVersion16(old);
	old.refillTurn = NO_STEP;
	old.fillTurn = NO_STEP;
	old.areas.clear();
	old.lastArea = 0;
	old.move[old.SlotOf(3)].area = 0;
	old.move[old.SlotOf(3)].shape = 0;
	old.move[old.SlotOf(3)].offGrid = false;
	// all the rest is as it was saved
	for (const UnitId u : {3, 5, 12, 20}) old.waypointStep[old.SlotOf(u)].still = NO_STEP;
	KT1_CHECK(Saved(now) == Saved(old));

	// the step goes on: a unit at rest is not done at the first call (step 7 read as a start would end it)
	KT1::Core::Rate::SetStepsPerSecond(30);
	WaypointFacts f;
	f.x = f.orderedX = 100;
	f.ux = 399;
	f.radius = 10;
	f.now = 1000;
	KT1_CHECK(!RunWaypoint(now.waypointStep[now.SlotOf(5)], f, MakeWaypointParams(OrdersConfig{})).finished);

	for (const uint32_t version : {MIN_SAVE_VERSION - 1, SAVE_VERSION + 1}) {
		State other;
		Fresh(other);
		Reader again(bytes);
		KT1_CHECK(!LoadState(other, again, version));
	}
}

KT1_CASE("ORDS-SAVE-V13", "a version 13 block (1232) loads whole; no fill has a turn yet") {
	State old;
	Busy(old);
	const std::string bytes = BeforeVersion14(Saved(old));
	State now;
	Fresh(now);
	Reader r(bytes);
	KT1_CHECK(LoadState(now, r, 13));
	KT1_CHECK(r.Ok() && r.AtEnd());
	KT1_CHECK_EQ(now.fillTurn, NO_STEP);
	KT1_CHECK(now.refillTurn == old.refillTurn && now.areas.size() == 1 && now.move[now.SlotOf(3)].area == old.move[old.SlotOf(3)].area);
	old.fillTurn = NO_STEP;
	old.ferrySpots.clear();
	NoVersion16(old);
	KT1_CHECK(Saved(now) == Saved(old));
	// read as the present version it is a cut chunk
	State cut;
	Fresh(cut);
	Reader again(bytes);
	KT1_CHECK(!LoadState(cut, again, 14));
}

KT1_CASE("ORDS-SAVE-V14", "a version 14 block (1235) loads whole; no rider has an old beacon place") {
	State old;
	Busy(old);
	const std::string bytes = BeforeVersion15(Saved(old));
	State now;
	Fresh(now);
	Reader r(bytes);
	KT1_CHECK(LoadState(now, r, 14));
	KT1_CHECK(r.Ok() && r.AtEnd());
	KT1_CHECK(now.fillTurn == 21 && now.ferrySpots.empty());
	old.ferrySpots.clear();
	NoVersion16(old);
	KT1_CHECK(Saved(now) == Saved(old));
}

KT1_CASE("ORDS-SAVE-V11-CHUNK", "the registry's version gate, with the Orders rule's range, lets a version 11 chunk through to the load and stops version 10") {
	State old;
	Busy(old);
	for (const UnitId u : {3, 5, 12, 20}) old.waypointStep[old.SlotOf(u)].still = 0;
	Writer w;
	SaveRule(Handed(), w);      // the whole chunk, as Turn::Save writes it: the rule's part, then the state
	SaveState(old, w);
	const std::string chunk = BeforeVersion13(w.Bytes(), old);

	State now;
	Fresh(now);
	int calls = 0;
	const auto load = [&](Reader& in, uint32_t version) {
		++calls;
		RuleSave rule;
		return LoadRule(rule, in, DEFS, MAX_UNITS) && rule.hasState && LoadState(now, in, version);
	};
	using KT1::Core::Registry::RestoreChunk;
	KT1_CHECK(!RestoreChunk({{"Orders", 10, chunk}}, "Orders", MIN_SAVE_VERSION, SAVE_VERSION, load).empty());
	KT1_CHECK_EQ(calls, 0);
	KT1_CHECK_EQ(RestoreChunk({{"Orders", 11, chunk}}, "Orders", MIN_SAVE_VERSION, SAVE_VERSION, load), std::string());
	KT1_CHECK_EQ(calls, 1);
	KT1_CHECK_EQ(now.waypointStep[now.SlotOf(5)].still, NO_STEP);
	KT1_CHECK(now.own[now.SlotOf(3)].tag == 77 && now.ferry[now.SlotOf(12)].active && now.riderOrders.size() == 1);
}

KT1_CASE("ORDS-SAVE-REFUSE", "another unit limit, a used state, a cut chunk and a bad enum are refused") {
	State a;
	Busy(a);
	const std::string bytes = Saved(a);

	State fewer;
	Fresh(fewer, MAX_UNITS / 2);
	Reader r1(bytes);
	KT1_CHECK(!LoadState(fewer, r1));

	State used;
	Fresh(used);
	used.Track(1, 1);
	Reader r2(bytes);
	KT1_CHECK(!LoadState(used, r2));

	for (const size_t cut : {bytes.size() / 2, bytes.size() - 1}) {
		State c;
		Fresh(c);
		const std::string part = bytes.substr(0, cut);
		Reader r3(part);
		KT1_CHECK(!LoadState(c, r3) || !r3.Ok());
	}

	State bad;
	Busy(bad);
	bad.fireState[bad.SlotOf(3)] = static_cast<uint8_t>(FireState::Count);
	const std::string badBytes = Saved(bad);
	State c;
	Fresh(c);
	Reader r4(badBytes);
	KT1_CHECK(!LoadState(c, r4));
}

KT1_CASE("ORDS-SAVE-RULE", "the rule's part (what the game handed over) loads back to the same bytes; bad rings and cut chunks are refused") {
	const RuleSave k = Handed();
	const std::string bytes = Saved(k);
	RuleSave back;
	Reader r(bytes);
	KT1_CHECK(LoadRule(back, r, DEFS, MAX_UNITS));
	KT1_CHECK(r.Ok() && r.AtEnd());
	KT1_CHECK(Saved(back) == bytes);
	KT1_CHECK(back.accepts == k.accepts && back.advance == k.advance && back.rings.size() == k.rings.size());

	KT1_CHECK(back.coordinated.size() == 1 && back.coordinated[0].size() == 2 && back.coordinated[0][0].started);
	KT1_CHECK(back.coordinated[0][1].orders == k.coordinated[0][1].orders);

	RuleSave stranger = Handed();
	stranger.coordinated[0][1].orders[0].unit = MAX_UNITS;      // no such unit
	const std::string strangerBytes = Saved(stranger);
	Reader r0(strangerBytes);
	KT1_CHECK(!LoadRule(back, r0, DEFS, MAX_UNITS));

	RuleSave unordered = Handed();
	std::swap(unordered.rings[0], unordered.rings[1]);
	const std::string unorderedBytes = Saved(unordered);
	Reader r1(unorderedBytes);
	KT1_CHECK(!LoadRule(back, r1, DEFS, MAX_UNITS));

	RuleSave manyDefs = Handed();
	manyDefs.advance.assign(DEFS + 2, 0.0f);
	const std::string manyBytes = Saved(manyDefs);
	Reader r2(manyBytes);
	KT1_CHECK(!LoadRule(back, r2, DEFS, MAX_UNITS));

	const std::string part = bytes.substr(0, bytes.size() - 1);
	Reader r3(part);
	KT1_CHECK(!LoadRule(back, r3, DEFS, MAX_UNITS) || !r3.Ok());
}

KT1_CASE("ORD-UPGRADE-FIRE", "an upgrade carries the old structure's fire state; an untracked one carries none") {
	State s;
	Fresh(s);
	s.Track(3, 1);
	KT1_CHECK(CarriedFireState(s, 3) == FireState::Free);     // the default an unset unit reads as
	s.fireState[s.SlotOf(3)] = static_cast<uint8_t>(FireState::Ground);
	KT1_CHECK(CarriedFireState(s, 3) == FireState::Ground);
	s.fireState[s.SlotOf(3)] = static_cast<uint8_t>(FireState::Hold);
	KT1_CHECK(CarriedFireState(s, 3) == FireState::Hold);
	KT1_CHECK(!CarriedFireState(s, 4).has_value());
	s.Forget(3);
	KT1_CHECK(!CarriedFireState(s, 3).has_value());
}

KT1_CASE("ORDS-SAVE-V15", "a version 15 block loads whole; no route is a beacon's alone, no beacon waits to move") {
	State old;
	Busy(old);
	const std::string bytes = BeforeVersion16(Saved(old));
	State now;
	Fresh(now);
	Reader r(bytes);
	KT1_CHECK(LoadState(now, r, 15));
	KT1_CHECK(r.Ok() && r.AtEnd());
	KT1_CHECK(now.ferrySpots.size() == 1 && !now.ferry[now.SlotOf(12)].single && now.ferryMoves.empty());
	NoVersion16(old);
	KT1_CHECK(Saved(now) == Saved(old));
}

KT1_CASE("ORDS-SAVE-V16", "a version 16 block loads whole; no load waits behind a ferry order") {
	State old;
	Busy(old);
	const std::string bytes = BeforeVersion17(Saved(old));
	State now;
	Fresh(now);
	Reader r(bytes);
	KT1_CHECK(LoadState(now, r, 16));
	KT1_CHECK(r.Ok() && r.AtEnd());
	KT1_CHECK(now.ferry[now.SlotOf(12)].single && now.ferry[now.SlotOf(12)].held.empty());
	NoVersion17(old);
	KT1_CHECK(Saved(now) == Saved(old));
}

KT1_CASE("ORDS-SAVE-V17", "a version 17 block loads whole; no ground is known to be wide open") {
	State old;
	Busy(old);
	const std::string bytes = BeforeVersion18(Saved(old));
	State now;
	Fresh(now);
	Reader r(bytes);
	KT1_CHECK(LoadState(now, r, 17));
	KT1_CHECK(r.Ok() && r.AtEnd());
	KT1_CHECK(now.wide.areas.empty() && now.ferry[now.SlotOf(12)].held.size() == 2);
	NoVersion18(old);
	KT1_CHECK(Saved(now) == Saved(old));
}
