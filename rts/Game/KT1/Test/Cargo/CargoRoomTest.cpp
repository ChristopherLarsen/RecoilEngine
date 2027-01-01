/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Cargo/CargoRoom, engine-free: spc_cargo.lua's SelectLoad and Full (REQ ORD-009 v2 R1-R3, ORD-011 v3 R1, R2), with the
// roster's room model (the data file's cargo table) and the SF-ORD-11 transport (4 small, 2 medium, 1 large).

#include "../KT1Test.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

#include "Game/KT1/Core/Cargo/CargoRoom.h"
#include "Game/KT1/Core/Cargo/DropSearch.h"
#include "Game/KT1/Core/Pickup/AssistMove.h"

using namespace KT1::Core::Cargo;

namespace {

constexpr int32_t S = 0, M = 1, L = 2;

RoomModel Roster() {
	RoomModel m;
	m.need = {Room{1, 0, 0}, Room{2, 1, 0}, Room{4, 2, 1}};
	m.use = {Room{1, 0.5f, 0.25f}, Room{2, 1, 0.5f}, Room{4, 2, 1}};
	return m;
}

Transport Sf11(std::vector<int32_t> aboard = {}) {
	Transport t;
	t.hasSlots = true;
	t.slots = {4, 2, 1};
	t.aboard = std::move(aboard);
	return t;
}

std::vector<int32_t> Taken(const Transport& t, std::vector<int32_t> sizes) {
	std::vector<int32_t> taken, left;
	SelectLoad(t, sizes, Roster(), taken, left);
	return taken;
}

} // namespace

KT1_CASE("CARGO-SMALLS", "ORD-011 R2: four small units fill the small room; the fifth is left") {
	KT1_CHECK(Taken(Sf11(), {S, S, S, S, S}) == std::vector<int32_t>({0, 1, 2, 3}));
}

KT1_CASE("CARGO-LARGE-FIRST", "a large unit takes all the room: a small one after it is left, in the given order") {
	KT1_CHECK(Taken(Sf11(), {L, S}) == std::vector<int32_t>({0}));
	KT1_CHECK(Taken(Sf11(), {S, L}) == std::vector<int32_t>({0}));   // a small first: the large no longer fits (3 < 4, 1.5 < 2, 0.75 < 1)
}

KT1_CASE("CARGO-LOAD-ORDER", "OR8a, MO10: one pick-up offers its room to the heaviest first, then to the nearest (PARITY: CUnitLoadUnits.cpp:74-125, 399)") {
	const std::vector<float> mass = {115.5f, 0, 350, 4147.2f, 115.5f, 350};
	const std::vector<float> dist2 = {40, 0, 90, 500, 10, 20};
	KT1_CHECK(LoadOrder(mass, dist2) == std::vector<int32_t>({3, 5, 2, 4, 0, 1}));
	KT1_CHECK(LoadOrder(std::vector<float>{7, 7}, std::vector<float>{5, 5}) == std::vector<int32_t>({0, 1}));   // a tie keeps the order
	// by the mass, not the class: a tier 2 shield (42) comes after a tier 1 tank
	KT1_CHECK(LoadOrder(std::vector<float>{42, 115.5f}, std::vector<float>{1, 2}) == std::vector<int32_t>({1, 0}));
}

KT1_CASE("CARGO-MEDIUMS", "two medium units fit by the small room; a third is left") {
	KT1_CHECK(Taken(Sf11(), {M, M, M}) == std::vector<int32_t>({0, 1}));
}

KT1_CASE("CARGO-ABOARD", "the cargo aboard counts: with two small aboard, two more small fit") {
	KT1_CHECK(Taken(Sf11({S, S}), {S, S, S}) == std::vector<int32_t>({0, 1}));
	KT1_CHECK(Taken(Sf11({NO_SIZE}), {S, S, S, S}) == std::vector<int32_t>({0, 1, 2}));   // no class aboard: counted small
}

KT1_CASE("CARGO-NO-CLASS", "a candidate with no carry_class never fits a transport with slots") {
	KT1_CHECK(Taken(Sf11(), {NO_SIZE, S}) == std::vector<int32_t>({1}));
}

