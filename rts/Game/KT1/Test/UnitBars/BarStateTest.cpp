/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/IconLexicon/BarState, engine-free: the original's life bars as rectangles (game-build docs/parity/unit-bars.md;
// UNITDRAW D11; UI-GAP-002 v4 R3/R5/R7, CAM-003 v4 R2, ORD-010 R4). Expected values are the original's arithmetic
// (DrawUnitLifebars): W = size * px, H = height * px, fills inset 1 px to f * (W - 1); the black
// reaches one px further out than the original's (owner 2027-01-01), so rows are H + 4 apart.

#include "../KT1Test.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "Game/KT1/Core/DrawHost/VisibleUnitOrder.h"
#include "Game/KT1/Core/IconLexicon/BarState.h"

using namespace KT1::Core::UnitBars;
using KT1::Core::IconLexicon::HudOptions;

namespace {

// 4 px an elmo: the default bar is 12 x 1 elmos = 48 x 4 px; left 500 - 24 = 476, health row 298..302 (y up), its black 475..525 x 297..303
BarUnitFacts Own(float hp = 100, float max = 100) {
	BarUnitFacts u;
	u.id = 7;
	u.mine = true;
	u.allied = true;
	u.seen = true;
	u.health = hp;
	u.maxHealth = max;
	u.screen[0] = 500; u.screen[1] = 300; u.screen[2] = 0.5f;
	u.pxPerElmo = 4;
	return u;
}

bool RectIs(const BarInstance& b, float x0, float y0, float x1, float y1) {
	return b.rect[0] == x0 && b.rect[1] == y0 && b.rect[2] == x1 && b.rect[3] == y1;
}

bool ColourIs(const BarInstance& b, const float rgb[3]) {
	return b.colour[0] == rgb[0] && b.colour[1] == rgb[1] && b.colour[2] == rgb[2] && b.colour[3] == 1.0f;
}

std::vector<BarInstance> Draw(const BarUnitFacts& u, HudOptions o = {}) {
	BarState s;
	s.Init(1);
	AddUnitBars(s, BarConfig{}, o, u);
	return s.instances;
}

// the fill of row r (0: health) for fraction f at the fixture's size
bool FillIs(const BarInstance& b, int r, float f) {
	const float top = 302 - 8 * r;
	return RectIs(b, 477, top - 3, 476 + f * 47, top - 1);
}

} // namespace

KT1_CASE("BARS-BANDS", "PARITY:BAR-CUT strict cutoffs: good above 0.75, medium above 0.25, else bad") {
	const BarConfig c;
	KT1_CHECK(BandOf(c, 1.0f) == HealthBand::Healthy);
	KT1_CHECK(BandOf(c, 0.76f) == HealthBand::Healthy);
	KT1_CHECK(BandOf(c, 0.75f) == HealthBand::Damaged);
	KT1_CHECK(BandOf(c, 0.26f) == HealthBand::Damaged);
	KT1_CHECK(BandOf(c, 0.25f) == HealthBand::Critical);
	KT1_CHECK(BandOf(c, 0.0f) == HealthBand::Critical);
}

KT1_CASE("BARS-COLOURS", "PARITY:BAR-COLOUR green, yellow, red health; orange work; opaque black backdrop") {
	const BarConfig c;
	auto r = Draw(Own(100));
	KT1_CHECK(r.size() == 2 && ColourIs(r[0], c.backdrop) && ColourIs(r[1], c.healthy));
	KT1_CHECK(c.healthy[0] == 0 && c.healthy[1] == 1 && c.healthy[2] == 0);
	r = Draw(Own(50));
	KT1_CHECK(ColourIs(r[1], c.damaged) && c.damaged[0] == 1 && c.damaged[1] == 1 && c.damaged[2] == 0);
	r = Draw(Own(25));
	KT1_CHECK(r.size() == 2 && ColourIs(r[1], c.critical));   // no marker without a chosen palette
	KT1_CHECK(c.progress[0] == 1 && c.progress[1] == 0.6f && c.progress[2] == 0);
}

