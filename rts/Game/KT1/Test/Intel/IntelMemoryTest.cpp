/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Intel/IntelMemoryCore.h, engine-free (LUA-FREE S07d): the cases int_coverage's memory and last-known code answered.

#include "../KT1Test.h"

#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/Intel/IntelMemoryCore.h"

using namespace KT1::Core::IntelMemory;

namespace {
	struct World : Units {
		std::map<int, UnitNow> units;
		UnitNow Unit(int id) const override {
			const auto it = units.find(id);
			return it == units.end() ? UnitNow{} : it->second;
		}
		void Put(int id, int ally, float x, float z, int def = 7) {
			units[id] = UnitNow{true, false, ally, ally, def, x, z, 80.0f, 100.0f};
		}
	};

	const std::vector<int> ARMY0{0};

	Change To(Seen before, Seen now, bool track = false, bool markers = false, int frame = 0) {
		return Change{before, now, track, markers, 10.0f, 20.0f, frame};
	}

	const Record* Of(const Memory& m, int a, int u) {
		const auto* r = m.Records(a);
		if (r == nullptr) return nullptr;
		const auto it = r->find(u);
		return it == r->end() ? nullptr : &it->second;
	}

	std::vector<Candidate> Sweep(const Memory& m, const World& w, bool dropDead = true, int mod = 0, int rem = 0) {
		std::vector<Candidate> out;
		m.Sweep(0, ARMY0, mod, rem, dropDead, w, out);
		return out;
	}
}

KT1_CASE("INTMEM-SEEN", "a watched enemy structure is remembered where seen; unchanged it keeps its record") {
	World w;
	w.Put(5, 1, 100.0f, 200.0f);
	Memory m;
	m.Watch(0, 5, true);
	m.Structures(0, ARMY0, w);
	const Record* r = Of(m, 0, 5);
	KT1_CHECK(r != nullptr);
	KT1_CHECK_EQ(r->x, 100.0f);
	KT1_CHECK_EQ(r->def, 7);
	const uint32_t v = m.RecordVersion(0);
	m.Structures(0, ARMY0, w);
	KT1_CHECK_EQ(m.RecordVersion(0), v);
	w.units[5].x = 108.0f;
	m.Structures(0, ARMY0, w);
	KT1_CHECK_EQ(Of(m, 0, 5)->x, 108.0f);
	KT1_CHECK(m.RecordVersion(0) != v);
}

KT1_CASE("INTMEM-OWN", "a group's own, a dying and a gone unit are not remembered") {
	World w;
	w.Put(5, 0, 1.0f, 1.0f);
	w.Put(6, 1, 2.0f, 2.0f);
	w.units[6].dead = true;
	Memory m;
	for (const int u : {5, 6, 9}) m.Watch(0, u, true);
	m.Structures(0, ARMY0, w);
	KT1_CHECK(Of(m, 0, 5) == nullptr);
	KT1_CHECK(Of(m, 0, 6) == nullptr);
	KT1_CHECK(Of(m, 0, 9) == nullptr);
	// 9 was dropped from the watched set: it does not return by appearing
	w.Put(9, 1, 3.0f, 3.0f);
	m.Structures(0, ARMY0, w);
	KT1_CHECK(Of(m, 0, 9) == nullptr);
}

KT1_CASE("INTMEM-LOST", "out of sight the record keeps owner and health as last seen and is watched no more") {
	World w;
	w.Put(5, 1, 100.0f, 200.0f);
	Memory m;
	m.Watch(0, 5, true);
	m.Structures(0, ARMY0, w);
	KT1_CHECK(!Of(m, 0, 5)->snapshot);
	m.OnChange(0, 5, To(Seen::Sight, Seen::None), w);
	w.units[5].health = 3.0f;
	w.units[5].x = 900.0f;
	m.Structures(0, ARMY0, w);
	const Record* r = Of(m, 0, 5);
	KT1_CHECK(r->snapshot);
	KT1_CHECK_EQ(r->team, 1);
	KT1_CHECK_EQ(r->health, 80.0f);
	KT1_CHECK_EQ(r->x, 100.0f);
}

KT1_CASE("INTMEM-RESEEN", "a structure re-seen unchanged keeps its record; losing sight again takes the snapshot anew") {
	World w;
	w.Put(5, 1, 100.0f, 200.0f);
	Memory m;
	m.Watch(0, 5, true);
	m.Structures(0, ARMY0, w);
	m.OnChange(0, 5, To(Seen::Sight, Seen::None), w);
	KT1_CHECK_EQ(Of(m, 0, 5)->team, 1);
	// seen again in the same place: captured and damaged while in sight
	m.Watch(0, 5, true);
	w.units[5].team = 2;
	w.units[5].health = 30.0f;
	m.Structures(0, ARMY0, w);
	m.OnChange(0, 5, To(Seen::Sight, Seen::None), w);
	const Record* r = Of(m, 0, 5);
	KT1_CHECK(r->snapshot);
	KT1_CHECK_EQ(r->team, 2);
	KT1_CHECK_EQ(r->health, 30.0f);
}

