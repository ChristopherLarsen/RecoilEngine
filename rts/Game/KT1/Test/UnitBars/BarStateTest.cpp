/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/IconLexicon/BarState, engine-free: hud_bars.lua's Pass as rectangles (UNITDRAW D11; UI-GAP-002 v4 R1-R7,
// CAM-003 v4 R2, ORD-010 R4). Expected values are the widget's own arithmetic.

#include "../KT1Test.h"

#include <cmath>

#include "Game/KT1/Core/DrawHost/VisibleUnitOrder.h"
#include "Game/KT1/Core/IconLexicon/BarState.h"

using namespace KT1::Core::UnitBars;
using KT1::Core::IconLexicon::HudOptions;

namespace {

BarUnitFacts Own(float hp = 100, float max = 100) {
	BarUnitFacts u;
	u.id = 7;
	u.mine = true;
	u.allied = true;
	u.seen = true;
	u.health = hp;
	u.maxHealth = max;
	u.screen[0] = 500; u.screen[1] = 300; u.screen[2] = 0.5f;
	u.cameraDistance = 600;   // the base size: 44 x 5, thin bars 3
	return u;
}

bool RectIs(const BarInstance& b, float x0, float y0, float x1, float y1) {
	return b.rect[0] == x0 && b.rect[1] == y0 && b.rect[2] == x1 && b.rect[3] == y1;
}

std::vector<BarInstance> Draw(const BarUnitFacts& u, HudOptions o = {}) {
	BarState s;
	s.Init(1);
	AddUnitBars(s, BarConfig{}, o, u);
	return s.instances;
}

} // namespace

KT1_CASE("BARS-SIZE", "the size factor is REF_DIST / distance between 0.7 and 1.25") {
	const BarConfig c;
	KT1_CHECK(SizeFactor(c, 600) == 1.0f);
	KT1_CHECK(SizeFactor(c, 100) == 1.25f);
	KT1_CHECK(SizeFactor(c, 5000) == 0.7f);
	KT1_CHECK(SizeFactor(c, 0) == 1.25f);   // math.max(d, 1)
}

KT1_CASE("BARS-BANDS", "R7: healthy from 0.6, damaged from 0.3, else critical") {
	const BarConfig c;
	KT1_CHECK(BandOf(c, 0.6f) == HealthBand::Healthy);
	KT1_CHECK(BandOf(c, 0.59f) == HealthBand::Damaged);
	KT1_CHECK(BandOf(c, 0.3f) == HealthBand::Damaged);
	KT1_CHECK(BandOf(c, 0.29f) == HealthBand::Critical);
}

KT1_CASE("BARS-CUT", "CAM-003 v4 R2: no bars at or beyond bar_hide_zoom times the detail factor; hidden HUD or bars off: none") {
	const BarConfig c;
	HudOptions o;
	KT1_CHECK(BarsShown(c, o, 1583, 1));
	KT1_CHECK(!BarsShown(c, o, 1584, 1));
	KT1_CHECK(BarsShown(c, o, 2000, 2));
	o.bars = false;
	KT1_CHECK(!BarsShown(c, o, 100, 1));
	o.bars = true; o.hidden = true;
	KT1_CHECK(!BarsShown(c, o, 100, 1));
}

KT1_CASE("BARS-FULL-OWN", "R1a: an own unit at full health shows its bar: frame, then fill, snapped to whole px") {
	const auto r = Draw(Own());
	KT1_CHECK_EQ(r.size(), size_t(2));
	KT1_CHECK(RectIs(r[0], 477, 299, 523, 306));
	KT1_CHECK(r[0].colour[3] == 0.7f);
	KT1_CHECK(RectIs(r[1], 478, 300, 522, 305));
	KT1_CHECK(r[1].colour[1] == 0.85f && r[1].colour[3] == 0.95f);
}

KT1_CASE("BARS-CRITICAL", "R7: a critical unit gets the marker left of the bar, in the critical colour") {
	const auto r = Draw(Own(20));
	KT1_CHECK_EQ(r.size(), size_t(3));
	KT1_CHECK(RectIs(r[1], 478, 300, 478 + 44 * 0.2f, 305));
	KT1_CHECK(RectIs(r[2], 474, 300, 476, 305));
	KT1_CHECK(r[2].colour[0] == 0.95f && r[2].colour[1] == 0.25f && r[2].colour[3] == 1.0f);
}