KT1_CASE("BARS-CUT", "PARITY:BAR-LOD no bars at or beyond 200 map units times the detail factor (faf-re sim/CWldSession.cpp:735); hidden HUD or bars off: none") {
	const BarConfig c;
	HudOptions o;
	KT1_CHECK(BarsShown(c, o, 1599, 1));
	KT1_CHECK(!BarsShown(c, o, 1600, 1));
	KT1_CHECK(BarsShown(c, o, 2000, 2));
	o.bars = false;
	KT1_CHECK(!BarsShown(c, o, 100, 1));
	o.bars = true; o.hidden = true;
	KT1_CHECK(!BarsShown(c, o, 100, 1));
}

KT1_CASE("BARS-GEOMETRY", "PARITY:BAR-ROW centred on the anchor, backdrop then fill inset 1 px to f * (W - 1), max(2, H - 1) deep") {
	auto r = Draw(Own());
	KT1_CHECK_EQ(r.size(), size_t(2));
	KT1_CHECK(RectIs(r[0], 475, 297, 525, 303));
	KT1_CHECK(FillIs(r[1], 0, 1));
	r = Draw(Own(50));
	KT1_CHECK(FillIs(r[1], 0, 0.5f));
	BarUnitFacts u = Own();
	u.screen[0] = 500.7f; u.screen[1] = 299.2f;   // the anchor snaps: x down, y up (the original floors y down)
	r = Draw(u);
	KT1_CHECK(RectIs(r[0], 475, 297, 525, 303));
}

KT1_CASE("BARS-WORLD-SIZE", "PARITY:BAR-SIZE the def's LifeBar size and height in elmos, times px per elmo; no UI scale") {
	BarUnitFacts u = Own();
	u.barSize = 36;     // UEB0101 LifeBarSize 4.5 MU
	u.barHeight = 0.6f; // LifeBarHeight 0.075 MU
	u.pxPerElmo = 2;
	HudOptions o;
	o.uiScale = 2.0f;   // the original has no UI factor on world bars
	const auto r = Draw(u, o);
	KT1_CHECK_EQ(r.size(), size_t(2));
	KT1_CHECK(r[0].rect[0] == 463 && r[0].rect[2] == 537);
	KT1_CHECK(r[0].rect[3] - r[0].rect[1] == 5 && r[1].rect[3] - r[1].rect[1] == 1);   // a one px fill and two px of black on each side
	u.pxPerElmo = 1;    // further away: half the size
	KT1_CHECK(Draw(u, o)[0].rect[2] == 519);
	u.pxPerElmo = 0;    // no size: nothing drawn
	KT1_CHECK(Draw(u, o).empty());
}

KT1_CASE("BARS-ZOOM-CAP", "owner 2026-12-26: close up a bar stops growing; the same bar further out is untouched") {
	BarUnitFacts u = Own();
	u.viewHeight = 1080;
	KT1_CHECK(RectIs(Draw(u)[0], 475, 297, 525, 303));   // 4 px an elmo, under the limit of 1080 / 80 = 13.5
	const auto size = [&](float px, float view, int axis) {
		u.pxPerElmo = px;
		u.viewHeight = view;
		const auto r = Draw(u);
		return r[0].rect[axis + 2] - r[0].rect[axis];
	};
	KT1_CHECK(size(36, 1080, 0) == 164 && size(36, 1080, 1) == 16 && size(400, 1080, 0) == 164);
	KT1_CHECK(size(97, 2880, 0) == 434 && size(97, 2880, 1) == 38);   // the owner's screenshot: 1160 x 97 px before
	u.barSize = 160;    // the widest bar of the roster, 20 map units: held by the share of the view
	u.barHeight = 8;
	KT1_CHECK(size(36, 1080, 0) == 164 && size(36, 1080, 1) == 16);
}