KT1_CASE("CARGO-FULL", "full: no size class fits any more") {
	KT1_CHECK(Full(Sf11({S, S, S, S}), Roster()));
	KT1_CHECK(!Full(Sf11({S, S, S}), Roster()));
	KT1_CHECK(Full(Sf11({L}), Roster()));
	KT1_CHECK(!Full(Sf11(), Roster()));
}

KT1_CASE("CARGO-NO-SLOTS", "a transport without slots takes up to its engine capacity, full at it") {
	Transport t;
	t.capacity = 2;
	t.aboard = {S};
	std::vector<int32_t> taken, left;
	const std::vector<int32_t> sizes = {S, M, L};
	SelectLoad(t, sizes, Roster(), taken, left);
	KT1_CHECK(taken == std::vector<int32_t>({0}));
	KT1_CHECK(left == std::vector<int32_t>({1, 2}));
	KT1_CHECK(!Full(t, Roster()));
	t.aboard.push_back(L);
	KT1_CHECK(Full(t, Roster()));
}

namespace {
std::vector<int32_t> Spread(std::vector<Transport> ts, std::vector<LoadUnit> us) { return SpreadLoad(ts, us, Roster()); }
Transport Small2() { Transport t; t.hasSlots = true; t.slots = {2, 1, 0}; return t; }   // 2 small, 1 medium, no large
}

KT1_CASE("CARGO-LOAD-BUTTON", "OR8a: the load button fills the room left in a selected transport and leaves the commander standing") {
	KT1_CHECK(MayLoad(true, true) && MayLoad(true, false) && MayLoad(false, false) && !MayLoad(false, true));
	KT1_CHECK(MayBoard(false, true) && !MayBoard(true, true) && MayBoard(true, false));
	// two small aboard, three more asked: two find room
	KT1_CHECK(Spread({Sf11({S, S})}, {{S, 1}, {S, 2}, {S, 3}}) == std::vector<int32_t>({0, 0, -1}));
}

KT1_CASE("CARGO-ASSIST-RESERVE", "13-076 / 13-077: an assisted move reserves size classes before redirecting walkers") {
	Transport first = Sf11({S, S});
	Transport second = Sf11();
	const auto plan = KT1::Core::Pickup::PairAssist({{1, 255}, {2, 255}}, {5, 6, 7}, [&](int32_t id, int32_t rider) {
		return TakePlace(id == 1 ? first : second, rider == 6 ? L : M, Roster());
	});
	KT1_CHECK(plan.size() == 2);
	KT1_CHECK(plan[0] == std::make_pair(1, 5) && plan[1] == std::make_pair(2, 6));
	KT1_CHECK(Full(first, Roster()) && Full(second, Roster()));
}

KT1_CASE("CARGO-SPREAD-OVERFLOW", "port 11-118: six small units over two SF-ORD-11 transports: four in the first, two in the second") {
	const std::vector<LoadUnit> us(6, LoadUnit{S, 0});
	KT1_CHECK(Spread({Sf11(), Sf11()}, us) == std::vector<int32_t>({0, 0, 0, 0, 1, 1}));
}

KT1_CASE("CARGO-SPREAD-BIG-TRANSPORT-FIRST", "port 11-118: the transport with the most small room is filled first") {
	KT1_CHECK(Spread({Small2(), Sf11()}, {{S, 0}, {S, 0}}) == std::vector<int32_t>({1, 1}));
}

KT1_CASE("CARGO-SPREAD-COMMAND", "13-091: enough small slots for a large unit does not authorize a commander") {
	Transport capable = Sf11();
	capable.carriesCommand = true;
	KT1_CHECK(Spread({Sf11(), capable}, {{L, 0, true}, {L, 1}}) == std::vector<int32_t>({1, 0}));
	KT1_CHECK(Spread({Sf11()}, {{L, 0, true}}) == std::vector<int32_t>({-1}));
}

KT1_CASE("CARGO-SPREAD-LARGE-FIRST", "port 11-118: the large unit goes first even when listed last; the small ones go to the next transport") {
	KT1_CHECK(Spread({Sf11(), Sf11()}, {{S, 0}, {S, 0}, {L, 9}}) == std::vector<int32_t>({1, 1, 0}));
}

