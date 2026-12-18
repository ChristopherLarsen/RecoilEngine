/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the in-world status bars and marks (BarState.h), ported from hud_bars.lua as the Lua has it (UNITDRAW D11;
// port, then correct). Rectangles are appended in the widget's gl.Rect order.

#include "BarState.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace KT1::Core::UnitBars {

namespace {

constexpr float TEXT_EPS = 1e-6f;   // DESIGN (the Lua's): math.ceil(sd - 1e-6)
constexpr float HALF = 0.5f;        // DESIGN (the Lua's): math.floor(v + 0.5) snaps to whole px
constexpr size_t RECTS_PER_UNIT = 8;   // DESIGN: reserve, the most bar rectangles one unit takes

float Round(float v) { return std::floor(v + HALF); }   // Lua: math.floor(v + 0.5)
float Clamp01(float v) { return std::max(0.0f, std::min(1.0f, v)); }

void Rect(BarState& s, float x0, float y0, float x1, float y1, const float rgb[3], float alpha) {
	BarInstance b;
	b.rect[0] = x0; b.rect[1] = y0; b.rect[2] = x1; b.rect[3] = y1;
	b.colour[0] = rgb[0]; b.colour[1] = rgb[1]; b.colour[2] = rgb[2]; b.colour[3] = alpha;
	s.instances.push_back(b);
}

// Lua Bar(x, y, w, h, frac, col, a)
void Bar(BarState& s, const BarConfig& c, float x, float y, float w, float h, float frac, const float rgb[3], float a) {
	const float black[3] = {0.0f, 0.0f, 0.0f};
	const float e = c.border;
	Rect(s, x - e, y - e, x + w + e, y + h + e, black, c.background_alpha * a);
	Rect(s, x, y, x + w * Clamp01(frac), y + h, rgb, c.fill_alpha * a);
}

// Lua HealthCol(b): a chosen colour-vision palette, else the bars' own
const float* HealthColour(const BarConfig& c, const IconLexicon::HudOptions& o, HealthBand b) {
	switch (b) {
		case HealthBand::Healthy: return o.paletteChosen ? o.healthy : c.healthy;
		case HealthBand::Damaged: return o.paletteChosen ? o.damaged : c.damaged;
		default: return o.paletteChosen ? o.critical : c.critical;
	}
}

bool Allowed(const IconLexicon::HudOptions& o, const BarUnitFacts& u) {
	if (o.hidden || (!o.bars && !u.hovered)) return false;
	return u.allied || ((o.enemyBars || u.hovered) && u.seen);
}

// After the visibility check an enemy gets a stack even at full health.
bool HealthStack(const BarUnitFacts& u) {
	return !u.allied || u.mine || u.selected || u.hovered || u.health < u.maxHealth ||
	       u.buildProgress < 1.0f || u.upgrading || u.work >= 0.0f || u.reloading;
}

} // namespace

void BarState::Init(int32_t maxBars) {
	instances.reserve(static_cast<size_t>(std::max(0, maxBars)) * RECTS_PER_UNIT);
	texts.reserve(static_cast<size_t>(std::max(0, maxBars)));
	Begin();
}

void BarState::Begin() {
	instances.clear();
	texts.clear();
	drawn = 0;
	fuels = 0;
	healthShown.clear();
}

void ReadFuel(BarUnitFacts& u, float capacity, float low, bool known, float fuel, bool lit) {
	// Own aircraft start full before their first gauge update. A private enemy gauge is unknown.
	u.hasFuel = capacity > 0.0f && (known || u.allied);
	if (!u.hasFuel) return;
	u.fuel = known ? Clamp01(fuel / capacity) : 1.0f;
	u.fuelLow = u.fuel <= 0.0f || u.fuel < low;
	u.fuelFlash = u.fuel <= 0.0f && lit;
}

HealthBand StoreBand(float fill) {
	constexpr float STORE_LOW = 0.12f;    // DESIGN (2026-12-11): red below this share
	constexpr float STORE_FULL = 0.88f;   // DESIGN (2026-12-11): green from this share on
	if (fill < STORE_LOW) return HealthBand::Critical;
	return fill < STORE_FULL ? HealthBand::Damaged : HealthBand::Healthy;
}

// Lua BarHideZoom: BAR_HIDE_ZOOM * DetailOpt.Current("bars")
float HideZoom(const BarConfig& config, float detailFactor) { return config.hide_zoom * detailFactor; }

// Lua Pass: hud.hidden or not On() -> 0; CamZoom() >= BarHideZoom() -> 0
bool BarsShown(const BarConfig& config, const IconLexicon::HudOptions& options, float cameraZoom, float detailFactor) {
	if (options.hidden || !options.bars) return false;
	return cameraZoom < HideZoom(config, detailFactor);
}

// Lua ZoomLook(d): math.max(MIN_K, math.min(MAX_K, REF_DIST / math.max(d, 1)))
float SizeFactor(const BarConfig& config, float distance) {
	return std::max(config.min_factor, std::min(config.max_factor, config.ref_distance / std::max(distance, 1.0f)));
}

// Lua Band(f)
HealthBand BandOf(const BarConfig& config, float fraction) {
	if (fraction >= config.healthy_from) return HealthBand::Healthy;
	return (fraction >= config.damaged_from) ? HealthBand::Damaged : HealthBand::Critical;
}

bool ShowsBars(const IconLexicon::HudOptions& options, const BarUnitFacts& unit) {
	return Allowed(options, unit) && HealthStack(unit);
}

float SiteTrackWidth(const BarConfig& c, float uiScale, float projected) {
	return Round(std::max(c.site_width[0] * uiScale, std::min(c.site_width[1] * uiScale, projected)));
}

bool UnderCap(const BarState& state, const BarConfig& config, const BarUnitFacts& unit) {
	return state.drawn < config.max_bars || unit.selected || unit.hovered;
}

void AddUnitBars(BarState& s, const BarConfig& c, const IconLexicon::HudOptions& o, const BarUnitFacts& u) {
	if (!(u.maxHealth > 0.0f) || !Allowed(o, u)) return;
	const bool show = HealthStack(u);
	const bool building = u.buildProgress < 1.0f;
	const bool countdown = u.allied && u.selfDestructSeconds >= 0.0f;   // Lua: sd = own and SelfdLeft(u)
	if (!(u.screen[2] < 1.0f) || !(show || u.veterancy > 0 || countdown)) return;
	const float a = 1.0f;   // Lua ZoomLook's opacity: always full (CAM-003 v4 R2, no fade)
	const float ks = SizeFactor(c, u.cameraDistance) * o.uiScale;
	const float W = Round(c.width * ks);
	const float H = std::max(c.height[1], Round(c.height[0] * ks));
	const float h2 = std::max(c.thin_height[1], Round(c.thin_height[0] * ks));
	const float x = Round(u.screen[0] - W * HALF), y = Round(u.screen[1]);
	const bool site = building && u.siteWidth > 0.0f;
	if (show && site) {   // first-minute 4: the build track as its own row above the health bar, ticked, in the site hue
		const float sw = SiteTrackWidth(c, o.uiScale, u.siteWidth);
		const float sh = std::max(c.thin_height[1], Round(c.site_height * ks));
		const float sx = Round(u.screen[0] - sw * HALF), sy = y + H + c.gap + c.border;
		Bar(s, c, sx, sy, sw, sh, u.buildProgress, c.site_fill, a);
		const float black[3] = {0.0f, 0.0f, 0.0f};
		const int ticks = static_cast<int>(c.site_ticks);
		for (int i = 1; i < ticks; ++i) {
			const float tx = Round(sx + sw * static_cast<float>(i) / static_cast<float>(ticks));
			Rect(s, tx, sy, tx + 1.0f, sy + sh, black, c.background_alpha * a);
		}
	}
	if (show) {
		s.healthShown.push_back(u.id);
		const float f = u.health / u.maxHealth;
		const HealthBand b = BandOf(c, f);
		Bar(s, c, x, y, W, H, f, HealthColour(c, o, b), a);
		if (b == HealthBand::Critical)   // R7: a marker besides the hue
			Rect(s, x - c.critical_mark[0] * ks, y, x - c.critical_mark[1] * ks, y + H, HealthColour(c, o, b), a);
		float yy = y - h2 - c.gap;
		if (u.hasShield) {               // R2: our shield; down = empty and dimmed
			const float sf = u.shieldUp ? Clamp01(u.shield) : 0.0f;
			Bar(s, c, x, yy, W, h2, sf, c.shield, u.shieldUp ? a : a * c.shield_down_alpha);
			if (!u.shieldUp) Rect(s, x, yy, x + W, yy + h2, c.shield, c.shield_track_alpha * a);
			yy = yy - h2 - c.gap;
		}
		if (u.hasFuel) {                 // SPC-012 fuel
			s.fuels += 1;
			Bar(s, c, x, yy, W, h2, u.fuelFlash ? 1.0f : u.fuel, u.fuelLow ? c.fuel_low : c.fuel, a);
			yy = yy - h2 - c.gap;
		}
		if (u.store >= 0.0f) {           // storage light, in the health colours
			Bar(s, c, x, yy, W, h2, 1.0f, HealthColour(c, o, StoreBand(u.store)), a);
			yy = yy - h2 - c.gap;
		}
		if (site) {}                     // the site track above carries the build progress
		else if (building || u.upgrading)     // progress beside the health bar
			Bar(s, c, x, yy, W, h2, building ? u.buildProgress : u.upgradeProgress, c.progress, a);
		else if (u.allied && u.work >= 0.0f)
			Bar(s, c, x, yy, W, h2, u.work, c.progress, a);
		else if (u.reloading)            // PARITY:06-018: the fire clock fills the progress bar over the reload
			Bar(s, c, x, yy, W, h2, Clamp01(u.reload), c.progress, a);
	}
	for (int i = 1; i <= u.veterancy; ++i) {   // R3: one mark per level
		const float mx = x + W + c.vet_offset * ks + static_cast<float>(i - 1) * c.vet_pitch * ks;
		Rect(s, mx, y, mx + c.vet_width * ks, y + H, c.veterancy, a);
	}
	if (countdown) {                   // whole seconds rounded up, above the bar
		BarText t;
		t.unit = u.id;
		t.rectangleEnd = static_cast<int32_t>(s.instances.size());
		t.seconds = static_cast<int32_t>(std::ceil(u.selfDestructSeconds - TEXT_EPS));
		t.x = u.screen[0];
		t.y = y + H + c.text_offset * ks;
		t.size = Round(c.text_size * ks);
		t.colour[0] = c.countdown[0]; t.colour[1] = c.countdown[1]; t.colour[2] = c.countdown[2];
		t.colour[3] = std::max(a, c.text_min_alpha);
		s.texts.push_back(t);
	}
	s.drawn += 1;
}

} // namespace KT1::Core::UnitBars