KT1_CASE("BARS-OUTLINE", "owner 2027-01-01: 2 px of black on all four sides of every row, 1 px round a fill one px deep") {
	int thin = 0, thick = 0;
	for (const float px: {0.7f, 1.3f, 4.0f, 9.7f}) for (const float y: {299.2f, 300.0f}) {
		BarUnitFacts u = Own();
		u.screen[1] = y;
		u.pxPerElmo = px;
		u.hasFuel = true;
		u.fuel = 1;
		const auto r = Draw(u);
		KT1_CHECK_EQ(r.size(), size_t(4));
		for (size_t i = 0; i < 2; ++i) {
			const auto &black = r[i].rect, &fill = r[i + 2].rect;
			const float rim = (fill[3] - fill[1] <= 1) ? 1 : 2;
			(rim == 1 ? thin : thick) += 1;
			KT1_CHECK(fill[0] - black[0] == rim && black[2] - fill[2] == rim && black[3] - fill[3] == rim && fill[1] - black[1] == rim);
			KT1_CHECK(fill[3] > fill[1] && fill[2] > fill[0]);
		}
		KT1_CHECK_EQ(r[0].rect[1] - r[1].rect[3], 2.0f);   // the rows stay apart
	}
	KT1_CHECK(thin > 0 && thick > 0);
}

KT1_CASE("BARS-UNDER-ICON", "a bar whose unit shows its strategic icon starts below the icon's foot") {
	BarUnitFacts u = Own();
	u.iconFoot = 290;
	KT1_CHECK(RectIs(Draw(u)[0], 475, 282, 525, 288));
	u.iconFoot = 320;   // the bar hangs lower already
	KT1_CHECK(RectIs(Draw(u)[0], 475, 297, 525, 303));
}

KT1_CASE("BARS-ALLY", "PARITY:BAR-VIS allied units always show, at full health and unselected too") {
	BarUnitFacts u = Own();
	u.mine = false;
	KT1_CHECK(ShowsBars(HudOptions{}, u));
	KT1_CHECK_EQ(Draw(u).size(), size_t(2));
}

KT1_CASE("BARS-ENEMY", "R4: an enemy in sight is shown by the enemy bars option or on hover") {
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
	KT1_CHECK(!ShowsBars(o, u) && Draw(u, o).empty());
}

KT1_CASE("RND-006-H2", "RND-006 v5: below the cut an enemy's bar needs the pointer or the enemy bars option") {
	const BarConfig c;
	BarUnitFacts enemy = Own(50);
	enemy.mine = enemy.allied = false;
	HudOptions off, on;
	on.enemyBars = true;
	KT1_CHECK(BarsShown(c, off, c.hide_zoom * 0.5f, 1.0f));
	KT1_CHECK(!off.enemyBars && Draw(enemy, off).empty());
	KT1_CHECK_EQ(Draw(enemy, on).size(), size_t(2));
	enemy.hovered = true;
	KT1_CHECK_EQ(Draw(enemy, off).size(), size_t(2));
}

KT1_CASE("RND-006-H3", "RND-006 v5: a selected own unit below the cut has its bar, the same as an unselected one") {
	const BarConfig c;
	BarUnitFacts plain = Own(), picked = Own();
	picked.selected = true;
	KT1_CHECK(BarsShown(c, HudOptions(), c.hide_zoom * 0.5f, 1.0f));
	const auto a = Draw(plain), b = Draw(picked);
	KT1_CHECK(a.size() == 2 && b.size() == 2);
	KT1_CHECK(std::equal(std::begin(a[0].rect), std::end(a[0].rect), std::begin(b[0].rect)));
}

KT1_CASE("BARS-ATTACHED", "18-045: mounted units follow the option and stowed units never show") {
	BarOptions o;
	KT1_CHECK(o.ShowsAttachment(false) && !o.ShowsAttachment(true));
	o.attachedBars = false;
	KT1_CHECK(!o.ShowsAttachment(false) && !o.ShowsAttachment(true));
}

KT1_CASE("BARS-FACTORY", "PARITY:BAR-ROW a producing factory: health, then work 8 px lower; backdrops first") {
	BarUnitFacts u = Own();
	u.work = 0.25f;
	const auto r = Draw(u);
	KT1_CHECK_EQ(r.size(), size_t(4));
	KT1_CHECK(RectIs(r[0], 475, 297, 525, 303) && RectIs(r[1], 475, 289, 525, 295));
	KT1_CHECK(FillIs(r[2], 0, 1) && FillIs(r[3], 1, 0.25f));
	KT1_CHECK(ColourIs(r[3], BarConfig{}.progress));
	u.work = 0;         // no work done yet: no row, as the original's "above 0"
	KT1_CHECK_EQ(Draw(u).size(), size_t(2));
}