KT1_CASE("CARGO-SPREAD-NEAREST", "port 11-118: inside a class the nearest units are taken first; the farthest is left") {
	std::vector<LoadUnit> us = {{S, 50}, {S, 10}, {S, 40}, {S, 20}, {S, 30}};
	KT1_CHECK(Spread({Sf11()}, us) == std::vector<int32_t>({-1, 0, 0, 0, 0}));
}

KT1_CASE("CARGO-SPREAD-NO-CLASS", "port 11-118: a unit with no size class and a large unit no transport can take are left") {
	KT1_CHECK(Spread({Small2()}, {{NO_SIZE, 0}, {L, 0}, {M, 0}}) == std::vector<int32_t>({-1, -1, 0}));
}

KT1_CASE("CARGO-CALL-SELECTED", "port 11-118: selected transports are used and nearby unselected ones are not") {
	const std::vector<Candidate> c = {{1, 0, 0, false, true}, {2, 500, 0, true, false}, {3, 900, 0, true, true}};
	KT1_CHECK(CallTransports(c, 0, 0, 1024) == std::vector<int32_t>({2, 3}));
}

KT1_CASE("CARGO-CALL-NEARBY", "port 11-118: with none selected, idle transports in the radius are called, nearest first") {
	const std::vector<Candidate> c = {{1, 600, 0, false, true}, {2, 100, 0, false, true}, {3, 50, 0, false, false}, {4, 2000, 0, false, true}};
	KT1_CHECK(CallTransports(c, 0, 0, 1024) == std::vector<int32_t>({2, 1}));
}

KT1_CASE("CARGO-CALL-NONE", "port 11-118: nothing selected and nothing idle near: no transports") {
	const std::vector<Candidate> c = {{1, 5000, 0, false, true}};
	KT1_CHECK(CallTransports(c, 0, 0, 1024).empty());
}

KT1_CASE("CARGO-UNLOAD-BATCH", "11-071 a portrait releases one passenger while area and point unloads retain the batch") {
	KT1_CHECK(ExplicitPassenger(true, true, false));
	KT1_CHECK(!ExplicitPassenger(true, true, true));      // generated area child must retain last-in-first-out order
	KT1_CHECK(!ExplicitPassenger(false, true, false));    // area parameter four is the radius
	KT1_CHECK(!ExplicitPassenger(true, false, false));
	KT1_CHECK(!ReleaseBatch(true, true, false));
	KT1_CHECK(ReleaseBatch(true, true, true));
	KT1_CHECK(ReleaseBatch(true, false, false));
	KT1_CHECK(!ReleaseBatch(false, true, true));
}

KT1_CASE("CARGO-UNLOAD-TARGET", "13-084: unload in reverse order unless named, leaving other riders aboard on a stale order") {
	const int32_t aboard[] = {8, 3, 6};
	KT1_CHECK(UnloadTarget(aboard, std::nullopt) == 6);
	KT1_CHECK(UnloadTarget(aboard, 3) == 3);
	KT1_CHECK(!UnloadTarget(aboard, 5));
	KT1_CHECK(!UnloadTarget({}, 3));
}

KT1_CASE("CARGO-UNLOAD-SPOTS", "port 13-084: the spot under the transport first, then the ring of 8 nearest-first, then the ring of 16") {
	const std::vector<Cell> s = UnloadSpots(2);
	KT1_CHECK(s.size() == 25u);
	KT1_CHECK(s[0] == (Cell{0, 0}));
	for (size_t i = 1; i <= 4; ++i) KT1_CHECK(std::abs(s[i].x) + std::abs(s[i].z) == 1);
	for (size_t i = 5; i <= 8; ++i) KT1_CHECK(std::abs(s[i].x) == 1 && std::abs(s[i].z) == 1);
	for (size_t i = 9; i < 25; ++i) KT1_CHECK(std::max(std::abs(s[i].x), std::abs(s[i].z)) == 2);
	KT1_CHECK(UnloadSpots(0).size() == 1u);
}

KT1_CASE("CARGO-DROP-RIDERS", "a batch lets go only the riders that can stand where they hang; the others stay aboard") {
	const std::vector<int32_t> rest = {3, 8, 6};   // 8 hangs over deep water
	KT1_CHECK(RidersToRelease<int32_t>(rest, [](int32_t r) { return r != 8; }) == std::vector<int32_t>({3, 6}));
	KT1_CHECK(RidersToRelease<int32_t>(rest, [](int32_t) { return true; }) == rest);
	KT1_CHECK(RidersToRelease<int32_t>(rest, [](int32_t) { return false; }).empty());
}