KT1_CASE("BARS-ALLY", "R1: an allied unit shows only when selected, hovered, damaged, building or upgrading") {
	BarUnitFacts u = Own();
	u.mine = false;
	KT1_CHECK(Draw(u).empty());
	u.hovered = true;
	KT1_CHECK_EQ(Draw(u).size(), size_t(2));
	u.hovered = false;
	u.health = 99;
	KT1_CHECK_EQ(Draw(u).size(), size_t(2));
}

KT1_CASE("BARS-ENEMY", "R4: a damaged enemy in sight is shown by the enemy bars option") {
	BarUnitFacts u = Own(50);
	u.mine = false; u.allied = false; u.seen = true;
	HudOptions o;
	KT1_CHECK(Draw(u, o).empty());
	o.enemyBars = true;
	KT1_CHECK_EQ(Draw(u, o).size(), size_t(2));
	u.seen = false;
	KT1_CHECK(Draw(u, o).empty());
}

KT1_CASE("BARS-ENEMY-HOVER", "18-045: full health, hover-only and fog all respect sight and HUD visibility") {
	BarUnitFacts u = Own();
	u.mine = u.allied = false;
	HudOptions o;
	KT1_CHECK(!ShowsBars(o, u) && Draw(u, o).empty());
	o.enemyBars = true;
	KT1_CHECK(ShowsBars(o, u) && Draw(u, o).size() == 2);
	o.bars = false;
	KT1_CHECK(!ShowsBars(o, u) && Draw(u, o).empty());
	o.enemyBars = false;
	u.hovered = true;
	KT1_CHECK(ShowsBars(o, u) && Draw(u, o).size() == 2);
	o.hidden = true;
	KT1_CHECK(!ShowsBars(o, u) && Draw(u, o).empty());
	o.hidden = false;
	o.bars = o.enemyBars = true;
	u.seen = false;
	u.veterancy = 2;
	KT1_CHECK(!ShowsBars(o, u) && Draw(u, o).empty());
}

KT1_CASE("BARS-ATTACHED", "18-045: mounted units follow the option and stowed units never show") {
	BarOptions o;
	KT1_CHECK(o.ShowsAttachment(false) && !o.ShowsAttachment(true));
	o.attachedBars = false;
	KT1_CHECK(!o.ShowsAttachment(false) && !o.ShowsAttachment(true));
}

KT1_CASE("BARS-ALLIED-WORK", "18-143: an undamaged allied factory displays active work until completion") {
	BarUnitFacts u = Own();
	u.mine = false;
	u.work = 0.25f;
	const auto r = Draw(u);
	KT1_CHECK_EQ(r.size(), size_t(4));
	KT1_CHECK(RectIs(r[3], 478, 295, 489, 298));
	u.upgrading = true;
	u.upgradeProgress = 0.5f;
	const auto upgrade = Draw(u);
	KT1_CHECK_EQ(upgrade.size(), size_t(4));
	KT1_CHECK(RectIs(upgrade[3], 478, 295, 500, 298));
	u.upgrading = false;
	u.work = -1.0f;
	KT1_CHECK(Draw(u).empty());
}

KT1_CASE("BARS-WORK-SOURCES", "18-143: production, capture and reclaim fill one work bar, clearing at completion") {
	Work work;
	KT1_CHECK(work.Progress() < 0);
	work.product = 0.5f;
	KT1_CHECK(work.Progress() == 0.5f);
	work.product = 1;
	KT1_CHECK(work.Progress() < 0);
	work.capture = 0.75f;
	KT1_CHECK(work.Progress() == 0.75f);
	work.capture = 0;
	work.reclaimLeft = 0.75f;
	BarUnitFacts u = Own();
	u.work = work.Progress();
	const auto r = Draw(u);
	KT1_CHECK(r.size() == 4 && RectIs(r[3], 478, 295, 489, 298));
	work.reclaimLeft = 0;
	KT1_CHECK(work.Progress() < 0);
	work.captured = 0.625f;
	KT1_CHECK(work.Progress() == 0.625f);
	u.mine = u.allied = false;
	u.hovered = true;
	KT1_CHECK(Draw(u).size() == 2);   // even hovering a visible enemy gives no work bar
}

