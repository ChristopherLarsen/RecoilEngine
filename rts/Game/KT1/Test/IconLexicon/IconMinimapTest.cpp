/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core tests: the minimap's unit layer (LUA-FREE D02, parity I-13).

#include <cstring>
#include <vector>

#include "Game/KT1/Core/IconLexicon/IconMinimapState.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::IconLexicon;

namespace {

struct Map {
	IconConfig config;
	IconState icons;
	MinimapState state;
	std::vector<IconClass> classes{4};   // mobile, commander, fake, factory
	std::vector<Paint> paints{{{0.1f, 0.2f, 0.3f}, false}, {{0.4f, 0.5f, 0.6f}, true}};

	explicit Map(int limit = 8) {
		classes[0].shape = Shape::Diamond;
		classes[0].canMove = true;
		classes[0].switchZoom = 128.0f;
		classes[1].shape = Shape::Circle;
		classes[1].command = true;
		classes[1].canMove = true;
		classes[2].fake = true;
		classes[3].shape = Shape::Rect;
		classes[3].bars = 3;
		icons.Init(64, limit);
		state.Init(limit);
	}
	IconUnitFacts Own(int id, int def = 0) const {
		IconUnitFacts u;
		u.id = id;
		u.defId = def;
		u.unitSlot = id + 100;
		u.relation = Relation::Self;
		u.inLos = true;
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
	void Build(const std::vector<IconUnitFacts>& facts, float scale = 1.0f) {
		BuildMinimap(state, config, icons, facts, classes, paints, scale);
	}
};

} // namespace

KT1_CASE("ICOMM-SILHOUETTE", "full icons use world geometry, selection and the current scale even without atlas cells") {
	Map m;
	IconUnitFacts tank = m.Own(1);
	tank.selected = true;
	const std::vector<IconUnitFacts> units{tank, m.Own(2, 1), m.Enemy(3, true, true, 3)};
	for (const float step: m.config.sizes.steps) {
		m.Build(units, step);
		KT1_CHECK_EQ(m.state.instances.size(), units.size());
		if (m.state.instances.size() != units.size()) return;
		IconParams params;
		params.scale = MinimapScale(m.config.sizes, step);
		for (size_t i = 0; i < units.size(); ++i) {
			const IconUnitFacts& u = units[i];
			IconInstance world;
			KT1_CHECK(MakeInstance(m.config, params, &m.classes[u.defId], u, m.paints[u.team], IconKind::Full, world));
			KT1_CHECK(std::memcmp(&world, &m.state.instances[i], sizeof(world)) == 0);
		}
		KT1_CHECK((static_cast<int>(m.state.instances[0].flags) & SHADE_SELECTED) != 0);
		KT1_CHECK_EQ(m.state.instances[2].colour[0], m.paints[1].colour.r);
	}
	m.Build({m.Own(1)}, 1.25f);
	KT1_CHECK_EQ(m.state.instances.size(), size_t(1));
	if (m.state.instances.empty()) return;
	KT1_CHECK_EQ(m.state.instances[0].scale, MinimapScale(m.config.sizes, 1.2f));
	KT1_CHECK((static_cast<int>(m.state.instances[0].flags) & SHADE_SELECTED) == 0);
}

KT1_CASE("ICOMM-CONTACT", "unidentified returns use world contact geometry at the latest reported point, then clear") {
	Map m;
	IconUnitFacts ground = m.Enemy(1, false, true, -1);
	ground.pos[0] = 250.0f, ground.pos[1] = 5.0f, ground.pos[2] = 500.0f;
	IconUnitFacts air = m.Enemy(2, false, true, -1);
	air.pos[1] = 200.0f;
	m.Build({ground, air, m.Enemy(3, false, false), m.Own(4, 2)}, 2.0f);
	KT1_CHECK_EQ(m.state.instances.size(), size_t(2));
	KT1_CHECK_EQ(m.state.contacts.size(), size_t(2));
	if (m.state.instances.size() != 2) return;
	IconParams params;
	params.scale = MinimapScale(m.config.sizes, 1.2f);
	IconInstance world;
	KT1_CHECK(MakeInstance(m.config, params, nullptr, ground, {}, IconKind::Contact, world));
	KT1_CHECK(std::memcmp(&world, &m.state.instances[0], sizeof(world)) == 0);
	KT1_CHECK(m.state.instances[1].shape != world.shape);
	ground.pos[0] = 125.0f;
	air.inRadar = false;
	m.Build({ground, air}, 1.0f);
	KT1_CHECK_EQ(m.state.contacts.size(), size_t(1));
	KT1_CHECK_EQ(m.state.instances.size(), size_t(1));
	if (m.state.instances.empty()) return;
	KT1_CHECK_EQ(m.state.instances[0].world[0], 125.0f);
	KT1_CHECK_EQ(m.state.instances[0].scale, 1.5f);
	ground.defId = 1;
	ground.seenBefore = true;
	m.Build({ground});
	KT1_CHECK(m.state.contacts.empty());
	KT1_CHECK_EQ(m.state.instances.size(), size_t(1));
	if (m.state.instances.empty()) return;
	KT1_CHECK_EQ(m.state.instances[0].world[3], 0.0f);
	KT1_CHECK_EQ(m.state.instances[0].shape, static_cast<float>(m.classes[1].shape));
	ground.inRadar = false;
	m.Build({ground});
	KT1_CHECK(m.state.instances.empty() && m.state.contacts.empty());
}

KT1_CASE("ICOMM-VIEW", "the projection follows map zoom, rotation and resize without clamping offscreen centres") {
	MinimapView view{100.0f, 200.0f};
	const float point[4] = {256.0f, 300.0f, 512.0f, 1.0f};
	float x, y;
	const auto check = [&](int turns, float wantX, float wantY) {
		view.SetMap(1024.0f, 2048.0f, turns, 1.0f, 0.5f, 0.5f);
		view.Point(point, x, y);
		KT1_CHECK_EQ(x, wantX);
		KT1_CHECK_EQ(y, wantY);
	};
	check(0, 25.0f, 150.0f);
	check(1, 25.0f, 50.0f);
	check(2, 75.0f, 50.0f);
	check(3, 75.0f, 150.0f);
	view.w = 400.0f;
	view.SetMap(1024.0f, 2048.0f, 0, 2.0f, 0.25f, 0.75f);
	view.Point(point, x, y);
	KT1_CHECK(x == 200.0f && y == 100.0f);
	view.SetMap(1024.0f, 2048.0f, 0, 4.0f, 0.5f, 0.5f);
	view.Point(point, x, y);
	KT1_CHECK(x < 0.0f && y > view.h);
}

KT1_CASE("ICOMM-ORDER", "creation order of the world set, ties by id; the limit keeps the oldest") {
	Map m(2);
	IconCreated(m.icons, 9);
	IconCreated(m.icons, 4);
	m.Build({m.Own(4), m.Own(9), m.Own(7)});   // 7 has no number: first
	KT1_CHECK_EQ(m.state.order.size(), size_t(2));
	KT1_CHECK_EQ(m.state.order[0], 7);
	KT1_CHECK_EQ(m.state.order[1], 9);
	m.Build({});
	KT1_CHECK(m.state.order.empty() && m.state.instances.empty() && m.state.contacts.empty());
}