KT1_CASE("CARGO-DROP-NEAREST", "an unload where nothing fits goes to the nearest place that does: ring by ring, then nearest the transport") {
	const DropPoint point{1000, 1000}, west{0, 1000};
	const auto free = NearestDrop(point, west, 48, [](DropPoint) { return true; });
	KT1_CHECK(free && free->x == 1000 && free->z == 1000);   // the ordered point itself when it fits
	const auto cliff = NearestDrop(point, west, 48, [](DropPoint p) { return p.x >= 1090 || p.x <= 800; });
	KT1_CHECK(cliff && cliff->x == 1096 && cliff->z == 1000);   // the second ring east, though the transport comes from the west
	const auto both = NearestDrop(point, west, 48, [](DropPoint p) { return p.x >= 1090 || p.x <= 910; });
	KT1_CHECK(both && both->x == 904 && both->z == 1000);       // both sides in one ring: the transport's side
	int32_t asked = 0;
	KT1_CHECK(!NearestDrop(point, west, 48, [&](DropPoint) { ++asked; return false; }));
	KT1_CHECK_EQ(asked, 961);                                  // it gives up: the point and 15 rings
}

KT1_CASE("CARGO-DROP-FALLING", "a load still falling takes its place: the next transport goes to another one") {
	using KT1::Core::Cargo::FallsInto;
	KT1_CHECK(FallsInto({800, 800}, 16, 16, 784, 784, 816, 816));
	KT1_CHECK(FallsInto({820, 800}, 16, 16, 784, 784, 816, 816));    // its centre is outside, its side is not
	KT1_CHECK(!FallsInto({824, 800}, 16, 16, 784, 784, 816, 816));   // side to side
	KT1_CHECK(!FallsInto({800, 840}, 16, 16, 784, 784, 816, 816));
	const DropPoint point{800, 800};
	const auto spot = NearestDrop(point, {0, 800}, 64, [&](DropPoint p) {
		return !FallsInto(point, 16, 16, p.x - 16, p.z - 16, p.x + 16, p.z + 16);
	});
	KT1_CHECK(spot && spot->x == 736 && spot->z == 800);             // the next place, on the transport's side
}

KT1_CASE("CARGO-DROP-TRANSPORT", "MO10a: the drop place suits the transport: its square, its slope of 0.25, water allowed (Unit.cpp:15560-15640)") {
	using KT1::Core::Cargo::TransportFits;
	const DropPoint at{800, 800};
	const auto open = [](float, float, float, float) { return false; };
	const auto flat = [](float, float) { return 20.0f; };
	KT1_CHECK(TransportFits(at, 4, 8, true, flat, open));
	// a slope a tank may stand on (0.5) is too steep for the transport; 0.24 is not
	KT1_CHECK(!TransportFits(at, 4, 8, true, [](float x, float) { return 0.5f * x; }, open));
	KT1_CHECK(TransportFits(at, 4, 8, true, [](float x, float) { return 0.24f * x; }, open));
	// deep water: a transport hovers there whoever is aboard, a giant does not
	const auto sea = [](float, float) { return -120.0f; };
	KT1_CHECK(TransportFits(at, 4, 8, true, sea, open));
	KT1_CHECK(!TransportFits(at, 4, 8, false, sea, open));
	// on land with one corner over the water line: not a land place
	KT1_CHECK(!TransportFits(at, 4, 8, true, [](float x, float) { return x < 790 ? -1.0f : 0.5f; }, open));
	// something stands 20 elmos off the point: inside the 48 of a T2 transport, outside the 32 of a T1 one
	const auto standing = [](float x1, float, float x2, float) { return x1 < 820 && x2 > 820; };
	KT1_CHECK(TransportFits(at, 4, 8, true, flat, standing));
	KT1_CHECK(!TransportFits(at, 6, 8, true, flat, standing));
	// a shore at x 800: a square across it fits neither way, so an order on it goes one step off, to the transport's side
	const auto shore = [](float x, float) { return x < 800 ? -120.0f : 6.0f; };
	const auto place = [&](DropPoint order, DropPoint from) {
		return NearestDrop(order, from, 64, [&](DropPoint p) { return TransportFits(p, 4, 8, shore(order.x, order.z) < 0, shore, open); });
	};
	const auto dry = place({792, 800}, {2000, 800}), wet = place({792, 800}, {0, 800});
	KT1_CHECK(dry && dry->x == 856 && dry->z == 800);
	KT1_CHECK(wet && wet->x == 728 && wet->z == 800);          // ordered on water: it may hover over it
	const auto land = place({808, 800}, {0, 800});
	KT1_CHECK(land && land->x == 872);                         // ordered on land: never out to the water
}