KT1_CASE("BARS-FUEL-GAUGE", "18-143: empty blinks in low-fuel colour and a private enemy gauge never reads full") {
	BarUnitFacts u = Own();
	ReadFuel(u, 120, 0.19f, false, 0, true);
	KT1_CHECK(u.hasFuel && u.fuel == 1 && !u.fuelFlash);
	ReadFuel(u, 120, 0, true, 0, true);
	const auto bright = Draw(u);
	KT1_CHECK(u.fuelFlash && u.fuelLow && bright.size() == 4 && RectIs(bright[3], 478, 295, 522, 298));
	KT1_CHECK(bright.size() == 4 && bright[3].colour[0] == BarConfig{}.fuel_low[0]);
	ReadFuel(u, 120, 0, true, 0, false);
	const auto dark = Draw(u);
	KT1_CHECK(!u.fuelFlash && dark.size() == 4 && RectIs(dark[3], 478, 295, 478, 298));
	ReadFuel(u, 120, 0.19f, true, 12, true);
	KT1_CHECK(u.fuelLow && !u.fuelFlash && u.fuel == 0.1f);
	u.mine = u.allied = false;
	u.hovered = true;
	ReadFuel(u, 120, 0.19f, false, 0, false);
	KT1_CHECK(!u.hasFuel && Draw(u).size() == 2);
}

KT1_CASE("BARS-STACK", "R2: shield, then fuel, then progress below the health bar, each h2 + 2 lower") {
	BarUnitFacts u = Own();
	u.hasShield = true; u.shieldUp = true; u.shield = 0.5f;
	u.hasFuel = true; u.fuel = 0.25f;
	u.buildProgress = 0.4f;
	const auto r = Draw(u);
	KT1_CHECK_EQ(r.size(), size_t(8));
	KT1_CHECK(RectIs(r[3], 478, 295, 500, 298));               // shield fill: yy = 300 - 3 - 2
	KT1_CHECK(RectIs(r[5], 478, 290, 489, 293));               // fuel
	KT1_CHECK(RectIs(r[7], 478, 285, 478 + 44 * 0.4f, 288));   // build progress
}

KT1_CASE("BARS-SITE", "first-minute 4: a site's build track above the health bar, footprint wide within 36..140 px, ticked") {
	BarUnitFacts u = Own(30, 100);
	u.buildProgress = 0.3f;
	u.siteWidth = 200;
	auto r = Draw(u);
	KT1_CHECK_EQ(r.size(), size_t(7));                          // track, fill, 3 ticks, health backing and fill
	KT1_CHECK(RectIs(r[1], 430, 308, 430 + 140 * 0.3f, 312));   // clamped to 140, above the 5 px bar + gap + border
	KT1_CHECK(r[1].colour[0] == BarConfig{}.site_fill[0]);
	KT1_CHECK(RectIs(r[2], 465, 308, 466, 312));                // the first quarter tick
	KT1_CHECK(RectIs(r[6], 478, 300, 478 + 44 * 0.3f, 305));    // health stays its own width and row
	u.siteWidth = 10;
	r = Draw(u);
	KT1_CHECK(RectIs(r[0], 481, 307, 519, 313));                // the 36 px minimum, with its border
	u.buildProgress = 1.0f;
	KT1_CHECK_EQ(Draw(u).size(), size_t(2));                    // complete: health only
}

KT1_CASE("BARS-FIRE-CLOCK", "06-018: a reloading fire-clock weapon fills the progress bar; build progress wins") {
	BarUnitFacts u = Own();
	u.reloading = true; u.reload = 0.25f;
	auto r = Draw(u);
	KT1_CHECK_EQ(r.size(), size_t(4));
	KT1_CHECK(RectIs(r[3], 478, 295, 478 + 44 * 0.25f, 298));
	u.buildProgress = 0.5f;
	r = Draw(u);
	KT1_CHECK(RectIs(r[3], 478, 295, 478 + 44 * 0.5f, 298));
}

KT1_CASE("BARS-SHIELD-DOWN", "a down shield: empty, dimmed, with its faint track") {
	BarUnitFacts u = Own();
	u.hasShield = true; u.shieldUp = false; u.shield = 0.8f;
	const auto r = Draw(u);
	KT1_CHECK_EQ(r.size(), size_t(5));
	KT1_CHECK(r[2].colour[3] == 0.7f * 0.6f);
	KT1_CHECK(RectIs(r[3], 478, 295, 478, 298));
	KT1_CHECK(r[3].colour[3] == 0.95f * 0.6f);
	KT1_CHECK(RectIs(r[4], 478, 295, 522, 298) && r[4].colour[3] == 0.2f);
}