KT1_CASE("INTMEM-ANONYMOUS", "12-037/045: radar alone cannot seed an identified structure record or refresh a sight snapshot") {
	World w;
	w.Put(5, 1, 100, 200);
	Memory m;
	m.Watch(0, 5, Seen::Contact, false);
	m.Structures(0, ARMY0, w);
	KT1_CHECK(Of(m, 0, 5) == nullptr);
	std::vector<Copied> copies;
	m.Union(2, 0, copies);
	KT1_CHECK(copies.empty());
	m.Watch(0, 5, Seen::Sight, false);
	m.Structures(0, ARMY0, w);
	m.OnChange(0, 5, To(Seen::Sight, Seen::Contact), w);
	m.Watch(0, 5, Seen::Contact, false);
	w.units[5].x = 300;
	w.units[5].def = 9;
	w.units[5].health = 10;
	m.Structures(0, ARMY0, w);
	const auto* remembered = Of(m, 0, 5);
	KT1_CHECK(remembered && remembered->snapshot && remembered->def == 7 && remembered->x == 100 && remembered->health == 80);
	m.Union(2, 0, copies);
	KT1_CHECK_EQ(copies.size(), size_t(1));
}

KT1_CASE("INTMEM-SUPPRESS", "Never suppresses a structure and mobile markers for just one observer") {
	World w;
	Memory m;
	w.Put(5, 1, 100, 200);
	KT1_CHECK(m.Reveal(0, 5, w) && m.Reveal(2, 5, w));
	m.Watch(0, 5, true);
	m.OnChange(0, 7, To(Seen::Contact, Seen::None, true, true), w);
	m.Suppress(0, 5);
	m.Suppress(0, 7);
	m.Structures(0, ARMY0, w);
	KT1_CHECK(Of(m, 0, 5) == nullptr && Of(m, 2, 5) != nullptr);
	KT1_CHECK(m.Marks(0) && m.Marks(0)->empty());
	m.Died(2, 5, false);
	m.Suppress(2, 5);
	KT1_CHECK(Of(m, 2, 5) && Of(m, 2, 5)->dead);
}

KT1_CASE("INTMEM-REVEAL", "civilian reveal seeds a one-time snapshot without giving persistent sight") {
	World w;
	Memory m;
	KT1_CHECK(!m.Reveal(0, 5, w));
	w.Put(5, 1, 100, 200);
	KT1_CHECK(m.Reveal(0, 5, w));
	w.units[5].x = 500;
	w.units[5].health = 10;
	m.Structures(0, ARMY0, w);
	const Record* r = Of(m, 0, 5);
	KT1_CHECK(r && r->snapshot && !r->dead && r->x == 100 && r->z == 200 && r->def == 7);
	KT1_CHECK(r && r->team == 1 && r->health == 80 && r->maxHealth == 100);
	w.units[5].dead = true;
	KT1_CHECK(!m.Reveal(2, 5, w));
	KT1_CHECK(Of(m, 2, 5) == nullptr);
}

KT1_CASE("INTMEM-REUSED", "a replacement leaving sight cannot change a previous structure's ghost") {
	World w;
	Memory m;
	w.Put(5, 1, 100, 200);
	KT1_CHECK(m.Reveal(0, 5, w));
	m.Died(0, 5, false);
	const uint32_t version = m.RecordVersion(0);
	w.Put(5, 2, 300, 400, 9);
	w.units[5].health = 10;
	m.OnChange(0, 5, To(Seen::Sight, Seen::None, true), w);
	const Record* r = Of(m, 0, 5);
	KT1_CHECK(r && r->dead && r->team == 1 && r->health == 80);
	KT1_CHECK_EQ(m.RecordVersion(0), version);
	const auto retain = Sweep(m, w, false);
	const auto retire = Sweep(m, w, true);
	KT1_CHECK(retain.size() == 1 && !retain[0].sure);
	KT1_CHECK(retire.size() == 1 && retire[0].sure);
	w.units[5].def = 7;
	const auto sameType = Sweep(m, w, true);
	KT1_CHECK(sameType.size() == 1 && sameType[0].sure);
	m.Watch(0, 5, Seen::Sight, false);
	std::vector<int> replaced;
	m.Structures(0, ARMY0, w, &replaced);
	m.Structures(0, ARMY0, w, &replaced);
	KT1_CHECK(replaced.size() == 1 && replaced[0] == 5);
	const Record* current = Of(m, 0, 5);
	KT1_CHECK(current && !current->dead && current->x == 300);
}

