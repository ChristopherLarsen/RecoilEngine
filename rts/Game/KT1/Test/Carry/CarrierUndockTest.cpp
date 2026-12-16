/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Carry carrier-undock cases (11-046): the fuel and health gate of CUnitRefuel.cpp, the books a docked aircraft leaves,
// and the marker that tells a Dock on a carrier from a load order, in Core.

#include "Game/KT1/Core/Carry/CarryState.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {
using namespace KT1::Core::Carry;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

void ReleaseMarked(State& s, int32_t carrier) {   // what the rule's walk does: only a marked stored aircraft is released
	const auto it = s.stored.find(carrier);
	if (it == s.stored.end()) return;
	const std::vector<int32_t> list = it->second;
	for (const int32_t a : list)
		if (s.dockOrdered.count(a) != 0) s.Undock(carrier, a);
}
}

KT1_CASE("CARRY-UNDOCK-READY", "undock needs fuel strictly past 0.992 and full health, not 0.98, 0.992 or hurt (11-046)") {
	KT1_CHECK(!ReadyToUndock(0.98f, 100, 100));
	KT1_CHECK(ReadyToUndock(0.995f, 100, 100));
	KT1_CHECK(!ReadyToUndock(0.995f, 99, 100));
	KT1_CHECK(!ReadyToUndock(0.992f, 100, 100));
}

KT1_CASE("CARRY-UNDOCK-BOOKS", "Undock takes the aircraft out of stored, carrierOf and the marker; the empty list goes (11-046)") {
	State s;
	s.defs.resize(2);
	s.defs[1].storage = 3.0f;
	s.stored[5] = {10, 11};
	s.carrierOf = {{10, 5}, {11, 5}};
	s.dockOrdered = {10, 11};
	s.Undock(5, 10);
	KT1_CHECK(s.StoredCount(5) == 1 && s.stored.at(5).front() == 11);
	KT1_CHECK(s.carrierOf.count(10) == 0 && s.dockOrdered.count(10) == 0);
	s.Undock(5, 11);
	KT1_CHECK(s.stored.count(5) == 0);
	KT1_CHECK(s.carrierOf.count(11) == 0 && s.dockOrdered.empty());
	KT1_CHECK(s.FreePlaces(5, 1) == 3.0f);
}

KT1_CASE("CARRY-UNDOCK-MARK", "only a marked aircraft is released, an unmarked load stays, and a save keeps the marker (11-046)") {
	State s;
	s.defs.resize(2);
	s.defs[1].storage = 2.0f;
	s.stored[5] = {10, 11};
	s.carrierOf = {{10, 5}, {11, 5}};
	s.dockOrdered = {11};   // 11 docked here, 10 was loaded
	Writer w;
	Save(s, w);
	Reader r(w.Bytes());
	State t;
	KT1_CHECK(Load(t, 100, r) && r.AtEnd());
	KT1_CHECK(t.dockOrdered == std::set<int32_t>{11});
	ReleaseMarked(t, 5);
	KT1_CHECK(t.StoredCount(5) == 1 && t.stored.at(5).front() == 10);   // the unmarked load is still aboard
	KT1_CHECK(t.carrierOf.count(10) != 0 && t.dockOrdered.empty());
}

KT1_CASE("CARRY-RESERVED-BAYS", "13-073 / 13-078: stored and inbound aircraft take bays until cancellation, loss or launch") {
	State s;
	s.defs.resize(2);
	s.defs[1].storage = 3.0f;
	s.stored[5] = {10};
	s.carrierOf[10] = 5;
	s.pending[5] = {11, 12};
	s.dockOrdered = {11, 12};
	KT1_CHECK(s.FreePlaces(5, 1) == 2.0f && s.UnreservedPlaces(5, 1) == 0.0f);
	s.CancelArrival(11);
	KT1_CHECK(s.UnreservedPlaces(5, 1) == 1.0f && !s.dockOrdered.count(11));
	KT1_CHECK(s.pending.at(5) == std::vector<int32_t>{12} && s.dockOrdered.count(12));
	s.ForgetCargo(12);
	KT1_CHECK(s.pending.empty() && s.dockOrdered.empty() && s.UnreservedPlaces(5, 1) == 2.0f);
	s.Undock(5, 10);
	KT1_CHECK(s.UnreservedPlaces(5, 1) == 3.0f);
}

KT1_CASE("CARRY-DOCK-REDIRECT", "one aircraft has a single pad queue or carrier reservation through redirects and cancellations") {
	State s;
	s.defs.resize(2);
	s.defs[1].storage = 1;
	KT1_CHECK(s.QueueArrival(5, 10, false, true));
	KT1_CHECK(!s.QueueArrival(5, 10, false, true));
	KT1_CHECK(s.waiting.at(5).size() == 1 && s.Destination(10) == 5);
	KT1_CHECK(s.QueueArrival(6, 10, true, true));
	KT1_CHECK(s.waiting.empty() && s.UnreservedPlaces(6, 1) == 0 && s.dockOrdered.count(10));
	KT1_CHECK(!s.QueueArrival(6, 10, true, true));
	KT1_CHECK(s.QueueArrival(7, 10, true, false));
	KT1_CHECK(!s.dockOrdered.count(10) && s.UnreservedPlaces(6, 1) == 1 && s.Destination(10) == 7);
	s.CancelArrival(10);
	KT1_CHECK(s.pending.empty() && s.Destination(10) < 0);
	s.padOf[10] = 5;
	KT1_CHECK(!s.QueueArrival(6, 10, true, true));
	KT1_CHECK(s.Destination(10) == 5 && s.pending.empty());
	KT1_CHECK(!s.QueueArrival(6, 6, true, false));
}

KT1_CASE("CARRY-REPAIR-RELEASE", "release and carrier loss cancel only the aircraft's own pending repair grants") {
	State s;
	s.stored[5] = {10, 11};
	s.carrierOf = {{10, 5}, {11, 5}};
	for (int a : {10, 11}) {
		s.asks[a] = {a, 30, 1, 100};
		s.Asked(a, 1);
	}
	s.Undock(6, 10);   // stale request from a different carrier
	KT1_CHECK(s.Destination(10) == 5 && s.asks.size() == 2);
	s.Undock(5, 10);
	KT1_CHECK(s.Destination(10) < 0 && !s.repPend.count(10) && !s.asks.count(10));
	KT1_CHECK(s.asks.count(11) && s.repPend.at(11) == 1);
	s.ForgetCargo(5);
	KT1_CHECK(s.repPend.empty() && s.asks.empty() && s.carrierOf.empty());
	s.repairDue.insert(10);
	s.extraDue.insert(10);
	s.CancelRepair(10);
	KT1_CHECK(s.repairDue.empty() && s.extraDue.empty());
}

KT1_CASE("CARRY-UNDOCK-STALE", "a destroyed carrier's inbound and stored aircraft leave their Dock markers with its lists (11-046)") {
	State s;
	s.defs.resize(2);
	s.defs[1].storage = 2.0f;
	s.stored[5] = {11};
	s.carrierOf = {{11, 5}};
	s.pending[5] = {10};
	s.dockOrdered = {10, 11};
	s.ForgetCargo(5);
	KT1_CHECK(s.stored.count(5) == 0 && s.pending.count(5) == 0);
	KT1_CHECK(s.carrierOf.empty() && s.dockOrdered.empty());
}