KT1_CASE("BARS-VET", "R3: veterancy marks right of the bar, also on an allied unit with no health stack") {
	BarUnitFacts u = Own();
	u.mine = false;
	u.veterancy = 2;
	const auto r = Draw(u);
	KT1_CHECK_EQ(r.size(), size_t(2));
	KT1_CHECK(RectIs(r[0], 526, 300, 529, 305));
	KT1_CHECK(RectIs(r[1], 531, 300, 534, 305));
}

KT1_CASE("BARS-COUNTDOWN", "ORD-010 R4: the self-destruct seconds, rounded up, above the bar") {
	BarState s;
	s.Init(1);
	BarUnitFacts u = Own();
	u.selfDestructSeconds = 2.2f;
	AddUnitBars(s, BarConfig{}, HudOptions{}, u);
	KT1_CHECK_EQ(s.texts.size(), size_t(1));
	KT1_CHECK_EQ(s.texts[0].seconds, 3);
	KT1_CHECK(s.texts[0].x == 500 && s.texts[0].y == 309 && s.texts[0].size == 12);
	u.selfDestructSeconds = 3.0f;
	AddUnitBars(s, BarConfig{}, HudOptions{}, u);
	KT1_CHECK_EQ(s.texts[1].seconds, 3);
	KT1_CHECK_EQ(s.drawn, 2);
}

KT1_CASE("BARS-BEHIND", "a point behind the camera (depth 1 or more) draws nothing") {
	BarUnitFacts u = Own();
	u.screen[2] = 1.0f;
	KT1_CHECK(Draw(u).empty());
}

KT1_CASE("BARS-SCALE", "the UI scale and distance size the bars; heights keep their minimum") {
	BarUnitFacts u = Own();
	u.cameraDistance = 5000;   // 0.7
	HudOptions o;
	o.uiScale = 0.5f;          // ks 0.35: W round(15.4) = 15, H max(3, round(1.75)) = 3
	const auto r = Draw(u, o);
	KT1_CHECK(RectIs(r[1], std::floor(500 - 7.5f + 0.5f), 300, std::floor(500 - 7.5f + 0.5f) + 15, 303));
}

KT1_CASE("BARS-CAP", "R5: past the cap only selected or hovered units are drawn") {
	BarConfig c;
	c.max_bars = 1;
	BarState s;
	s.Init(1);
	BarUnitFacts u = Own();
	KT1_CHECK(UnderCap(s, c, u));
	AddUnitBars(s, c, HudOptions{}, u);
	KT1_CHECK(!UnderCap(s, c, u));
	u.selected = true;
	KT1_CHECK(UnderCap(s, c, u));
}

KT1_CASE("BARS-PALETTE", "a chosen colour-vision palette replaces the health colours") {
	HudOptions o;
	o.paletteChosen = true;
	o.healthy[0] = 0.1f; o.healthy[1] = 0.2f; o.healthy[2] = 0.3f;
	const auto r = Draw(Own(), o);
	KT1_CHECK(r[1].colour[0] == 0.1f && r[1].colour[1] == 0.2f && r[1].colour[2] == 0.3f);
}


KT1_CASE("BARS-VISIBLE-ORDER", "the first eligible quad encounters retain their order without testing any id twice") {
	KT1::VisibleUnitOrder order;
	order.Begin(100);
	int tested = 0;
	auto add = [&](int id, bool noDraw, bool inLos, bool inFrustum) {
		order.Visit(id, [&] {
			++tested;
			return !noDraw && inLos && inFrustum;
		});
	};
	add(88, false, true, true);
	add(15, true, true, true);
	add(5, false, false, true);
	add(76, false, true, false);
	add(3, false, true, true);
	// A large unit (and any rejected unit) may occur in more than one quad.
	add(88, false, true, true);
	add(15, false, true, true);
	add(5, false, true, true);
	add(76, false, true, true);
	add(55, false, true, true);

	const std::vector<int> expected{88, 3, 55};
	KT1_CHECK(order.Ids() == expected);
	KT1_CHECK_EQ(tested, 6);
	order.Begin(100);
	add(88, false, true, true);
	KT1_CHECK(order.Ids() == std::vector<int>{88});
}