KT1_CASE("CARGO-DROP-ONE-PLACE", "MO10a: the gunship that carries one unit chooses its drop place like the other transports") {
	KT1_CHECK(LetsGoTogether(true, 0, 6));                     // T1-AIR-TRANS-A
	KT1_CHECK(LetsGoTogether(false, 0, 1));                    // T2-AIR-GUN-A: one place, no switch in its definition
	KT1_CHECK(!LetsGoTogether(false, 0, 5));                   // a test transport without the switch keeps the engine's way
	KT1_CHECK(!LetsGoTogether(false, 0, 0));                   // a carrier: no places, only storage
	KT1_CHECK(!LetsGoTogether(true, 1, 7));                    // the design set: one a second
	KT1_CHECK(!LetsGoTogether(false, 1, 1));
	// its side is 1: an order on a cliff 10 squares wide ends beside it, in steps of 2 squares
	const auto open = [](float, float, float, float) { return false; };
	const auto ridge = [](float x, float) { return 6.0f + 2.0f * std::max(0.0f, 40.0f - std::abs(x - 800.0f)); };
	const auto spot = NearestDrop({808, 800}, {0, 800}, 16, [&](DropPoint p) { return TransportFits(p, 1, 8, false, ridge, open); });
	KT1_CHECK(spot && spot->x == 856 && spot->z == 800);   // the third ring; its west side is still on the slope
}

KT1_CASE("CARGO-RESERVE", "port 13-077: units ordered aboard hold their places; one past the room is refused") {
	const int32_t three[] = {S, S, S};
	const int32_t four[] = {S, S, S, S};
	KT1_CHECK(Reserve(Sf11(), three, S, Roster()));          // three ordered, the fourth small fits
	KT1_CHECK(!Reserve(Sf11(), four, S, Roster()));          // four ordered: the fifth is refused
	KT1_CHECK(!Reserve(Sf11({S, S}), std::vector<int32_t>{S, S}, S, Roster()));   // aboard and ordered count together
	KT1_CHECK(Reserve(Sf11(), std::span<const int32_t>{}, L, Roster()));         // none ordered: a large fits
	KT1_CHECK(!Reserve(Sf11(), std::vector<int32_t>{S}, L, Roster()));           // a small ordered first: the large no longer fits
}

namespace {

// a rider hanging under a transport: its size class and where it hangs, off the transport's centre
struct Hanging {
	int32_t id = 0;
	int32_t size = S;
	DropPoint at;
};

// one unload by the engine's own choice of riders (UnloadRiders), all in one step. land(x, z): whether a rider of this size can
// stand there.
struct Drop {
	std::vector<int32_t> down, aboard;
	std::vector<DropPoint> walks;
};
template<class Land> Drop DropAll(const std::vector<Hanging>& load, DropPoint transport, Land&& land) {
	Drop d;
	const auto place = [&](const Hanging& h) { return DropPoint{transport.x + h.at.x, transport.z + h.at.z}; };
	const auto down = [&](const Hanging& h) {
		d.down.push_back(h.id);
		d.walks.push_back(AfterLanding(true, place(h), transport));
	};
	const std::vector<Hanging> rest(load.begin() + 1, load.end());
	for (const Hanging& h : UnloadRiders<Hanging>(load.front(), rest, true, [&](const Hanging& r) { return land(place(r), r.size); })) down(h);
	for (const Hanging& h : load)
		if (std::find(d.down.begin(), d.down.end(), h.id) == d.down.end()) d.aboard.push_back(h.id);
	return d;
}

bool Apart(const std::vector<DropPoint>& at, float gap) {
	for (size_t i = 0; i < at.size(); ++i)
		for (size_t k = 0; k < i; ++k)
			if (std::abs(at[i].x - at[k].x) < gap && std::abs(at[i].z - at[k].z) < gap) return false;
	return true;
}

const std::vector<Hanging> LIGHT = {{11, S, {-16, -16}}, {12, S, {16, -16}}, {13, S, {-16, 16}}, {14, S, {16, 16}}};
const std::vector<Hanging> HEAVY = {{21, L, {0, -32}}, {22, L, {0, 32}}};
const std::vector<Hanging> MIXED = {{31, S, {-16, -32}}, {32, M, {0, 0}}, {33, L, {0, 40}}, {34, S, {16, -32}}};

} // namespace

