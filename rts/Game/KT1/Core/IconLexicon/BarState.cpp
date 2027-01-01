/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the in-world status bars and marks (BarState.h): the original's life bars (game-build docs/parity/unit-bars.md;
// UNITDRAW D11). Per unit, every row's backdrop, then the fills, as the original draws them.

#include "BarState.h"

#include "Game/KT1/Core/HudMarks/ZoomCap.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace KT1::Core::UnitBars {
namespace {

constexpr float TEXT_EPS = 1e-6f;   // DESIGN (the Lua's): math.ceil(sd - 1e-6)
constexpr float HALF = 0.5f;        // PARITY:BAR-ROW the bar is centred on the anchor
constexpr size_t RECTS_PER_UNIT = 8;   // DESIGN: reserve, the most bar rectangles one unit takes
constexpr int MAX_ROWS = 3;         // PARITY:BAR-ROW health, then at most two more

float Clamp01(float v) { return std::max(0.0f, std::min(1.0f, v)); }

void Rect(BarState& s, float x0, float y0, float x1, float y1, const float rgb[3], float alpha) {
	BarInstance b;
	b.rect[0] = x0; b.rect[1] = y0; b.rect[2] = x1; b.rect[3] = y1;
	b.colour[0] = rgb[0]; b.colour[1] = rgb[1]; b.colour[2] = rgb[2]; b.colour[3] = alpha;
	s.instances.push_back(b);
}

// a chosen colour-vision palette, else the original's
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

struct Row {
	float fraction = 0.0f;
	const float* colour = nullptr;
};

// PARITY:BAR-ROW rows two and three: shield, then fuel or work; without a shield the larger of fuel and work.
// An empty tank on the lit half of its blink is a full warning row. A row is drawn only above 0, and the third only
// after the second.
// PARITY:BAR-VIS (UI5c) only the units of the army in focus are drawn directly (faf-re unit/core/Unit.cpp:14277-14283); an ally's
// or an enemy's bar is its recon copy's, which is never given a shield, fuel or work value (sim/ReconBlip.cpp:985-1016,
// 1318-1360): its health alone. A structure ghost keeps its frozen build fraction.
int ExtraRows(const BarConfig& c, const BarUnitFacts& u, Row (&rows)[MAX_ROWS - 1]) {
	if (!u.mine && !(u.ghostBuild > 0.0f)) return 0;
	const float fuel = u.hasFuel ? u.fuel : -1.0f;   // the original's no-fuel-lane sentinel
	float work = std::max(0.0f, u.mine ? u.work : u.ghostBuild);   // PARITY: a ghost's frozen build fraction
	if (u.mine && u.work < 0.0f && u.reloading) work = Clamp01(u.reload);   // PARITY:06-018
	const bool warn = u.hasFuel && !(fuel > 0.0f) && u.fuelFlash;
	const float shield = (u.hasShield && u.shieldUp) ? u.shield : 0.0f;
	Row second, third;
	if (shield > 0.0f) {
		second = {shield, c.shield};
		if (!u.hasFuel) third = {work, c.progress};
		else third = warn ? Row{1.0f, c.fuel_low} : Row{fuel, c.fuel};
	} else {
		second = (fuel > work) ? Row{fuel, c.fuel} : Row{work, c.progress};
		if (warn) second = {1.0f, c.fuel_low};
	}
	second.fraction = Clamp01(second.fraction);
	third.fraction = Clamp01(third.fraction);
	int n = 0;
	if (second.fraction > 0.0f) {
		rows[n++] = second;
		if (third.fraction > 0.0f) rows[n++] = third;
	}
	return n;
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

void ReadFuel(BarUnitFacts& u, float capacity, bool known, float fuel, bool lit) {
	// Own aircraft start full before their first gauge update. A private enemy gauge is unknown.
	u.hasFuel = capacity > 0.0f && (known || u.allied);
	if (!u.hasFuel) return;
	u.fuel = known ? Clamp01(fuel / capacity) : 1.0f;
	u.fuelFlash = u.fuel <= 0.0f && lit;
}

bool FuelBlinkLit(const BarConfig& config, double ticks) {
	return std::fmod(ticks * static_cast<double>(config.fuel_blink_rate), 1.0) > HALF;
}

// Lua BarHideZoom: BAR_HIDE_ZOOM * DetailOpt.Current("bars")
float HideZoom(const BarConfig& config, float detailFactor) { return config.hide_zoom * detailFactor; }

bool CountdownShown(const BarConfig& config, float cameraZoom, float detailFactor) {
	return cameraZoom < config.countdown_hide_zoom * detailFactor;
}

bool BarsShown(const BarConfig& config, const IconLexicon::HudOptions& options, float cameraZoom, float detailFactor) {
	if (options.hidden || !options.bars) return false;
	return cameraZoom < HideZoom(config, detailFactor);
}

// PARITY:BAR-CUT strict: good above 0.75, medium above 0.25, else bad
HealthBand BandOf(const BarConfig& config, float fraction) {
	if (fraction > config.good_cutoff) return HealthBand::Healthy;
	return (fraction > config.bad_cutoff) ? HealthBand::Damaged : HealthBand::Critical;
}

bool ShowsBars(const IconLexicon::HudOptions& options, const BarUnitFacts& unit) {
	return unit.maxHealth > 0.0f && Allowed(options, unit);
}

bool UnderCap(const BarState& state, const BarConfig& config, const BarUnitFacts& unit) {
	return config.max_bars <= 0 || state.drawn < config.max_bars || unit.selected || unit.hovered;
}

void AddUnitBars(BarState& s, const BarConfig& c, const IconLexicon::HudOptions& o, const BarUnitFacts& u) {
	if (!ShowsBars(o, u) || !(u.screen[2] < 1.0f) || !(u.pxPerElmo > 0.0f)) return;
	const float a = 1.0f;   // PARITY:BAR-COLOUR opaque, no fade
	// PARITY:BAR-SIZE world size at the unit's depth; the anchor snapped to whole px (y down in the original: floor there)
	// DESIGN (owner 2026-12-26): close up it stops growing (ZoomCap.h)
	const float scale = HudMarks::CapScale(u.pxPerElmo, u.viewHeight, HudMarks::BAR_TALL);
	float W = (u.barSize > 0.0f ? u.barSize : c.width) * scale;
	float H = (u.barHeight > 0.0f ? u.barHeight : c.height) * scale;
	if (u.viewHeight > 0.0f) {
		W = std::min(W, HudMarks::WIDEST * u.viewHeight);
		H = std::min(H, HudMarks::DEEPEST * u.viewHeight);
	}
	W = std::max(1.0f, std::round(W));     // DESIGN: whole px, so the outline is as thick on every side
	H = std::max(1.0f, std::round(H));
	const float fillDepth = std::max(c.min_fill, H - c.gap + 1.0f);
	const bool thin = fillDepth - c.inset <= 1.0f;           // one px of colour
	const float rim = std::max(0.0f, (thin ? std::min(c.outline, c.outline_thin) : c.outline) - c.inset);   // the black outside the original's row
	const float left = std::floor(u.screen[0]) - std::floor(W * HALF);
	float top = std::ceil(u.screen[1]) + std::floor(H * HALF);   // y up: the top edge of the health row
	if (u.iconFoot > 0.0f) top = std::min(top, std::floor(u.iconFoot) - c.gap - rim);   // DESIGN: below the unit's icon, never on it
	Row rows[MAX_ROWS - 1];
	const int extra = ExtraRows(c, u, rows);
	// PARITY:BAR-ROW fills: from one px in to f * (W - 1); one px down to max(2, H - 1)
	const float track = W - 1.0f;
	const float depth = std::max(H, fillDepth + c.inset);    // the row under the fill, also where the fill is deeper than the row
	const float pitch = depth + 2.0f * rim + c.gap;
	s.healthShown.push_back(u.id);
	for (int r = 0; r <= extra; ++r)   // PARITY:BAR-ROW backdrops first
		Rect(s, left - rim, top - r * pitch - depth - rim, left + W + rim, top - r * pitch + rim, c.backdrop, c.backdrop[3] * a);
	auto fill = [&](int r, float f, const float rgb[3]) {
		const float rowTop = top - r * pitch;
		Rect(s, left + c.inset, rowTop - fillDepth, left + f * track, rowTop - c.inset, rgb, a);
	};
	float f = u.health / u.maxHealth;
	f = (f < 1.0f) ? std::max(0.0f, f) : 1.0f;   // a NaN ratio reads full, as the original's compares
	const HealthBand b = BandOf(c, f);
	fill(0, f, HealthColour(c, o, b));
	for (int r = 0; r < extra; ++r) fill(r + 1, rows[r].fraction, rows[r].colour);
	if (u.mine && u.hasFuel) s.fuels += 1;
	const float rowBottom = top - H;
	if (o.paletteChosen && b == HealthBand::Critical)   // REQ UI-GAP-002 v4 R7: a marker besides the hue
		Rect(s, left - rim - c.critical_mark[0], rowBottom, left - rim - c.critical_mark[1], top, HealthColour(c, o, b), a);
	const bool counting = u.selfDestructSeconds >= 0.0f;
	const bool cancelled = !counting && u.selfDestructCancelAge >= 0.0f && u.selfDestructCancelAge < c.countdown_cancel_s;
	if (u.allied && (counting || cancelled)) {   // whole seconds rounded up, above the bar; after a cancel the word fades out
		BarText t;
		t.unit = u.id;
		t.rectangleEnd = static_cast<int32_t>(s.instances.size());
		t.cancelled = cancelled;
		t.seconds = counting ? static_cast<int32_t>(std::ceil(u.selfDestructSeconds - TEXT_EPS)) : 0;
		t.x = std::floor(u.screen[0]);
		t.y = top + rim + c.text_offset;
		t.size = c.text_size;
		t.colour[0] = c.countdown[0]; t.colour[1] = c.countdown[1]; t.colour[2] = c.countdown[2];
		t.colour[3] = cancelled ? a * (1.0f - u.selfDestructCancelAge / c.countdown_cancel_s) : a;
		s.texts.push_back(t);
	}
	s.drawn += 1;
}

} // namespace KT1::Core::UnitBars
