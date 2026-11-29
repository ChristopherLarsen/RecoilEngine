/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Intel/IntelMemoryCore.h, engine-free (LUA-FREE S07d): the cases int_coverage's memory and last-known code answered.

#include "../KT1Test.h"

#include <map>
#include <string>
#include <vector>

#include "Game/KT1/Core/Intel/IntelMemoryCore.h"

using namespace KT1::Core::IntelMemory;
using KT1::Core::Registry::Reader;
using KT1::Core::Registry::Writer;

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
	auto c = Sweep(m, w);
	KT1_CHECK_EQ(c.size(), size_t(1));
	KT1_CHECK(!c[0].sure);
	w.units.erase(6);
	KT1_CHECK(Sweep(m, w)[0].sure);
	KT1_CHECK(!Sweep(m, w, false)[0].sure);
	// seeing it again makes a living record
	m.See(0, 6, 2.0f, 2.0f, 7);
	KT1_CHECK(!Of(m, 0, 6)->dead);
}

KT1_CASE("INTMEM-SWEEP", "a gone or now allied unit is a candidate; a slice looks at its ids only") {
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

KT1_CASE("INTMEM-SAVE", "save, load: the same bytes, and a cut chunk is refused") {
	World w;
	w.Put(5, 1, 100.5f, 200.25f);
	Memory m;
	m.Watch(0, 5, true);
	m.Structures(0, ARMY0, w);
	m.OnChange(0, 5, To(Seen::Sight, Seen::Contact), w);
	m.Watch(0, 5, true);
	m.OnChange(1, 9, To(Seen::Sight, Seen::None, true, true, 12), w);
	m.See(1, 3, 4.0f, 5.0f, 2);
	m.Died(1, 3, false);
	Writer first;
	m.Save(first);
	Memory loaded;
	Reader in(first.Bytes());
	KT1_CHECK(loaded.Load(in));
	Writer second;
	loaded.Save(second);
	KT1_CHECK(first.Bytes() == second.Bytes());
	KT1_CHECK(Of(loaded, 1, 3)->dead);
	KT1_CHECK(loaded.RecordVersion(0) != 0);
	const std::string cut = first.Bytes().substr(0, first.Bytes().size() - 3);
	Reader bad(cut);
	KT1_CHECK(!loaded.Load(bad));
	KT1_CHECK(loaded.Records(0) == nullptr);
}
