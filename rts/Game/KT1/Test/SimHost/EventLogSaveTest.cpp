/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 SimHost core cases (LUA-FREE H06 part 2): events raised but not taken at a save come back after a load, in raise
// order and with each reader's position; another reader set is refused.

#include "Game/KT1/Core/SimHost/SimEventLog.h"
#include "Game/KT1/Test/KT1Test.h"

namespace {

using namespace KT1::Core::SimHost;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

Event Ev(EventType t, int id, float value) {
	Event e;
	e.type = t;
	e.id = id;
	e.value = value;
	return e;
}

// two readers as two systems' Start registers them
void Readers(SplitEventLog& log) {
	log.AddReader(MaskOf(EventType::UnitCreated) | MaskOf(EventType::UnitDamaged), false);
	log.AddReader(MaskOf(EventType::UnitDamaged), true);
}

} // namespace

KT1_CASE("SIMEV-SAVE-PENDING", "events not yet taken at a save are taken after the load, the same events in the same order") {
	SplitEventLog a;
	Readers(a);
	a.Push(Ev(EventType::UnitCreated, 5, 0), false);
	a.Push(Ev(EventType::UnitDamaged, 5, 12.5f), false);
	a.Take(0);                                  // the first reader took both; the second has not
	a.Take(1);
	a.Compact();                                // what both took is dropped: positions move down
	a.Push(Ev(EventType::UnitDamaged, 7, 2), false);
	a.Take(0);
	a.Push(Ev(EventType::UnitDamaged, 9, 3), true);
	Writer w;
	a.Save(w);

	SplitEventLog b;
	Readers(b);
	Reader r(w.Bytes());
	KT1_CHECK(b.Load(r) && r.AtEnd());
	KT1_CHECK_EQ(b.HeldAll(), a.HeldAll());
	for (const int handle : {0, 1}) {
		const EventBatch x = a.Take(handle), y = b.Take(handle);
		KT1_CHECK_EQ(x.Size(EventType::UnitDamaged), y.Size(EventType::UnitDamaged));
		KT1_CHECK_EQ(x.Size(EventType::UnitCreated), y.Size(EventType::UnitCreated));
		for (size_t i = 0; i < x.Size(EventType::UnitDamaged) && i < y.Size(EventType::UnitDamaged); ++i) {
			KT1_CHECK(x.At(EventType::UnitDamaged, i).seq == y.At(EventType::UnitDamaged, i).seq);
			KT1_CHECK(x.At(EventType::UnitDamaged, i).value == y.At(EventType::UnitDamaged, i).value);
			KT1_CHECK(x.At(EventType::UnitDamaged, i).pos[0] == y.At(EventType::UnitDamaged, i).pos[0]);
		}
	}
	a.Push(Ev(EventType::UnitCreated, 11, 0), false);
	b.Push(Ev(EventType::UnitCreated, 11, 0), false);
	KT1_CHECK(a.Take(0).At(EventType::UnitCreated, 0).seq == b.Take(0).At(EventType::UnitCreated, 0).seq);
}

KT1_CASE("SIMEV-SAVE-READERS", "a load into another reader set is refused") {
	SplitEventLog a;
	Readers(a);
	a.Push(Ev(EventType::UnitDamaged, 5, 1), false);
	Writer w;
	a.Save(w);
	SplitEventLog fewer;
	fewer.AddReader(MaskOf(EventType::UnitDamaged), true);
	Reader r1(w.Bytes());
	KT1_CHECK(!fewer.Load(r1));
	SplitEventLog other;
	other.AddReader(MaskOf(EventType::UnitIdle), false);
	other.AddReader(MaskOf(EventType::UnitDamaged), true);
	Reader r2(w.Bytes());
	KT1_CHECK(!other.Load(r2));
}

KT1_CASE("SIMEV-SAVE-MANY", "a log holding many events of the last type loads (the per-event size check matches what Save writes)") {
	const EventType last = static_cast<EventType>(EVENT_TYPES - 1);
	SplitEventLog a;
	a.AddReader(MaskOf(last), false);
	a.AddReader(MaskOf(last), true);
	for (int i = 0; i < 40; ++i) { a.Push(Ev(last, i, float(i)), false); a.Push(Ev(last, 100 + i, float(i)), true); }
	Writer w;
	a.Save(w);
	SplitEventLog b;
	b.AddReader(MaskOf(last), false);
	b.AddReader(MaskOf(last), true);
	Reader r(w.Bytes());
	KT1_CHECK(b.Load(r) && r.AtEnd());
	KT1_CHECK_EQ(b.HeldAll(), a.HeldAll());
}