KT1_CASE("INTMEM-DIED", "destroyed in sight the record goes; out of sight it is marked dead and swept once the unit is gone") {
	World w;
	w.Put(5, 1, 1.0f, 1.0f);
	w.Put(6, 1, 2.0f, 2.0f);
	Memory m;
	m.See(0, 5, 1.0f, 1.0f, 7);
	m.See(0, 6, 2.0f, 2.0f, 7);
	m.Died(0, 5, true);
	m.Died(0, 6, false);
	KT1_CHECK(Of(m, 0, 5) == nullptr);
	KT1_CHECK(Of(m, 0, 6)->dead);
	// still listed while its death runs: a candidate, not a sure drop
	w.units[6].dead = true;
	auto c = Sweep(m, w);
	KT1_CHECK_EQ(c.size(), size_t(1));
	KT1_CHECK(!c[0].sure);
	w.units.erase(6);
	KT1_CHECK(Sweep(m, w)[0].sure);
	KT1_CHECK(!Sweep(m, w, false)[0].sure);
	// A new allied unit at a distant point can reuse the dead structure's id.
	w.Put(6, 0, 500.0f, 500.0f);
	const auto reused = Sweep(m, w, false);
	KT1_CHECK(reused.size() == 1 && !reused[0].sure && reused[0].x == 2.0f);
	m.Died(0, 6, true);   // observing the replacement's death cannot confirm the old location either
	KT1_CHECK(Of(m, 0, 6) != nullptr && Of(m, 0, 6)->dead);
	// seeing it again makes a living record
	m.See(0, 6, 2.0f, 2.0f, 7);
	KT1_CHECK(!Of(m, 0, 6)->dead);
}

KT1_CASE("INTMEM-SWEEP", "a gone or now allied unit is a candidate (allied: sure); a slice looks at its ids only") {
	World w;
	w.Put(4, 1, 1.0f, 1.0f);
	w.Put(5, 0, 2.0f, 2.0f);
	Memory m;
	m.See(0, 4, 1.0f, 1.0f, 7);
	m.See(0, 5, 2.0f, 2.0f, 7);
	m.See(0, 6, 3.0f, 3.0f, 7);
	auto c = Sweep(m, w);
	KT1_CHECK_EQ(c.size(), size_t(2));
	KT1_CHECK_EQ(c[0].unit, 5);
	KT1_CHECK(c[0].sure);   // 02-059: now allied = retired at once
	KT1_CHECK_EQ(c[1].unit, 6);
	KT1_CHECK(!c[1].sure);
	c = Sweep(m, w, true, 3, 0);
	KT1_CHECK_EQ(c.size(), size_t(1));
	KT1_CHECK_EQ(c[0].unit, 6);
	m.Drop(0, 6);
	KT1_CHECK(Of(m, 0, 6) == nullptr);
}

KT1_CASE("INTMEM-UNION", "allies take the records they lack, in id order") {
	Memory m;
	m.See(0, 5, 1.0f, 1.0f, 7);
	m.See(1, 5, 9.0f, 9.0f, 8);
	m.See(1, 8, 2.0f, 2.0f, 7);
	m.See(1, 3, 3.0f, 3.0f, 7);
	m.Died(1, 3, false);
	std::vector<Copied> out;
	m.Union(0, 1, out);
	KT1_CHECK_EQ(out.size(), size_t(2));
	KT1_CHECK_EQ(out[0].unit, 3);
	KT1_CHECK(out[0].dead);
	KT1_CHECK_EQ(out[1].unit, 8);
	KT1_CHECK_EQ(Of(m, 0, 5)->x, 1.0f);
	out.clear();
	m.Union(2, 1, out);                    // an army with no state yet
	KT1_CHECK_EQ(out.size(), size_t(3));
}

KT1_CASE("INTMEM-MARKS", "a mobile unit lost to all detection leaves a marker that detection or time removes") {
	World w;
	Memory m;
	KT1_CHECK(m.OnChange(0, 5, To(Seen::Nothing, Seen::None, true, true), w) == MarkChange::None);
	KT1_CHECK(m.OnChange(0, 5, To(Seen::Sight, Seen::None, true, false), w) == MarkChange::None);
	KT1_CHECK(m.OnChange(0, 5, To(Seen::Contact, Seen::None, true, true, 30), w) == MarkChange::Set);
	KT1_CHECK(m.OnChange(0, 5, To(Seen::None, Seen::Contact, true, true), w) == MarkChange::Dropped);
	KT1_CHECK(m.OnChange(0, 5, To(Seen::Contact, Seen::None, false, true), w) == MarkChange::None);
	m.OnChange(0, 6, To(Seen::Sight, Seen::None, true, true, 30), w);
	std::vector<Expired> gone;
	m.Expire(89, 60.0f, gone);
	KT1_CHECK(gone.empty());
	m.Expire(90, 60.0f, gone);
	KT1_CHECK_EQ(gone.size(), size_t(1));
	KT1_CHECK_EQ(gone[0].unit, 6);
}

KT1_CASE("INTMEM-GIVEN", "a given unit is watched by no army until seen again") {
	World w;
	w.Put(5, 1, 1.0f, 1.0f);
	Memory m;
	m.Watch(0, 5, true);
	m.Unwatch(5);
	m.Structures(0, ARMY0, w);
	KT1_CHECK(Of(m, 0, 5) == nullptr);
}