KT1_CASE("BARS-CAP-ORDER", "R5: skip ordinary entries after the cap while preserving later selection and hover") {
	BarState state;
	BarConfig config;
	config.max_bars = 1;
	const std::vector<int> visible{44, 80, 76, 55, 3, 2};
	std::vector<int> read;
	VisitUntilCap(state, config, visible, 3, [](int id) { return id == 76 || id == 2; }, [&](BarUnitFacts& unit) {
		read.push_back(unit.id);
		if (unit.id == 44) return;   // Missing status does not spend a slot.
		BarUnitFacts full = Own();
		full.id = unit.id;
		full.selected = unit.selected;
		full.hovered = unit.hovered;
		AddUnitBars(state, config, HudOptions{}, full);
	});
	const std::vector<int> expectedRead{44, 80, 76, 3, 2};
	KT1_CHECK(read == expectedRead);
	KT1_CHECK_EQ(state.drawn, 4);
	KT1_CHECK_EQ(state.instances.size(), size_t(8));
}

KT1_CASE("BARS-INSPECTED-ALLY", "a healthy ally stays selected after the pointer leaves and can draw past the cap") {
	BarConfig config;
	config.max_bars = 1;
	constexpr int inspectedAlly = 15;
	constexpr int laterSelected = 2;
	const std::vector<int> visible{81, inspectedAlly, 55, laterSelected};
	constexpr int pointerOnGround = -1;

	for (bool inspecting : {false, true}) {
		BarState state;
		std::vector<int> read;
		VisitUntilCap(state, config, visible, pointerOnGround, [&](int id) {
			return id == laterSelected || (inspecting && id == inspectedAlly);
		}, [&](BarUnitFacts& unit) {
			read.push_back(unit.id);
			BarUnitFacts full = Own();
			full.id = unit.id;
			full.mine = unit.id != inspectedAlly;
			full.selected = unit.selected;
			full.hovered = unit.hovered;
			AddUnitBars(state, config, HudOptions{}, full);
		});
		const std::vector<int> expected = inspecting ? std::vector<int>{81, inspectedAlly, laterSelected} : std::vector<int>{81, laterSelected};
		KT1_CHECK(read == expected);
		KT1_CHECK_EQ(state.drawn, static_cast<int>(expected.size()));
		KT1_CHECK_EQ(state.instances.size(), expected.size() * 2);
	}
}

KT1_CASE("BARS-COUNTDOWN-OVERLAP", "the later overlapping rectangle is submitted after both preceding countdowns") {
	BarState state;
	BarUnitFacts first = Own();
	first.id = 41;
	first.selfDestructSeconds = 3.0f;
	AddUnitBars(state, BarConfig{}, HudOptions{}, first);
	BarUnitFacts glyphOnly = first;
	glyphOnly.id = 2;
	glyphOnly.mine = false; // An allied unit with no health stack can still have a countdown.
	AddUnitBars(state, BarConfig{}, HudOptions{}, glyphOnly);
	BarUnitFacts later = Own();
	later.id = 99;
	later.screen[1] = 309; // Its background crosses the first countdown's anchor.
	AddUnitBars(state, BarConfig{}, HudOptions{}, later);

	std::vector<int> sequence;
	DrawInOrder(state, [&](int firstSlot, int count) {
		KT1_CHECK_EQ(count, 2);
		sequence.push_back(firstSlot);
	}, [&](const BarText& text) {
		sequence.push_back(-text.unit); // Glyphs are negative, range starts nonnegative.
	});
	const std::vector<int> expected{0, -41, -2, 2};
	KT1_CHECK(sequence == expected);
	KT1_CHECK_EQ(state.texts.size(), size_t(2));
	KT1_CHECK_EQ(state.texts[0].rectangleEnd, 2);
	KT1_CHECK_EQ(state.texts[1].rectangleEnd, 2);
	const auto& overlap = state.instances[2].rect;
	const BarText& text = state.texts[0];
	KT1_CHECK(overlap[0] < text.x && overlap[2] > text.x && overlap[1] < text.y && overlap[3] > text.y);
}
