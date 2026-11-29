/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Core/IconLexicon/BarState, engine-free: hud_bars.lua's Pass as rectangles (UNITDRAW D11; UI-GAP-002 v4 R1-R7,
// CAM-003 v4 R2, ORD-010 R4). Expected values are the widget's own arithmetic.

#include "../KT1Test.h"

#include <cmath>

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

KT1_CASE("BARS-ENEMY", "R4: an enemy only with enemy bars on and in sight now") {
	BarUnitFacts u = Own(50);
	u.mine = false; u.allied = false; u.seen = true;
	HudOptions o;
	KT1_CHECK(Draw(u, o).empty());
	o.enemyBars = true;
	KT1_CHECK_EQ(Draw(u, o).size(), size_t(2));
	u.seen = false;
	KT1_CHECK(Draw(u, o).empty());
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
