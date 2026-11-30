/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/Intel/IntelMemoryCore.h, engine-free (LUA-FREE H06 part 2): a memory saved and loaded into a fresh one writes the same
// bytes, answers the same versions and goes on as the unbroken one; a cut or repeated chunk is refused and changes nothing.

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

	std::string Saved(const Memory& m) {
		Writer w;
		m.Save(w);
		return w.Bytes();
	}

	// records, a snapshot, a dead record, a marker and watched structures in two armies
	void Busy(Memory& m, World& w) {
		w.Put(5, 1, 100.5f, 200.25f);
		w.Put(8, 1, 7.0f, 9.0f);
		m.Watch(0, 5, true);
		m.Structures(0, ARMY0, w);
		m.OnChange(0, 5, To(Seen::Sight, Seen::Contact), w);
		m.Watch(0, 5, true);
		m.Watch(0, 8, true);
		m.OnChange(1, 9, To(Seen::Sight, Seen::None, true, true, 12), w);
		m.See(1, 3, 4.0f, 5.0f, 2);
		m.Died(1, 3, false);
	}
}

KT1_CASE("INTMEM-SAVE", "save, load: the same bytes and versions, and it goes on as the unbroken memory") {
	World w;
	Memory m;
	Busy(m, w);
	const std::string first = Saved(m);
	Memory loaded;
	Reader in(first);
	KT1_CHECK(loaded.Load(in));
	KT1_CHECK(in.Ok() && in.AtEnd());
	KT1_CHECK(Saved(loaded) == first);
	for (const int a : {0, 1}) {
		KT1_CHECK_EQ(loaded.RecordVersion(a), m.RecordVersion(a));
		KT1_CHECK_EQ(loaded.MarkVersion(a), m.MarkVersion(a));
	}
	const auto* dead = loaded.Records(1);
	KT1_CHECK(dead != nullptr && dead->count(3) == 1 && dead->at(3).dead);
	// on: the watched structure moves, a marker expires, the same in both
	w.units[8].x = 15.0f;
	m.Structures(0, ARMY0, w);
	loaded.Structures(0, ARMY0, w);
	std::vector<Expired> e1, e2;
	m.Expire(100, 60.0f, e1);
	loaded.Expire(100, 60.0f, e2);
	KT1_CHECK_EQ(e1.size(), e2.size());
	KT1_CHECK(Saved(loaded) == Saved(m));
}

KT1_CASE("INTMEM-SAVE-REFUSE", "a chunk cut short is refused and the memory is left as it was") {
	World w;
	Memory m;
	Busy(m, w);
	const std::string bytes = Saved(m);
	Memory other;
	other.See(4, 2, 1.0f, 1.0f, 1);
	const std::string before = Saved(other);
	for (const size_t keep : {bytes.size() - 3, bytes.size() / 2, size_t(2)}) {
		const std::string cut = bytes.substr(0, keep);
		Reader bad(cut);
		KT1_CHECK(!other.Load(bad));
		KT1_CHECK(Saved(other) == before);
	}
}
