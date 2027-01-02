/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core tests: the icon instance set (LUA-FREE D01; parity plan 1): what a unit shows at which zoom, the instance's
// fields, the draw runs, in-place writes against rebuilds, badges, the hit blink and the hit tests.

#include <cmath>
#include <string>
#include <vector>

#include "Game/KT1/Core/IconLexicon/IconState.h"
#include "Game/KT1/Core/IconLexicon/GenericIcon.h"
#include "Game/KT1/Test/KT1Test.h"

using namespace KT1::Core::IconLexicon;

namespace {

struct World {
	IconConfig config;
	IconParams params;
	IconState state;
	std::vector<IconClass> classes;   // 0: tank, 1: structure, 2: wall, 3: fake
	std::vector<Paint> paints{{{0.1f, 0.2f, 0.3f}, false}, {{0.4f, 0.5f, 0.6f}, false}};

	explicit World(int limit = 8) {
		for (const char* outline: {"land", "square", "wall", "land"}) {
			IconDefFacts d;
			d.outline = outline;
			d.canMove = std::string(outline) == "land";
			d.fake = classes.size() == 3;
			classes.push_back(ClassFor(d, config));
		}
		params.force = true;
		state.Init(64, limit);
	}
	IconUnitFacts Own(int id, int def = 0, uint8_t underlay = 0) const {
		IconUnitFacts u;
		u.id = id;
		u.defId = def;
		u.unitSlot = id + 100;
		u.relation = Relation::Self;
		u.inLos = true;
		u.health = u.maxHealth = 10.0f;
		u.underlay = underlay;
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
	bool Apply(const IconUnitFacts& u) {
		return ApplyIcon(state, config, params, u, &classes[u.defId], paints[u.team]);
	}
	const IconInstance& At(int place) const { return state.instances[place]; }
};

} // namespace

KT1_CASE("ICOSET-CONTACT-PICK", "only a displayed contact supplies a pick radius, independent of its hidden model") {
	World w;
	w.Rebuild({w.Own(1), w.Enemy(2, false, true), w.Enemy(3, false, true, -1)});
	const float radius = ContactPickRadius(w.state, 2);
	KT1_CHECK(radius > 0);
	KT1_CHECK_EQ(ContactPickRadius(w.state, 3), radius);
	KT1_CHECK_EQ(ContactPickRadius(w.state, 1), 0.0f);
	IconGone(w.state, 2);
	KT1_CHECK_EQ(ContactPickRadius(w.state, 2), 0.0f);
}

KT1_CASE("ICOSET-ICON-PICK", "DS-000020: every drawn icon, own and enemy, supplies a pick radius from its drawn box; a gone icon none") {
	World w;
	w.Rebuild({w.Own(1), w.Enemy(2, false, true)});
	KT1_CHECK(DrawnPickRadius(w.state, 1) > 0);
	KT1_CHECK_EQ(DrawnPickRadius(w.state, 2), ContactPickRadius(w.state, 2));
	KT1_CHECK_EQ(ContactPickRadius(w.state, 1), 0.0f);                          // the contact path is unchanged
	IconGone(w.state, 1);
	KT1_CHECK_EQ(DrawnPickRadius(w.state, 1), 0.0f);
}

KT1_CASE("ICOSET-KIND", "past the switch every known unit; below it radar-only enemies alone; a known fake never") {
	World w;
	const IconClass* tank = &w.classes[0];
	const IconClass* building = &w.classes[1];
	IconParams past, below;
	past.force = true;
	KT1_CHECK(KindOf(tank, w.Own(1), past) == IconKind::Full);
	KT1_CHECK(KindOf(tank, w.Own(1), below) == IconKind::None);
	KT1_CHECK(KindOf(tank, w.Enemy(2, true, true), past) == IconKind::Full);
	KT1_CHECK(KindOf(tank, w.Enemy(2, true, true), below) == IconKind::None);
	KT1_CHECK(KindOf(tank, w.Enemy(2, false, true), past) == IconKind::Contact);
	KT1_CHECK(KindOf(tank, w.Enemy(2, false, true), below) == IconKind::Contact);
	KT1_CHECK(KindOf(tank, w.Enemy(2, false, false), past) == IconKind::None);
	KT1_CHECK(KindOf(nullptr, w.Enemy(2, false, true), past) == IconKind::Contact);
	IconUnitFacts ghost = w.Enemy(3, false, false, 1);
	ghost.seenBefore = true;
	KT1_CHECK(KindOf(building, ghost, past) == IconKind::Full);
	KT1_CHECK(KindOf(building, ghost, below) == IconKind::None);
	KT1_CHECK(KindOf(&w.classes[3], w.Own(4, 3), past) == IconKind::None);
	IconUnitFacts full = w.Enemy(5, false, true);
	full.fullView = true;
	KT1_CHECK(KindOf(tank, full, past) == IconKind::Full);
	KT1_CHECK(KindOf(tank, full, below) == IconKind::None);
	IconUnitFacts neutral = w.Enemy(6, false, true);
	neutral.relation = Relation::Neutral;
	KT1_CHECK(KindOf(tank, neutral, past) == IconKind::Contact);
}

KT1_CASE("ICOSET-SPECTATOR-ONE-SIDE", "DS-000076: a spectator without the full view gets radar contacts, as the side being followed does") {
	World w;
	IconParams past;
	past.force = true;
	IconUnitFacts unit = w.Enemy(7, false, true);
	unit.fullView = ReadsAll(true, false);
	KT1_CHECK(!unit.fullView);
	KT1_CHECK(KindOf(nullptr, unit, past) == IconKind::Contact);
	unit.inRadar = false;
	KT1_CHECK(KindOf(&w.classes[0], unit, past) == IconKind::None);
	unit.fullView = ReadsAll(true, true);
	KT1_CHECK(KindOf(&w.classes[0], unit, past) == IconKind::Full);
}

KT1_CASE("ICOSET-SWITCH", "parity I-2: a class switches at its own zoom, clamped to a share of the widest view") {
	World w;
	const IconClass tank = w.classes[0];
	KT1_CHECK_EQ(tank.switchZoom, 130.0f);           // the original's fade-in zoom on most units
	KT1_CHECK_EQ(w.config.view.switch_clamp, 0.89f);  // and its share of the widest view
	IconDefFacts drone;
	drone.outline = "gunship";
	drone.switchZoom = 172.0f;
	const IconClass droneClass = ClassFor(drone, w.config);
	IconParams p;
	p.zoom = 129.0f;
	KT1_CHECK(!PastSwitch(&tank, p));
	p.zoom = 130.0f;
	KT1_CHECK(PastSwitch(&tank, p));
	KT1_CHECK(!PastSwitch(&droneClass, p));
	p.zoom = 172.0f;
	KT1_CHECK(PastSwitch(&droneClass, p));
	IconDefFacts buildDrone;
	buildDrone.switchZoom = 1990.0f;
	const IconClass far = ClassFor(buildDrone, w.config);
	p.zoom = 900.0f;
	KT1_CHECK(!PastSwitch(&far, p));
	p.clampZoom = 0.88f * 1000.0f;                   // the widest view 1000 wide: from 880 every unit is an icon
	KT1_CHECK(PastSwitch(&far, p));
	KT1_CHECK_EQ(SwitchZoom(far, p), 880.0f);
	IconDefFacts always;
	always.switchZoom = 0.0f;
	p.zoom = 0.0f;
	KT1_CHECK(!PastSwitch(&tank, p));
	const IconClass alwaysClass = ClassFor(always, w.config);
	KT1_CHECK(PastSwitch(&alwaysClass, p));
	KT1_CHECK(!PastSwitch(nullptr, p));
}

KT1_CASE("ICOSET-RIM-STATES", "UI-424: selected, then hovered too, then back: the shader's bits follow and the box keeps its size, at both scales") {
	for (const float scale : {1.0f, 2.0f}) {
		World w;
		w.params.scale = scale;
		IconUnitFacts u = w.Own(1);
		w.Rebuild({u});
		KT1_CHECK_EQ(w.state.order.size(), size_t(1));
		const float width = w.At(0).width, height = w.At(0).height;
		const auto look = [&](bool selected, bool hovered) {   // the bits after the unit's in-place rewrite
			u.selected = selected;
			w.params.hovered = hovered ? u.id : -1;
			IconMark(w.state, u.id);
			w.state.inserts = 1;
			KT1_CHECK(w.Apply(u));
			KT1_CHECK(w.At(0).width == width && w.At(0).height == height && w.At(0).scale == scale);
			return static_cast<int>(w.At(0).flags) & (SHADE_SELECTED | SHADE_HOVERED);
		};
		KT1_CHECK_EQ(look(false, false), 0);
		KT1_CHECK_EQ(look(true, false), SHADE_SELECTED);                    // a white rim
		KT1_CHECK_EQ(look(true, true), SHADE_SELECTED | SHADE_HOVERED);     // the rim in the body colour
		KT1_CHECK_EQ(look(true, false), SHADE_SELECTED);                    // the pointer left: white again
		KT1_CHECK_EQ(look(false, true), SHADE_HOVERED);
		KT1_CHECK_EQ(look(false, false), 0);                                // back to normal
	}
}

KT1_CASE("RND-006-I", "RND-006 v5: a selected unit above its icon zoom is drawn as its selected icon, above the others") {
	World w;
	w.params.force = false;
	w.params.zoom = SwitchZoom(w.classes[0], w.params) + 1.0f;
	IconUnitFacts picked = w.Own(1);
	picked.selected = true;                                     // made first, so creation order alone would draw it under 2 and 3
	w.Rebuild({picked, w.Own(2), w.Own(3)});
	KT1_CHECK(w.state.order == (std::vector<int32_t>{2, 3, 1}));
	KT1_CHECK(KindOf(&w.classes[0], picked, w.params) == IconKind::Full);
	KT1_CHECK((w.state.bits[w.state.units.SlotOf(1)] & ICON_SELECTED) != 0);
	KT1_CHECK((w.state.bits[w.state.units.SlotOf(2)] & ICON_SELECTED) == 0);
}

KT1_CASE("RND-006-I3", "RND-006 v5: an enemy known only by radar shows its contact icon at the closest zoom") {
	World w;
	const IconClass* tank = &w.classes[0];
	IconParams close;
	for (const float zoom: {0.0f, 1.0f, 40.0f, 129.0f}) {
		close.zoom = zoom;
		KT1_CHECK(KindOf(tank, w.Enemy(2, false, true), close) == IconKind::Contact);
		KT1_CHECK(KindOf(tank, w.Enemy(2, true, true), close) == IconKind::None);     // seen: its model
	}
}

KT1_CASE("ICOSET-HIDDEN", "parity I-7, I-8: no icon under construction or carried, no badge below the switch") {
	World w;
	const IconClass* tank = &w.classes[0];
	IconParams past, below;
	past.force = true;
	IconUnitFacts frame = w.Own(1);
	frame.beingBuilt = true;
	KT1_CHECK(KindOf(tank, frame, past) == IconKind::None);
	IconUnitFacts carried = w.Own(2);
	carried.carried = true;
	KT1_CHECK(KindOf(tank, carried, past) == IconKind::None);
	KT1_CHECK(KindOf(tank, w.Own(3), past) == IconKind::Full);
	KT1_CHECK(KindOf(tank, w.Own(3), below) == IconKind::None);
	IconUnitFacts stunned = w.Own(5);
	stunned.stunned = true;
	KT1_CHECK(KindOf(tank, stunned, below) == IconKind::None);
	IconParams off = past;
	off.iconsOff = true;
	KT1_CHECK(KindOf(tank, w.Own(6), off) == IconKind::None);
	KT1_CHECK(KindOf(tank, w.Enemy(7, false, true), off) == IconKind::None);
	IconInstance out;
	KT1_CHECK(MakeInstance(w.config, past, tank, stunned, w.paints[0], IconKind::Full, out));
	KT1_CHECK_EQ(out.flags, static_cast<float>(SHADE_STUNNED));
}

KT1_CASE("ICOSET-REMOVAL", "bug 18: when an icon goes away: at the kill, outside the play area, aboard; a remembered structure stays") {
	World w;
	const IconClass* tank = &w.classes[0];
	const IconClass* building = &w.classes[1];
	IconParams past;
	past.force = true;
	IconUnitFacts dead = w.Own(1);
	dead.dead = true;
	KT1_CHECK(KindOf(tank, dead, past) == IconKind::None);
	IconUnitFacts deadContact = w.Enemy(2, false, true);
	deadContact.dead = true;
	KT1_CHECK(KindOf(tank, deadContact, past) == IconKind::None);
	IconUnitFacts outside = w.Own(3);
	outside.outside = true;
	KT1_CHECK(KindOf(tank, outside, past) == IconKind::None);
	// destroyed out of sight: shown where it was last seen, with no unit to read from
	IconUnitFacts gone = w.Enemy(4, false, false, 1);
	gone.immobile = gone.seenBefore = gone.remembered = true;
	gone.pos[0] = 40.0f;
	gone.pos[2] = 60.0f;
	KT1_CHECK(KindOf(building, gone, past) == IconKind::Full);
	IconInstance out;
	KT1_CHECK(MakeInstance(w.config, past, building, gone, w.paints[1], IconKind::Full, out));
	KT1_CHECK_EQ(out.world[0], 40.0f);
	KT1_CHECK_EQ(out.world[2], 60.0f);
	KT1_CHECK_EQ(out.world[3], 1.0f);
	gone.beingBuilt = true;   // never seen finished
	KT1_CHECK(KindOf(building, gone, past) == IconKind::None);
	// aboard: (aircraft, the viewer's side, the holder moves)
	KT1_CHECK(HiddenAboard(true, true, true));      // own aircraft in a carrier
	KT1_CHECK(!HiddenAboard(true, true, false));    // own aircraft on a landing pad
	KT1_CHECK(!HiddenAboard(false, true, true));    // own tank in a transport
	KT1_CHECK(HiddenAboard(true, false, false));    // any enemy aircraft
	KT1_CHECK(!HiddenAboard(false, false, true));
}

KT1_CASE("ICOSET-KILLED", "bug 18: the kill queues the unit, and its next write hides the icon") {
	World w;
	IconCreated(w.state, 1);
	w.Rebuild({w.Own(1)});
	IconDying(w.state, 1);
	KT1_CHECK_EQ(w.state.pending.size(), 1u);
	IconUnitFacts dead = w.Own(1);
	dead.dead = true;
	KT1_CHECK(w.Apply(dead));
	KT1_CHECK_EQ(w.At(0).width, 0.0f);
}

KT1_CASE("ICOSET-LAYER", "a contact's layer from its height over ground and water") {
	const IconViewConfig view;
	KT1_CHECK(LayerOf(100.0f, 20.0f, view) == ContactLayer::Air);
	KT1_CHECK(LayerOf(30.0f, 20.0f, view) == ContactLayer::Land);
	KT1_CHECK(LayerOf(45.0f, -100.0f, view) == ContactLayer::Air);
	KT1_CHECK(LayerOf(0.0f, -100.0f, view) == ContactLayer::Naval);
	KT1_CHECK(LayerOf(-30.0f, -100.0f, view) == ContactLayer::Sub);
}

KT1_CASE("ICOSET-INSTANCE", "box, shape, tier bars, flags, colour, cloak alpha; a contact grey at its position") {
	World w;
	IconUnitFacts own = w.Own(7);
	own.selected = true;
	own.cloaked = true;
	w.params.hovered = 7;
	IconInstance out;
	KT1_CHECK(MakeInstance(w.config, w.params, &w.classes[0], own, w.paints[0], IconKind::Full, out));
	KT1_CHECK_EQ(out.width, 20.0f);                  // 16 and 2 px of ring room on each side
	KT1_CHECK_EQ(out.lift, 2.5f);
	KT1_CHECK_EQ(out.unitSlot, 107.0f);
	KT1_CHECK_EQ(out.bars, 1.0f);
	KT1_CHECK_EQ(out.flags, 3.0f);
	KT1_CHECK_EQ(out.colour[1], 0.2f);
	KT1_CHECK_EQ(out.colour[3], 0.35f);
	KT1_CHECK_EQ(out.world[3], 0.0f);
	IconUnitFacts blip = w.Enemy(8, false, true);
	blip.selected = true;
	blip.cloaked = true;
	blip.pos[0] = 5.0f;
	blip.pos[1] = 200.0f;
	KT1_CHECK(MakeInstance(w.config, w.params, nullptr, blip, w.paints[1], IconKind::Contact, out));
	KT1_CHECK_EQ(out.shape, static_cast<float>(Shape::Triangle));
	KT1_CHECK_EQ(out.bars, 0.0f);
	KT1_CHECK_EQ(out.flags, 0.0f);
	KT1_CHECK_EQ(out.colour[0], 128.0f / 255.0f);
	KT1_CHECK_EQ(out.colour[3], 1.0f);
	KT1_CHECK_EQ(out.world[0], 5.0f);
	KT1_CHECK_EQ(out.world[3], 1.0f);
	KT1_CHECK(!MakeInstance(w.config, w.params, nullptr, w.Own(9), w.paints[0], IconKind::Full, out));
}

KT1_CASE("ICOSET-WALL", "parity I-8: a wall shows a small icon; Alt enlarges nothing by default") {
	World w;
	IconInstance out;
	KT1_CHECK(MakeInstance(w.config, w.params, &w.classes[2], w.Own(1, 2), w.paints[0], IconKind::Full, out));
	KT1_CHECK(out.width == 14.0f && out.scale == 1.0f && out.bars == 0.0f);
	w.params.alt = true;
	KT1_CHECK(MakeInstance(w.config, w.params, &w.classes[0], w.Own(2), w.paints[0], IconKind::Full, out));
	KT1_CHECK_EQ(out.width, 20.0f);
}

KT1_CASE("ICOSET-ORDER", "creation order, later on top, ties by id; the limit keeps the oldest") {
	World w(3);
	IconCreated(w.state, 9);
	IconCreated(w.state, 4);
	w.Rebuild({w.Own(4), w.Own(9), w.Own(2), w.Own(1)});
	KT1_CHECK(w.state.order == (std::vector<int32_t>{1, 2, 9}));
	KT1_CHECK_EQ(w.state.instances.size(), size_t(3));
	KT1_CHECK_EQ(w.At(2).unitSlot, 109.0f);
	KT1_CHECK_EQ(w.state.dirty.size(), size_t(1));
	KT1_CHECK(!w.state.rebuild);
	KT1_CHECK(w.state.pending.empty());
}

KT1_CASE("ICOSET-APPLY", "a changed unit is rewritten in place; the newest is appended; others force a rebuild") {
	World w;
	IconCreated(w.state, 1);
	IconSeen(w.state, 2);
	w.Rebuild({w.Own(1), w.Enemy(2, true, true)});
	w.state.dirty.clear();
	KT1_CHECK(w.Apply(w.Enemy(2, false, true)));
	KT1_CHECK(w.state.contacts == (std::vector<int32_t>{1}));
	KT1_CHECK_EQ(w.At(1).world[3], 1.0f);
	KT1_CHECK_EQ(w.state.dirty[0].first, 1);
	KT1_CHECK(w.Apply(w.Enemy(2, false, false)));     // lost: hidden, keeps its place
	KT1_CHECK_EQ(w.At(1).width, 0.0f);
	KT1_CHECK(w.state.contacts.empty());
	KT1_CHECK(w.Apply(w.Enemy(2, true, true)));
	KT1_CHECK_EQ(w.At(1).width, 20.0f);
	IconCreated(w.state, 3);
	KT1_CHECK(w.Apply(w.Own(3)));
	KT1_CHECK(w.state.order == (std::vector<int32_t>{1, 2, 3}));
	KT1_CHECK(!w.Apply(w.Own(4)));                    // no creation number: it belongs first
	KT1_CHECK(w.state.rebuild);
}

KT1_CASE("ICOSET-GONE", "a dead unit's instance leaves at once and its id can come back as the newest") {
	World w;
	IconCreated(w.state, 1);
	IconCreated(w.state, 2);
	w.Rebuild({w.Own(1), w.Enemy(2, false, true)});
	IconMark(w.state, 2);
	IconMark(w.state, 2);
	KT1_CHECK_EQ(w.state.pending.size(), size_t(1));
	IconGone(w.state, 2);
	KT1_CHECK_EQ(w.At(1).width, 0.0f);
	KT1_CHECK(w.state.contacts.empty() && w.state.pending.empty());
	IconCreated(w.state, 2);
	KT1_CHECK(w.Apply(w.Own(2)));
	KT1_CHECK(w.state.order == (std::vector<int32_t>{1, -1, 2}));
	IconGone(w.state, 40);                            // unknown: nothing
}

KT1_CASE("ICOSET-DYING", "a dying unit forgets its creation number: it keeps its place, then draws first after a rebuild") {
	World w;
	IconCreated(w.state, 5);
	IconCreated(w.state, 3);
	w.Rebuild({w.Own(3), w.Own(5)});
	KT1_CHECK(w.state.order == (std::vector<int32_t>{5, 3}));
	IconDying(w.state, 3);
	KT1_CHECK(w.state.order == (std::vector<int32_t>{5, 3}));
	KT1_CHECK(!w.state.rebuild);
	w.Rebuild({w.Own(3), w.Own(5)});
	KT1_CHECK(w.state.order == (std::vector<int32_t>{3, 5}));
	IconCreated(w.state, 7);
	IconCreated(w.state, 8);
	KT1_CHECK(w.Apply(w.Own(8)));                     // the newest appends
	KT1_CHECK(w.state.order == (std::vector<int32_t>{3, 5, 8}));
	IconDying(w.state, 8);
	KT1_CHECK(!w.Apply(w.Own(7)));                    // older than the newest appended, though that one is dying
	KT1_CHECK(w.state.rebuild);
	IconDying(w.state, 40);                           // unknown: nothing
}

KT1_CASE("ICOSET-RUNS", "parity I-4: ground, air, priority, selected, hovered, later on top; creation order inside") {
	World w;
	IconDefFacts air;
	air.outline = "intercept";
	air.canFly = true;
	IconDefFacts cmd;
	cmd.command = "cmd";
	w.classes.push_back(ClassFor(air, w.config));   // 4: air
	w.classes.push_back(ClassFor(cmd, w.config));   // 5: commander
	KT1_CHECK_EQ(static_cast<int>(w.classes[5].priority), 0);
	KT1_CHECK_EQ(static_cast<int>(w.classes[0].priority), 200);
	for (int id = 1; id <= 6; ++id) IconCreated(w.state, id);
	IconUnitFacts selected = w.Own(1);
	selected.selected = true;
	const std::vector<IconUnitFacts> facts{selected, w.Own(2), w.Own(3, 5), w.Own(4, 4), w.Own(5), w.Own(6)};
	w.params.hovered = 2;
	w.Rebuild(facts);
	KT1_CHECK(w.state.order == (std::vector<int32_t>{5, 6, 4, 3, 1, 2}));
	IconCreated(w.state, 7);
	KT1_CHECK(!w.Apply(w.Own(7)));                    // the newest, but in the ground run: an insertion, so a rebuild
	KT1_CHECK(w.state.rebuild);
	w.params.hovered = -1;
	w.Rebuild(facts);
	KT1_CHECK(w.state.order == (std::vector<int32_t>{2, 5, 6, 4, 3, 1}));
	IconUnitFacts nowSelected = w.Own(5);
	nowSelected.selected = true;
	KT1_CHECK(!w.Apply(nowSelected));                 // it moves to the selected run
	KT1_CHECK(w.state.rebuild);
}

KT1_CASE("ICOSET-STATUS", "script markers, pause, stun and transport refresh without selection or camera input") {
	World w;
	auto unit = w.Own(1);
	w.Rebuild({unit});
	const auto slot = w.state.units.SlotOf(1);
	const auto change = [&] {
		RefreshIconStatus(w.state, slot, unit);
		RefreshIconStatus(w.state, slot, unit);
		KT1_CHECK_EQ(w.state.pending.size(), size_t(1));
		w.state.pending.clear();
		if (!w.Apply(unit)) w.Rebuild({unit});
		RefreshIconStatus(w.state, slot, unit);
		KT1_CHECK(w.state.pending.empty());
	};
	for (const int kind : {1, 2, 3, 0}) {
		unit.underlay = static_cast<uint8_t>(kind);
		change();
		KT1_CHECK_EQ(w.At(0).unused[0], static_cast<float>(kind));
	}
	unit.stunned = true;
	change();
	KT1_CHECK_EQ(static_cast<int>(w.At(0).flags), SHADE_STUNNED);
	unit.carried = true;
	change();
	KT1_CHECK_EQ(w.state.kind[slot], static_cast<uint8_t>(IconKind::None));
	unit.carried = unit.stunned = false;
	change();
	unit.dead = true;   // bug 18: a shot-down aircraft starts its fall; no draw event says so
	change();
	KT1_CHECK_EQ(w.state.kind[slot], static_cast<uint8_t>(IconKind::None));
	unit.dead = false;
	change();
	KT1_CHECK_EQ(w.state.kind[slot], static_cast<uint8_t>(IconKind::Full));
}

KT1_CASE("ICOSET-BLINK", "parity I-9: a hit blinks the icon off and on for its window, over rewrites, then it stays") {
	World w;
	IconCreated(w.state, 1);
	w.Rebuild({w.Own(1)});
	w.state.dirty.clear();
	BlinkStart(w.state, w.config.view, 1, 0.0f);
	BlinkStep(w.state, w.config.view, 0.0f);           // the first half cycle is off
	KT1_CHECK_EQ(w.At(0).width, 0.0f);
	KT1_CHECK_EQ(w.state.dirty.size(), size_t(1));
	const float half = 0.5f / w.config.view.blink_hz;
	BlinkStep(w.state, w.config.view, 0.0f + half * 1.5f);
	KT1_CHECK_EQ(w.At(0).width, 20.0f);
	w.Rebuild({w.Own(1)});                              // a rewrite shows it; the next step hides it again
	BlinkStep(w.state, w.config.view, 0.0f + half * 2.5f);
	KT1_CHECK_EQ(w.At(0).width, 0.0f);
	BlinkStep(w.state, w.config.view, 0.0f + w.config.view.blink_s + 0.01f);
	KT1_CHECK_EQ(w.At(0).width, 20.0f);
	KT1_CHECK(w.state.lit.empty());
	BlinkStart(w.state, w.config.view, 1, 3.0f);
	IconGone(w.state, 1);
	KT1_CHECK(w.state.lit.empty());
	KT1_CHECK(!BlinkHidden(w.config.view, 1.0f, 2.0f));
}

KT1_CASE("ICOSET-BLINK-ZOOM", "an own hit survives a zoom change, repeated hits keep phase and a transfer ends it") {
	World w;
	IconCreated(w.state, 1);
	w.params.force = false;
	w.Rebuild({w.Own(1)});
	KT1_CHECK(w.state.instances.empty());
	const auto& view = w.config.view;
	const float cycle = 1.0f / view.blink_hz;
	BlinkStart(w.state, view, 1, 0.0f);
	BlinkStep(w.state, view, 0.1f * cycle);
	w.params.force = true;
	w.Rebuild({w.Own(1)});
	BlinkStep(w.state, view, 0.2f * cycle);
	KT1_CHECK_EQ(w.At(0).width, 0.0f);
	BlinkStart(w.state, view, 1, 0.6f * cycle);
	for (int frame = 0; frame < 3; ++frame) {
		BlinkStep(w.state, view, 0.7f * cycle);   // paused
		KT1_CHECK_EQ(w.At(0).width, 20.0f);
	}
	KT1_CHECK_EQ(w.state.lit.size(), size_t(1));
	BlinkStep(w.state, view, 1.2f * cycle);
	KT1_CHECK_EQ(w.At(0).width, 0.0f);
	w.Rebuild({w.Enemy(1, true, true)});
	BlinkStep(w.state, view, 1.2f * cycle);
	KT1_CHECK(w.state.lit.empty());
	KT1_CHECK(w.At(0).width > 0.0f);
}

KT1_CASE("ICOSET-STEADY", "no allocation after the first frames") {
	World w;
	std::vector<IconUnitFacts> facts{w.Own(1), w.Enemy(2, false, true), w.Own(3)};
	for (const IconUnitFacts& u: facts) IconCreated(w.state, u.id);
	w.Rebuild(facts);
	const long long before = KT1::Test::AllocationCount();
	for (int i = 0; i < 50; ++i) {
		w.Rebuild(facts);
		IconMark(w.state, 2);
		w.Apply(facts[1]);
		BlinkStart(w.state, w.config.view, 1, static_cast<float>(i));
		BlinkStep(w.state, w.config.view, static_cast<float>(i) + 1.0f);
	}
	KT1_CHECK_EQ(KT1::Test::AllocationCount(), before);
}

KT1_CASE("ICOSET-PAINT", "parity I-6: the flat team fill by default; darkening only when asked; relation colours by mode") {
	IconConfig config;
	const Rgb yellow = FillColour({1.0f, 1.0f, 0.0f}, config.style);
	KT1_CHECK(yellow.r == 1.0f && yellow.g == 1.0f && yellow.b == 0.0f);
	config.style.team_contrast = 3.0f;
	const Rgb darker = FillColour({1.0f, 1.0f, 0.0f}, config.style);
	KT1_CHECK(darker.r < 0.75f && darker.r > 0.5f && darker.r == darker.g && darker.b == 0.0f);
	const Rgb team{0.2f, 0.3f, 0.4f};
	KT1_CHECK_EQ(PaintFor(config, RelationMode::Off, false, Relation::Enemy, team).colour.r, team.r);
	KT1_CHECK_EQ(PaintFor(config, RelationMode::Minimap, false, Relation::Self, team).colour.r, team.r);
	KT1_CHECK_EQ(PaintFor(config, RelationMode::Minimap, true, Relation::Self, team).colour.r, 66.0f / 255.0f);
	const Paint enemy = PaintFor(config, RelationMode::Everywhere, false, Relation::Enemy, team);
	KT1_CHECK(enemy.inverted && enemy.colour.r == 230.0f / 255.0f);
	const Paint neutral = PaintFor(config, RelationMode::Everywhere, false, Relation::Neutral, team);
	KT1_CHECK(!neutral.inverted && neutral.colour.r == 216.0f / 255.0f);
}

KT1_CASE("ICOSET-UNDERLAY-MAP", "the three objective underlay names map to kinds; empty, absolute and other names give none") {
	KT1_CHECK(UnderlayKindFor("icon_objective_primary") == 1);
	KT1_CHECK(UnderlayKindFor("icon_objective_secondary") == 2);
	KT1_CHECK(UnderlayKindFor("icon_objective_bonus") == 3);
	KT1_CHECK(UnderlayKindFor("") == 0);
	KT1_CHECK(UnderlayKindFor("/abs/path") == 0);
	KT1_CHECK(UnderlayKindFor("icon_other") == 0);
}

KT1_CASE("ICOSET-UNDERLAY-KIND", "a full icon carries flag 64 and its kind in the spare slot; a contact and a badge carry neither") {
	World w;
	IconInstance out;
	KT1_CHECK(MakeInstance(w.config, w.params, &w.classes[0], w.Own(1, 0, 2), w.paints[0], IconKind::Full, out));
	KT1_CHECK_EQ(out.flags, static_cast<float>(SHADE_UNDERLAY));
	KT1_CHECK_EQ(out.unused[0], 2.0f);
	KT1_CHECK(MakeInstance(w.config, w.params, &w.classes[0], w.Own(1), w.paints[0], IconKind::Full, out));
	KT1_CHECK_EQ(out.flags, 0.0f);
	KT1_CHECK_EQ(out.unused[0], 0.0f);
	IconUnitFacts blip = w.Enemy(2, false, true);
	blip.underlay = 2;
	KT1_CHECK(MakeInstance(w.config, w.params, nullptr, blip, w.paints[1], IconKind::Contact, out));
	KT1_CHECK_EQ(out.flags, 0.0f);
	KT1_CHECK_EQ(out.unused[0], 0.0f);
}

KT1_CASE("ICOSET-UNDERLAY-APPLY", "toggling the underlay rewrites the instance in place: dirty, same order, no rebuild") {
	World w;
	IconCreated(w.state, 1);
	IconCreated(w.state, 2);
	w.Rebuild({w.Own(1), w.Own(2)});
	w.state.dirty.clear();
	KT1_CHECK(w.Apply(w.Own(1, 0, 2)));
	KT1_CHECK(!w.state.rebuild);
	KT1_CHECK(w.state.order == (std::vector<int32_t>{1, 2}));
	KT1_CHECK_EQ(w.state.dirty.size(), size_t(1));
	KT1_CHECK_EQ(w.state.dirty[0].first, 0);
	KT1_CHECK_EQ(w.At(0).flags, static_cast<float>(SHADE_UNDERLAY));
	KT1_CHECK_EQ(w.At(0).unused[0], 2.0f);
	w.state.dirty.clear();
	KT1_CHECK(w.Apply(w.Own(1)));                     // "": cleared, still in place
	KT1_CHECK(!w.state.rebuild);
	KT1_CHECK(w.state.order == (std::vector<int32_t>{1, 2}));
	KT1_CHECK_EQ(w.state.dirty.size(), size_t(1));
	KT1_CHECK_EQ(w.At(0).flags, 0.0f);
	KT1_CHECK_EQ(w.At(0).unused[0], 0.0f);
}

KT1_CASE("ICOSET-HIT", "the topmost box under the point wins; a double click needs type, time and distance") {
	const std::vector<IconRect> rects{{1, 10.0f, 10.0f, 8.0f, 8.0f}, {2, 14.0f, 10.0f, 8.0f, 8.0f}};
	KT1_CHECK_EQ(HitRect(rects, 12.0f, 10.0f), 2);
	KT1_CHECK_EQ(HitRect(rects, 6.0f, 14.0f), 1);
	KT1_CHECK_EQ(HitRect(rects, 30.0f, 10.0f), -1);
	KT1_CHECK(IsDoubleClick(0.2f, 6.0f, -6.0f, true, 0.2f, 6.0f));
	KT1_CHECK(!IsDoubleClick(0.3f, 0.0f, 0.0f, true, 0.2f, 6.0f));
	KT1_CHECK(!IsDoubleClick(0.1f, 7.0f, 0.0f, true, 0.2f, 6.0f));
	KT1_CHECK(!IsDoubleClick(0.1f, 0.0f, 0.0f, false, 0.2f, 6.0f));
}

KT1_CASE("SEL-CLICK-ICONS", "from far out icons lie on each other: the top one is clicked, and a double click holds over two units of a kind") {
	std::vector<IconRect> rects{{1, 10.0f, 10.0f, 18.0f, 18.0f}, {2, 14.0f, 10.0f, 18.0f, 18.0f}, {3, 60.0f, 10.0f, 18.0f, 18.0f}};
	KT1_CHECK_EQ(HitRect(rects, 12.0f, 10.0f), 2);
	rects[0].x = 11.0f;                   // both drive on: the second click, 2 pixels off, finds the other tank
	rects[1].x = 30.0f;
	KT1_CHECK_EQ(HitRect(rects, 14.0f, 10.0f), 1);
	KT1_CHECK(IsDoubleClick(0.2f, 2.0f, 0.0f, true, 0.5f, 6.0f));
	KT1_CHECK(!IsDoubleClick(0.2f, 48.0f, 0.0f, true, 0.5f, 6.0f));    // the third tank's icon, elsewhere
	KT1_CHECK(!IsDoubleClick(0.2f, 2.0f, 0.0f, false, 0.5f, 6.0f));    // another kind drove over it
}

KT1_CASE("ICON-IDENTIFIED-BLIP", "12-037: an identified mobile unit tracked on radar keeps its icon; lost from radar it shows none") {
	World w;
	const IconClass* tank = &w.classes[0];
	IconParams past;
	past.force = true;
	IconUnitFacts known = w.Enemy(7, false, true);   // not in sight, in radar
	KT1_CHECK(KindOf(tank, known, past) == IconKind::Contact);   // never identified: a grey blip
	known.seenBefore = true;
	KT1_CHECK(KindOf(tank, known, past) == IconKind::Full);      // identified before: its own icon
	IconUnitFacts lost = w.Enemy(8, false, false);
	lost.seenBefore = true;
	KT1_CHECK(KindOf(tank, lost, past) == IconKind::None);       // not on radar: nothing (a structure alone keeps a ghost)
}

KT1_CASE("RND-006-I3-R6", "R6: an enemy known only by radar is an icon (a contact) at the closest zoom, an enemy in sight is not") {
	World w;
	w.params.force = false;
	w.params.zoom = 0.0f;                                         // the closest zoom: below every switch
	const IconClass* tank = &w.classes[0];
	KT1_CHECK(!PastSwitch(tank, w.params));
	KT1_CHECK(KindOf(tank, w.Enemy(2, false, true), w.params) == IconKind::Contact);
	KT1_CHECK(KindOf(tank, w.Enemy(2, true, true), w.params) == IconKind::None);
}

KT1_CASE("ICON-POINTER-FRAME", "playtest 1291: the frame round the icon under the pointer lies outside the icon at 80, 100 and 120 %, and grows with it") {
	World w;
	float last = 0.0f;
	for (const float step: w.config.sizes.steps) {
		w.params.scale = WorldScale(w.config.sizes, step);
		for (const bool selected: {false, true}) for (const int def: {0, 1}) {
			IconUnitFacts unit = w.Own(3, def);
			unit.selected = selected;
			IconInstance icon;
			KT1_CHECK(MakeInstance(w.config, w.params, &w.classes[def], unit, w.paints[0], IconKind::Full, icon));
			const IconRect drawn = DrawnBox(w.config, icon, 500.3f, 300.8f), frame = FrameRound(w.config, icon, 500.3f, 300.8f);
			KT1_CHECK_EQ(drawn.x, 500.5f);                            // about the pixel the shader draws it on
			// inside the line there is room on every side, the tier marks' too
			KT1_CHECK(frame.w * 0.5f - FRAME_PX > drawn.w * 0.5f);
			KT1_CHECK(frame.h * 0.5f - FRAME_PX > drawn.h * 0.5f);
			KT1_CHECK_EQ(frame.y, drawn.y);
			KT1_CHECK_EQ(std::floor(frame.x - frame.w * 0.5f), frame.x - frame.w * 0.5f);   // the lines fall on whole pixels
			KT1_CHECK_EQ(std::floor(frame.y - frame.h * 0.5f), frame.y - frame.h * 0.5f);
		}
		IconInstance tank;
		KT1_CHECK(MakeInstance(w.config, w.params, &w.classes[0], w.Own(3), w.paints[0], IconKind::Full, tank));
		const float across = DrawnBox(w.config, tank, 0.0f, 0.0f).w;
		KT1_CHECK(across > 26.0f);                                    // the fixed 26 px of 1291 cut across it at every step
		KT1_CHECK(across > last);
		last = across;
	}
	// at 100 %: an 11 px body drawn three times as large, its 3 px border, 4 px pips with a 2 px line below them
	w.params.scale = WorldScale(w.config.sizes, 1.0f);
	IconInstance tank;
	KT1_CHECK(MakeInstance(w.config, w.params, &w.classes[0], w.Own(3), w.paints[0], IconKind::Full, tank));
	const IconRect box = DrawnBox(w.config, tank, 0.0f, 0.0f);
	KT1_CHECK_EQ(box.w, 39.0f);
	KT1_CHECK_EQ(box.h, 45.0f);
}

KT1_CASE("ICON-POINTER-FRAME-CONTACT", "a radar contact has no tier marks: its frame is as high as wide, about its shown place") {
	World w;
	w.params.scale = WorldScale(w.config.sizes, 1.0f);
	IconInstance icon;
	KT1_CHECK(MakeInstance(w.config, w.params, nullptr, w.Enemy(5, false, true), w.paints[1], IconKind::Contact, icon));
	const IconRect frame = FrameRound(w.config, icon, 10.0f, 20.0f);
	KT1_CHECK_EQ(frame.w, frame.h);
	KT1_CHECK_EQ(frame.y, 20.5f);
}
