/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core tests: a changed unit put in its place inside the icon draw order, against the set a rebuild makes.

#include <cstdint>
#include <vector>

#include "Game/KT1/Core/IconLexicon/IconState.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::IconLexicon;

namespace {

struct World {
	IconConfig config;
	IconParams params;
	IconState state;
	std::vector<IconClass> classes;   // 0: tank, 1: aircraft
	std::vector<Paint> paints{{{0.1f, 0.2f, 0.3f}, false}, {{0.4f, 0.5f, 0.6f}, false}};

	World() {
		for (const bool air: {false, true}) {
			IconDefFacts d;
			d.outline = air ? "intercept" : "land";
			d.canMove = true;
			d.canFly = air;
			classes.push_back(ClassFor(d, config));
		}
		params.force = true;
		state.Init(64, 200);
	}
	IconUnitFacts Own(int id, int def = 0) const {
		IconUnitFacts u;
		u.id = id;
		u.defId = def;
		u.unitSlot = id + 100;
		u.relation = Relation::Self;
		u.inLos = true;
		u.health = u.maxHealth = 10.0f;
		return u;
	}
	IconUnitFacts Enemy(int id, bool inLos, bool inRadar, int def = 0) const {
		IconUnitFacts u = Own(id, def);
		u.relation = Relation::Enemy;
		u.team = 1;
		u.inLos = inLos;
		u.inRadar = inRadar;
		return u;
	}
	void Rebuild(const std::vector<IconUnitFacts>& facts) { RebuildIcons(state, config, params, facts, classes, paints); }
	bool Apply(const IconUnitFacts& u) { return ApplyIcon(state, config, params, u, &classes[u.defId], paints[u.team]); }
	const IconInstance& At(int place) const { return state.instances[place]; }
};

} // namespace

KT1_CASE("ICOSET-INSERT", "with inserts left a unit takes the place a rebuild would give it, for as many as are left") {
	World w;
	for (int id = 1; id <= 6; ++id) IconCreated(w.state, id);
	w.Rebuild({w.Own(1), w.Own(3), w.Own(5), w.Own(6, 1)});
	KT1_CHECK(w.state.order == (std::vector<int32_t>{1, 3, 5, 6}));
	w.state.dirty.clear();
	w.state.inserts = 2;
	KT1_CHECK(w.Apply(w.Own(4)));
	KT1_CHECK(w.state.order == (std::vector<int32_t>{1, 3, 4, 5, 6}));
	KT1_CHECK_EQ(w.At(2).unitSlot, 104.0f);
	KT1_CHECK_EQ(w.At(4).unitSlot, 106.0f);
	bool covered[5] = {};
	for (const auto& r: w.state.dirty) for (int i = r.first; i < r.first + r.count; ++i) covered[i] = true;
	KT1_CHECK(!covered[0] && !covered[1] && covered[2] && covered[3] && covered[4]);
	w.params.hovered = 1;
	KT1_CHECK(w.Apply(w.Own(1)));                     // to the end
	KT1_CHECK(w.state.order == (std::vector<int32_t>{3, 4, 5, 6, 1}));
	KT1_CHECK(!w.Apply(w.Own(2)) && w.state.rebuild);  // none left
}

KT1_CASE("ICOSET-INSERT-SAME", "many changes made in place end in the order and instances of a rebuild") {
	World w;
	constexpr int UNITS = 40;
	std::vector<IconUnitFacts> facts;
	for (int id = 1; id <= UNITS; ++id) {
		IconCreated(w.state, id);
		facts.push_back(w.Own(id, id % 3 == 0 ? 1 : 0));
	}
	w.Rebuild(facts);
	uint32_t seed = 7;
	const auto below = [&seed](uint32_t n) { return static_cast<int>((seed = seed * 1664525u + 1013904223u) >> 8) % static_cast<int>(n); };
	for (int turn = 0; turn < 400; ++turn) {
		w.state.inserts = 4;
		auto& u = facts[below(UNITS)];
		const int hoveredBefore = w.params.hovered;
		switch (below(5)) {
			case 0: u.selected = !u.selected; break;
			case 1: u.carried = !u.carried; break;    // hidden, then back in its place
			case 2: w.params.hovered = u.id; break;
			case 3: w.params.hovered = -1; break;
			default: {                                 // an enemy that goes in and out of sight; its contact is over ground or in the air
				const bool seen = below(2) == 0;
				u = w.Enemy(u.id, seen, true, u.defId);
				u.pos[1] = below(2) == 0 ? 0.0f : 5000.0f;
				break;
			}
		}
		KT1_CHECK(w.Apply(u));
		if (hoveredBefore > 0 && hoveredBefore != u.id) KT1_CHECK(w.Apply(facts[hoveredBefore - 1]));
		KT1_CHECK(!w.state.rebuild);
		World fresh;
		fresh.params = w.params;
		for (int id = 1; id <= UNITS; ++id) IconCreated(fresh.state, id);
		fresh.Rebuild(facts);
		std::vector<int32_t> shown;
		size_t contacts = 0;
		bool same = true;
		for (size_t at = 0; at < w.state.order.size(); ++at) {
			const int32_t id = w.state.order[at];
			const int32_t slot = w.state.units.SlotOf(id);
			same = same && w.state.place[slot] == static_cast<int32_t>(at);
			if (w.state.kind[slot] == static_cast<uint8_t>(IconKind::None)) continue;
			if (shown.size() < fresh.state.instances.size()) {
				const IconInstance& a = w.state.instances[at];
				const IconInstance& b = fresh.state.instances[shown.size()];
				same = same && a.unitSlot == b.unitSlot && a.width == b.width && a.flags == b.flags && a.world[1] == b.world[1];
			}
			shown.push_back(id);
			const bool contact = w.state.kind[slot] == static_cast<uint8_t>(IconKind::Contact);
			same = same && (!contact || (contacts < w.state.contacts.size() && w.state.contacts[contacts] == static_cast<int32_t>(at)));
			contacts += contact;
		}
		KT1_CHECK(same && shown == fresh.state.order && contacts == w.state.contacts.size());
	}
}