KT1_CASE("BARS-BEING-BUILT", "PARITY:BAR-ROW a unit under construction shows its health row only") {
	BarUnitFacts u = Own(10);   // health grows with the build; no build-progress row
	const auto r = Draw(u);
	KT1_CHECK_EQ(r.size(), size_t(2));
	KT1_CHECK(FillIs(r[1], 0, 0.1f) && ColourIs(r[1], BarConfig{}.critical));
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
	KT1_CHECK(r.size() == 4 && FillIs(r[3], 1, 0.25f));
	work.reclaimLeft = 0;
	KT1_CHECK(work.Progress() < 0);
	work.captured = 0.625f;
	KT1_CHECK(work.Progress() == 0.625f);
	u.mine = u.allied = false;
	u.hovered = true;
	KT1_CHECK(Draw(u).size() == 2);   // even hovering a visible enemy gives no work bar
}

KT1_CASE("BARS-FUEL", "PARITY:BAR-FUEL no shield: the larger of fuel and work; an empty tank blinks a full warning row") {
	const BarConfig c;
	BarUnitFacts u = Own();
	ReadFuel(u, 120, false, 0, true);
	KT1_CHECK(u.hasFuel && u.fuel == 1 && !u.fuelFlash);   // own aircraft before the first gauge: full
	ReadFuel(u, 120, true, 60, true);
	u.work = 0.75f;
	auto r = Draw(u);
	KT1_CHECK(r.size() == 4 && FillIs(r[3], 1, 0.75f) && ColourIs(r[3], c.progress));
	u.work = 0.25f;
	r = Draw(u);
	KT1_CHECK(r.size() == 4 && FillIs(r[3], 1, 0.5f) && ColourIs(r[3], c.fuel));
	u.work = -1;
	ReadFuel(u, 120, true, 0, true);
	r = Draw(u);
	KT1_CHECK(u.fuelFlash && r.size() == 4 && FillIs(r[3], 1, 1) && ColourIs(r[3], c.fuel_low));
	ReadFuel(u, 120, true, 0, false);
	KT1_CHECK(!u.fuelFlash && Draw(u).size() == 2);   // the dark half: an empty row is not drawn
	u.mine = u.allied = false;
	u.hovered = true;
	ReadFuel(u, 120, false, 0, false);   // a private enemy gauge is unknown: no fuel row
	KT1_CHECK(!u.hasFuel);
}

KT1_CASE("BARS-OTHER-ARMY", "UI5c: an ally's or an enemy's bar is its health alone (faf-re sim/ReconBlip.cpp:985-1016, 1318-1360)") {
	BarUnitFacts u = Own();
	u.hasShield = u.shieldUp = true; u.shield = 0.5f;
	u.hasFuel = true; u.fuel = 0.5f;
	u.work = 0.25f;
	u.reloading = true; u.reload = 0.5f;
	KT1_CHECK_EQ(Draw(u).size(), size_t(6));          // our own: health, shield, fuel
	u.mine = false;                                   // an ally's
	KT1_CHECK_EQ(Draw(u).size(), size_t(2));
	u.hasFuel = u.hasShield = false;
	KT1_CHECK_EQ(Draw(u).size(), size_t(2));          // its work neither
	u.fuelFlash = u.hasFuel = true; u.fuel = 0.0f;
	KT1_CHECK_EQ(Draw(u).size(), size_t(2));          // nor an empty tank's warning
	u.allied = false; u.hovered = true;               // an enemy's
	KT1_CHECK_EQ(Draw(u).size(), size_t(2));
	BarUnitFacts ghost = Own();                       // a structure ghost keeps the build fraction last seen
	ghost.mine = ghost.allied = false; ghost.hovered = true;
	ghost.ghostBuild = 0.5f;
	KT1_CHECK_EQ(Draw(ghost).size(), size_t(4));
}

KT1_CASE("BARS-FUEL-BLINK", "PARITY:BAR-FUEL lit while fmod(ticks * 0.1, 1) is above 0.5") {
	const BarConfig c;
	KT1_CHECK(!FuelBlinkLit(c, 0));
	KT1_CHECK(!FuelBlinkLit(c, 4));
	KT1_CHECK(FuelBlinkLit(c, 5.5));
	KT1_CHECK(FuelBlinkLit(c, 9.9));
	KT1_CHECK(!FuelBlinkLit(c, 10));
}

