/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/IconLexicon/GhostBar.h, engine-free: a structure ghost's bar shows the health and build fraction the army's intel
// memory froze at last sight, never the live unit's; the bar rows follow (BarState).

#include "../KT1Test.h"

#include <map>
#include <vector>

#include "Game/KT1/Core/IconLexicon/BarState.h"
#include "Game/KT1/Core/IconLexicon/GhostBar.h"
#include "Game/KT1/Core/Intel/IntelMemoryCore.h"

using namespace KT1::Core::IntelMemory;
namespace UB = KT1::Core::UnitBars;

namespace {
	struct World : Units {
		std::map<int, UnitNow> units;
		UnitNow Unit(int id) const override {
			const auto it = units.find(id);
			return it == units.end() ? UnitNow{} : it->second;
		}
		void Put(int id, float health, float build) {
			UnitNow& u = units[id];
			u = UnitNow{true, false, 1, 1, 7, 100.0f, 200.0f, health, 100.0f};
			u.build = build;
		}
	};

	const std::vector<int> ARMY0{0};

	// army 0 sees enemy structure 5, then loses sight of it: the record's snapshot is taken then
	const Record& SeenThenLost(Memory& m, World& w) {
		m.Watch(0, 5, true);
		m.Structures(0, ARMY0, w);
		m.OnChange(0, 5, Change{Seen::Sight, Seen::None}, w);
		return m.Records(0)->at(5);
	}

	// the rectangles a ghost bar adds (backdrop + fill per row)
	size_t Rects(const UB::GhostBar& g) {
		UB::BarConfig config;
		UB::BarOptions options;
		options.enemyBars = true;
		UB::BarState state;
		UB::BarUnitFacts u;
		u.id = 5;
		u.seen = true;
		u.health = g.health;
		u.maxHealth = g.maxHealth;
		u.ghostBuild = g.build;
		u.screen[0] = 100.0f; u.screen[1] = 100.0f; u.screen[2] = 0.5f;
		u.pxPerElmo = 2.0f;
		UB::AddUnitBars(state, config, options, u);
		return state.instances.size();
	}
}

KT1_CASE("GHOSTBAR-FROZEN", "a ghost shows the health frozen at last sight; later live changes do not show") {
	World w;
	w.Put(5, 60.0f, 1.0f);
	Memory m;
	const Record& r = SeenThenLost(m, w);
	w.units[5].health = 10.0f;   // damaged out of sight
	w.units[5].maxHealth = 400.0f;
	m.Structures(0, ARMY0, w);   // no longer watched: the record keeps what was seen
	const UB::GhostBar g = UB::GhostBarOf(m.Records(0)->at(5), false);
	KT1_CHECK(g.show);
	KT1_CHECK_EQ(g.health, 60.0f);
	KT1_CHECK_EQ(g.maxHealth, 100.0f);
	KT1_CHECK_EQ(r.health, 60.0f);
}

KT1_CASE("GHOSTBAR-FINISHED", "a ghost of a finished structure shows no build row") {
	World w;
	w.Put(5, 100.0f, 1.0f);
	Memory m;
	const UB::GhostBar g = UB::GhostBarOf(SeenThenLost(m, w), false);
	KT1_CHECK(g.show);
	KT1_CHECK(g.build < 0.0f);
	KT1_CHECK_EQ(Rects(g), size_t(2));   // the health row only
}

KT1_CASE("GHOSTBAR-BUILD", "a ghost seen under construction shows the build fraction frozen at last sight") {
	World w;
	w.Put(5, 30.0f, 0.4f);
	Memory m;
	SeenThenLost(m, w);
	w.units[5].build = 0.9f;     // building goes on out of sight
	w.units[5].health = 90.0f;
	m.Structures(0, ARMY0, w);
	const UB::GhostBar g = UB::GhostBarOf(m.Records(0)->at(5), false);
	KT1_CHECK(g.show);
	KT1_CHECK_EQ(g.build, 0.4f);
	KT1_CHECK_EQ(g.health, 30.0f);
	KT1_CHECK_EQ(Rects(g), size_t(4));   // health and build rows
}

KT1_CASE("GHOSTBAR-HIDDEN", "no ghost bar while in sight (the live bar draws) or without a snapshot") {
	World w;
	w.Put(5, 60.0f, 1.0f);
	Memory m;
	KT1_CHECK(!UB::GhostBarOf(SeenThenLost(m, w), true).show);
	Record never;   // seen as a place only: no health was ever held
	never.maxHealth = 100.0f;
	KT1_CHECK(!UB::GhostBarOf(never, false).show);
}