KT1_CASE("CARGO-DROP-TOGETHER", "a light, a heavy and a mixed load on open ground: everyone down once, in the load's order, each where it hung") {
	const auto open = [](DropPoint, int32_t) { return true; };
	for (const std::vector<Hanging>* load : {&LIGHT, &HEAVY, &MIXED}) {
		const Drop d = DropAll(*load, {500, 500}, open);
		KT1_CHECK(d.aboard.empty() && d.down.size() == load->size());
		for (size_t i = 0; i < load->size(); ++i) {
			KT1_CHECK_EQ(d.down[i], (*load)[i].id);            // its own order, so the same on every machine
			KT1_CHECK(d.walks[i].x == 500 + (*load)[i].at.x && d.walks[i].z == 500 + (*load)[i].at.z);
		}
		KT1_CHECK(Apart(d.walks, 16));                       // nobody is sent onto another's spot
	}
}

KT1_CASE("CARGO-DROP-BLOCKED", "ground too tight for a heavy rider and a structure under a light one: those two stay aboard, the others go") {
	// the structure stands under rider 34; the narrow ground is under rider 33
	const auto land = [](DropPoint p, int32_t size) { return !(p.x > 500 && p.z < 500) && !(size == L && p.z > 520); };
	const Drop d = DropAll(MIXED, {500, 500}, land);
	KT1_CHECK(d.down == std::vector<int32_t>({31, 32}));
	KT1_CHECK(d.aboard == std::vector<int32_t>({33, 34}));
	KT1_CHECK(d.walks.size() == 2);                         // one order each, none for those aboard
}

KT1_CASE("CARGO-DROP-FIRST", "the first rider is asked where it hangs too: a structure under it keeps it aboard, the others go; under all, nobody goes") {
	const auto land = [](DropPoint p, int32_t) { return !(p.x < 500 && p.z < 500); };   // rider 11's corner
	const Drop d = DropAll(LIGHT, {500, 500}, land);
	KT1_CHECK(d.down == std::vector<int32_t>({12, 13, 14}));
	KT1_CHECK(d.aboard == std::vector<int32_t>({11}));
	KT1_CHECK(DropAll(LIGHT, {500, 500}, [](DropPoint, int32_t) { return false; }).down.empty());
	// a transport that lets go one by one was sent to a point clear for that rider
	const auto none = [](int32_t) { return false; };
	KT1_CHECK(UnloadRiders<int32_t>(1, std::vector<int32_t>{2, 3}, false, none) == std::vector<int32_t>({1}));
}

KT1_CASE("CARGO-DROP-SHORE", "at a shore the riders over deep water stay aboard, and the land side goes") {
	const auto shore = [](DropPoint p, int32_t) { return p.x < 510; };
	const Drop d = DropAll(LIGHT, {500, 500}, shore);
	KT1_CHECK(d.down == std::vector<int32_t>({11, 13}));
	KT1_CHECK(d.aboard == std::vector<int32_t>({12, 14}));
	for (const DropPoint& p : d.walks) KT1_CHECK(shore(p, S));   // not sent to a point it may not stand on
}

KT1_CASE("CARGO-DROP-WALK", "a transport that lets go one by one still sends each rider to the ordered point") {
	const DropPoint p = AfterLanding(false, {1, 2}, {3, 4}), q = AfterLanding(true, {1, 2}, {3, 4});
	KT1_CHECK(p.x == 3 && p.z == 4);
	KT1_CHECK(q.x == 1 && q.z == 2);
}