KT1_CASE("BARS-SHIELD", "PARITY:BAR-ROW a shield is row 2; row 3 is fuel where there is a tank, else work") {
	const BarConfig c;
	BarUnitFacts u = Own();
	u.hasShield = true; u.shieldUp = true; u.shield = 0.5f;
	u.work = 0.25f;
	auto r = Draw(u);
	KT1_CHECK_EQ(r.size(), size_t(6));
	KT1_CHECK(RectIs(r[2], 475, 281, 525, 287));
	KT1_CHECK(FillIs(r[4], 1, 0.5f) && ColourIs(r[4], c.shield));
	KT1_CHECK(FillIs(r[5], 2, 0.25f) && ColourIs(r[5], c.progress));
	u.hasFuel = true; u.fuel = 0.75f;
	r = Draw(u);
	KT1_CHECK(r.size() == 6 && FillIs(r[5], 2, 0.75f) && ColourIs(r[5], c.fuel));
	u.shieldUp = false;   // a down shield has no row; the larger of fuel and work moves up
	r = Draw(u);
	KT1_CHECK(r.size() == 4 && FillIs(r[3], 1, 0.75f) && ColourIs(r[3], c.fuel));
}

KT1_CASE("BARS-FIRE-CLOCK", "06-018: a reloading fire-clock weapon fills the work lane; real work wins") {
	BarUnitFacts u = Own();
	u.reloading = true; u.reload = 0.25f;
	auto r = Draw(u);
	KT1_CHECK(r.size() == 4 && FillIs(r[3], 1, 0.25f));
	u.work = 0.5f;
	r = Draw(u);
	KT1_CHECK(r.size() == 4 && FillIs(r[3], 1, 0.5f));
}

KT1_CASE("BARS-CRITICAL-PALETTE", "R7: with a colour-vision palette a bad unit also gets the marker left of the bar") {
	HudOptions o;
	o.paletteChosen = true;
	const auto r = Draw(Own(20), o);
	KT1_CHECK_EQ(r.size(), size_t(3));
	KT1_CHECK(RectIs(r[2], 471, 298, 473, 302));
}

KT1_CASE("BARS-COUNTDOWN", "ORD-010 R4: the self-destruct seconds, rounded up, above the bar") {
	BarState s;
	s.Init(1);
	BarUnitFacts u = Own();
	u.selfDestructSeconds = 2.2f;
	AddUnitBars(s, BarConfig{}, HudOptions{}, u);
	KT1_CHECK_EQ(s.texts.size(), size_t(1));
	KT1_CHECK_EQ(s.texts[0].seconds, 3);
	KT1_CHECK(s.texts[0].x == 500 && s.texts[0].y == 307 && s.texts[0].size == 12);
	u.selfDestructSeconds = 3.0f;
	AddUnitBars(s, BarConfig{}, HudOptions{}, u);
	KT1_CHECK_EQ(s.texts[1].seconds, 3);
	KT1_CHECK_EQ(s.drawn, 2);
}

KT1_CASE("BARS-COUNTDOWN-CANCEL", "PARITY:SELFD-TEXT: orange colour, 'Cancelled' fading over 1 s after a cancel, hidden when zoomed far out") {
	const BarConfig c{};
	KT1_CHECK(c.countdown[0] == 1.0f && c.countdown[1] > 0.49f && c.countdown[1] < 0.51f && c.countdown[2] == 0.0f);
	BarState s;
	s.Init(1);
	BarUnitFacts u = Own();
	u.selfDestructCancelAge = 0.25f;
	AddUnitBars(s, c, HudOptions{}, u);
	KT1_CHECK_EQ(s.texts.size(), size_t(1));
	KT1_CHECK(s.texts[0].cancelled && s.texts[0].colour[3] == 0.75f);
	u.selfDestructCancelAge = 1.0f;   // faded out: no word
	AddUnitBars(s, c, HudOptions{}, u);
	KT1_CHECK_EQ(s.texts.size(), size_t(1));
	u.selfDestructCancelAge = 0.5f;   // a fresh countdown wins over the old cancel
	u.selfDestructSeconds = 4.0f;
	AddUnitBars(s, c, HudOptions{}, u);
	KT1_CHECK(!s.texts[1].cancelled && s.texts[1].seconds == 4);
	KT1_CHECK(CountdownShown(c, c.countdown_hide_zoom - 1.0f, 1.0f));
	KT1_CHECK(!CountdownShown(c, c.countdown_hide_zoom, 1.0f));
	KT1_CHECK(c.countdown_hide_zoom < c.hide_zoom);
}

