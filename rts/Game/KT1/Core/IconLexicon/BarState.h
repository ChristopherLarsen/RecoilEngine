/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the in-world status bars and marks: config, instance layout, state and rules (LUA-FREE H01, UNITDRAW §4.6;
// replaces the widget hud_bars, UI-GAP-002 v4). No engine include: it lives under Core/IconLexicon so the bar geometry
// is tested engine-free (UNITDRAW §7); the adapter header is Draw/UnitBars/BarInstance.h. Config data/kt1/unitbars.json.
// Coordinates are view px, y up, snapped to whole pixels as the widget did. Check column "instances".

#ifndef KT1_CORE_UNIT_BAR_STATE_H
#define KT1_CORE_UNIT_BAR_STATE_H

#include <cstdint>
#include <string>
#include <vector>

#include "HudOptions.h"

namespace KT1::Core::UnitBars {

// The original's world-space life bars (docs/parity/unit-bars.md in the game build): sized in world units at the unit's
// depth, dropped below the unit along the camera's up axis, opaque, health over at most two more rows.
struct BarConfig {
	int max_bars = 0;                         // 0: no cap (PARITY: faf-re sim/CWldSession.cpp:12690-12710, UI5c); else hovered and selected units win
	float hide_zoom = 1600.0f;                // PARITY:BAR-LOD ui_LifebarLOD 200 map units (faf-re sim/CWldSession.cpp:735, 12690); CAM-003 v4 R2 measured it as 198 (196-200)
	std::string hide_sweep = "bars";          // REQ RND-006 v2 R14: the level-of-detail sweep that scales it
	float good_cutoff = 0.75f;                // PARITY:BAR-CUT ui_LifeBarGoodCutoff: health above it is good
	float bad_cutoff = 0.25f;                 // PARITY:BAR-CUT ui_LifeBarBadCutoff: above it medium, else bad
	float width = 12.0f;                      // PARITY:BAR-SIZE ui_LifebarWidth 1.5 MU, elmos, where a def has no hud_bar_size
	float height = 1.0f;                      // PARITY:BAR-SIZE ui_lifebarHeight 0.125 MU, elmos, where no hud_bar_height
	float offset = 0.8f;                      // PARITY:BAR-SIZE ui_LifebarOffset 0.1 MU, elmos, added to hud_bar_offset
	float gap = 2.0f;                         // PARITY:BAR-ROW kLifebarRowGap: px between rows
	float inset = 1.0f;                       // PARITY:BAR-ROW the fill's inset from its backdrop's left and top, px
	float min_fill = 2.0f;                    // PARITY:BAR-ROW kLifebarMinFillHeight, px
	float fuel_blink_rate = 0.1f;             // PARITY:BAR-FUEL ui_FuelEmptyBlinkRate, cycles per sim tick (10 a second)
	float critical_mark[2] = {4.0f, 2.0f};    // REQ UI-GAP-002 v4 R7: with a colour-vision palette only, the marker's left and right, px left of the bar
	float vet_offset = 4.0f;                  // DESIGN: first veterancy mark right of the bar, px
	float vet_pitch = 5.0f;                   // DESIGN
	float vet_width = 3.0f;                   // DESIGN
	float text_size = 12.0f;                  // DESIGN: the self-destruct countdown
	float text_offset = 4.0f;                 // DESIGN: above the bar
	float backdrop[4] = {0.0f, 0.0f, 0.0f, 1.0f};    // PARITY:BAR-COLOUR kLifebarBackdropColor 0xFF000000
	float healthy[3] = {0.0f, 1.0f, 0.0f};    // PARITY:BAR-COLOUR ui_LifeBarGoodColor 0xFF00FF00; a chosen palette replaces these three
	float damaged[3] = {1.0f, 1.0f, 0.0f};    // PARITY:BAR-COLOUR ui_LifeBarMedColor 0xFFFFFF00
	float critical[3] = {1.0f, 0.0f, 0.0f};   // PARITY:BAR-COLOUR ui_LifeBarBadColor 0xFFFF0000
	float shield[3] = {0.0f, 0.7647f, 0.9686f};      // PARITY:BAR-COLOUR ui_ShieldBarColor 0xFF00C3F7
	float fuel[3] = {0.9569f, 0.9255f, 0.3020f};     // PARITY:BAR-COLOUR ui_FuelBarColor 0xFFF4EC4D
	float fuel_low[3] = {1.0f, 0.0f, 0.0f};          // PARITY:BAR-COLOUR ui_FuelWarningColor 0xFFFF0000 (an empty tank's blink)
	float progress[3] = {1.0f, 0.6f, 0.0f};          // PARITY:BAR-COLOUR ui_ProgressBarColor 0xFFFF9900
	float veterancy[3] = {0.95f, 0.85f, 0.3f};    // PLACEHOLDER
	float countdown[3] = {1.0f, 0.4980f, 0.0f};   // PARITY:SELFD-TEXT unittext.lua colour ffff7f00 (orange)
	float countdown_hide_zoom = 1040.0f;          // PARITY:SELFD-TEXT the original hides the number past zoom 130 map units: 0.65 of hide_zoom
	float countdown_cancel_s = 1.0f;              // PARITY:SELFD-TEXT 'Cancelled' fades out over about a second
	template<class S> void Describe(S& s) {
		s.Field("max_bars", max_bars);
		s.Field("hide_zoom", hide_zoom);
		s.Field("hide_sweep", hide_sweep);
		s.Field("good_cutoff", good_cutoff);
		s.Field("bad_cutoff", bad_cutoff);
		s.Field("width", width);
		s.Field("height", height);
		s.Field("offset", offset);
		s.Field("gap", gap);
		s.Field("inset", inset);
		s.Field("min_fill", min_fill);
		s.Field("fuel_blink_rate", fuel_blink_rate);
		s.Field("critical_mark", critical_mark);
		s.Field("vet_offset", vet_offset);
		s.Field("vet_pitch", vet_pitch);
		s.Field("vet_width", vet_width);
		s.Field("text_size", text_size);
		s.Field("text_offset", text_offset);
		s.Field("backdrop", backdrop);
		s.Field("healthy", healthy);
		s.Field("damaged", damaged);
		s.Field("critical", critical);
		s.Field("shield", shield);
		s.Field("fuel", fuel);
		s.Field("fuel_low", fuel_low);
		s.Field("progress", progress);
		s.Field("veterancy", veterancy);
		s.Field("countdown", countdown);
		s.Field("countdown_hide_zoom", countdown_hide_zoom);
		s.Field("countdown_cancel_s", countdown_cancel_s);
	}
};

// One solid rectangle as the GPU reads it: two vec4 at locations 1..2, 32 bytes. Drawn in array order with straight
// alpha blending, so the order is the widget's.
struct BarInstance {
	float rect[4] = {0.0f, 0.0f, 0.0f, 0.0f};     // location 1: x0, y0, x1, y1, view px
	float colour[4] = {0.0f, 0.0f, 0.0f, 0.0f};   // location 2: rgba
};

static_assert(sizeof(BarInstance) == 32, "the bar shader reads two vec4");

// a countdown's text, centred at x, drawn after the rectangles of its unit
struct BarText {
	int32_t unit = -1;
	int32_t seconds = 0;
	bool cancelled = false;    // the word 'Cancelled' in place of the seconds, fading with the alpha
	int32_t rectangleEnd = 0;  // exclusive end of the rectangles preceding this glyph draw
	float x = 0.0f, y = 0.0f, size = 0.0f;
	float colour[4] = {0.0f, 0.0f, 0.0f, 0.0f};
};

// what the adapter reads of one unit in view
struct BarOptions: IconLexicon::HudOptions {
	bool attachedBars = true;   // profile.lifebars_attached applies to visible mounts, never stowed cargo
	bool ShowsAttachment(bool inVoid) const { return attachedBars && !inVoid; }
};

struct BarUnitFacts {
	int32_t id = -1;
	bool mine = false;                 // a team the viewer commands, or every team for a full-view observer: only it shows more than health
	bool allied = false;               // the viewer's ally team
	bool seen = false;                 // allied, full view, an enemy in sight now (never radar or fog), or a structure ghost
	                                   // drawn from the values frozen at last sight (GhostBar.h)
	bool selected = false, hovered = false;
	float health = 0.0f, maxHealth = 0.0f;
	int veterancy = 0;                 // Core::Veterancy::VetMark, rules param vet_level
	float selfDestructSeconds = -1.0f; // left of a countdown (selfd_frame); below 0: none
	float selfDestructCancelAge = -1.0f; // seconds since a countdown was cancelled (selfd_cancel_frame); below 0: none
	bool hasShield = false;            // shd_max_health and a shield_health value
	float shield = 0.0f;               // 0..1 of it
	bool shieldUp = false;             // shield_up
	bool hasFuel = false;
	float fuel = 0.0f;                 // 0..1
	bool fuelFlash = false;            // PARITY:BAR-FUEL the tank is empty and this is the lit half of the blink
	float work = -1.0f;                // port 18-143: own work progress 0..1 (the original's workProgress: production, upgrade,
	                                   // enhancement, silo, capture); below 0: none. Never a unit's own build progress.
	float ghostBuild = -1.0f;          // PARITY: a structure ghost's build fraction as last seen (GhostBar.h); below 0: none
	bool reloading = false;            // PARITY:06-018: an own unit's fire-clock weapon is reloading (feeds the work lane)
	float reload = 1.0f;               // 0..1 of its reload done
	float screen[3] = {0.0f, 0.0f, 0.0f};   // the anchor: the unit dropped by its offset along the camera's up axis; view px x, y (up), depth
	float pxPerElmo = 0.0f;            // view px one elmo spans at the unit's depth (the original's 1 / viewport row 2)
	float viewHeight = 0.0f;           // view px; 0: the bar has no size limit
	float iconFoot = 0.0f;             // the lower edge of the unit's drawn strategic icon, view px y (up); 0: none drawn
	float barSize = 0.0f;              // elmos, the def's hud_bar_size; 0: the config's width
	float barHeight = 0.0f;            // elmos, the def's hud_bar_height; 0: the config's height
};

enum class HealthBand : uint8_t { Healthy, Damaged, Critical };

// Active work the viewer may read. Reclaim counts down in the sim and fills up on the bar.
struct Work {
	float product = 0, capture = 0, reclaimLeft = 1, captured = 0;
	float Progress() const {
		for (const float value: {product, capture, 1.0f - reclaimLeft, captured})
			if (value > 0.0f && value < 1.0f) return value;
		return -1.0f;   // idle
	}
};
void ReadFuel(BarUnitFacts& unit, float capacity, bool known, float fuel, bool lit);
// PARITY:BAR-FUEL FuelWarningBlinkPhase > 0.5: fmod(ticks * rate, 1), ticks of the original's 10 Hz sim
bool FuelBlinkLit(const BarConfig& config, double ticks);

struct BarState {
	std::vector<BarInstance> instances;
	std::vector<BarText> texts;
	int drawn = 0;                     // units with bars or marks
	int fuels = 0;                     // fuel bars among them
	std::vector<int32_t> healthShown;  // units whose health bar is drawn this frame, in draw order (RND-006 R9 reads)

	void Init(int32_t maxBars);
	void Begin();                      // empty, keeping the memory
};

float HideZoom(const BarConfig& config, float detailFactor);
// false: nothing is drawn (HUD hidden, bars off, or the camera zoom at or beyond hide_zoom)
bool BarsShown(const BarConfig& config, const IconLexicon::HudOptions& options, float cameraZoom, float detailFactor);
// PARITY:SELFD-TEXT the countdown number and the 'Cancelled' word hide before the bars do (zoom at or beyond countdown_hide_zoom)
bool CountdownShown(const BarConfig& config, float cameraZoom, float detailFactor);
HealthBand BandOf(const BarConfig& config, float fraction);
// PARITY:BAR-VIS: allied units always (at full health and being built too), enemies in sight on hover or by option

bool ShowsBars(const IconLexicon::HudOptions& options, const BarUnitFacts& unit);
// false: the cap is reached and the unit is neither selected nor hovered
bool UnderCap(const BarState& state, const BarConfig& config, const BarUnitFacts& unit);
// Skip ordinary entries past the cap without reading their status. Priority entries can occur in any quad.
template<typename Selected, typename Read>
void VisitUntilCap(const BarState& state, const BarConfig& config, const std::vector<int>& visible,
                   int hovered, Selected selected, Read read) {
	for (const int id : visible) {
		BarUnitFacts unit;
		unit.id = id;
		unit.selected = selected(id);
		unit.hovered = id == hovered;
		if (!UnderCap(state, config, unit)) continue;
		read(unit);
	}
}

// appends the unit's rectangles and countdown in the widget's order
void AddUnitBars(BarState& state, const BarConfig& config, const IconLexicon::HudOptions& options, const BarUnitFacts& unit);

// Submit one rectangle range per gap between countdowns, with a final range for following units.
template<typename Rectangles, typename Text>
void DrawInOrder(const BarState& state, Rectangles rectangles, Text text) {
	int first = 0;
	for (const BarText& t : state.texts) {
		if (t.rectangleEnd > first) rectangles(first, t.rectangleEnd - first);
		text(t);
		first = t.rectangleEnd;
	}
	const int count = static_cast<int>(state.instances.size()) - first;
	if (count > 0) rectangles(first, count);
}

} // namespace KT1::Core::UnitBars

#endif