KT1_CASE("BARS-BEHIND", "a point behind the camera (depth 1 or more) draws nothing") {
	BarUnitFacts u = Own();
	u.screen[2] = 1.0f;
	KT1_CHECK(Draw(u).empty());
}

KT1_CASE("BARS-NO-CAP", "UI5c: every unit in view has its bars, as in the original (faf-re sim/CWldSession.cpp:12690-12710)") {
	const BarConfig c;
	BarState s;
	s.Init(1);
	for (int i = 0; i < 1000; ++i) {
		const BarUnitFacts u = Own();
		KT1_CHECK(UnderCap(s, c, u));
		AddUnitBars(s, c, HudOptions{}, u);
	}
	KT1_CHECK_EQ(s.drawn, 1000);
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

KT1_CASE("BARS-INSPECTED-ALLY", "an inspected ally stays selected after the pointer leaves and can draw past the cap") {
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
	glyphOnly.screen[0] = 900; // Elsewhere: its bars sit before its own countdown.
	AddUnitBars(state, BarConfig{}, HudOptions{}, glyphOnly);
	BarUnitFacts later = Own();
	later.id = 99;
	later.screen[1] = 306; // Its backdrop crosses the first countdown's anchor.
	AddUnitBars(state, BarConfig{}, HudOptions{}, later);

	std::vector<int> sequence;
	DrawInOrder(state, [&](int firstSlot, int count) {
		KT1_CHECK_EQ(count, 2);
		sequence.push_back(firstSlot);
	}, [&](const BarText& text) {
		sequence.push_back(-text.unit); // Glyphs are negative, range starts nonnegative.
	});
	const std::vector<int> expected{0, -41, 2, -2, 4};
	KT1_CHECK(sequence == expected);
	KT1_CHECK_EQ(state.texts.size(), size_t(2));
	KT1_CHECK_EQ(state.texts[0].rectangleEnd, 2);
	KT1_CHECK_EQ(state.texts[1].rectangleEnd, 4);
	const auto& overlap = state.instances[4].rect;
	const BarText& text = state.texts[0];
	KT1_CHECK(overlap[0] < text.x && overlap[2] > text.x && overlap[1] < text.y && overlap[3] > text.y);
}

// ---- RND-006 v5 acceptance rows, run against the bar rules (R9) ----
KT1_CASE("RND-006-H2-R9", "R9: an enemy in sight below the cut: no bar; a bar while the pointer is on it; a bar always with the option on") {
	const BarConfig c;
	BarUnitFacts u = Own(50);
	u.mine = false; u.allied = false; u.seen = true;
	HudOptions o;                                   // enemy-bars option off
	KT1_CHECK(BarsShown(c, o, 1000, 1));            // below bar_hide_zoom, so only the unit's own rule decides
	KT1_CHECK(!ShowsBars(o, u) && Draw(u, o).empty());
	u.hovered = true;                               // the pointer is on it
	KT1_CHECK(ShowsBars(o, u) && Draw(u, o).size() == 2);
	u.hovered = false;
	o.enemyBars = true;                             // option on: always
	KT1_CHECK(ShowsBars(o, u) && Draw(u, o).size() == 2);
}

KT1_CASE("RND-006-H3-R9", "R9: a selected own unit below the cut carries a bar and is never thinned out by the cap") {
	BarConfig c;
	HudOptions o;
	BarUnitFacts u = Own();                         // full health, own
	u.selected = true;
	KT1_CHECK(BarsShown(c, o, 1000, 1));
	KT1_CHECK(ShowsBars(o, u) && Draw(u, o).size() == 2);
	BarState s;
	c.max_bars = 300;
	s.drawn = c.max_bars;                           // a cap that is reached
	KT1_CHECK(UnderCap(s, c, u));                   // selected: still drawn
	u.selected = false;
	KT1_CHECK(!UnderCap(s, c, u));                  // an ordinary unit is cut
}
