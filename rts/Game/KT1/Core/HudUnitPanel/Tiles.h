/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The order bar's second set of tiles, packed after the basic set (code/LuaUI/Widgets/hud_unitpanel.lua). No engine include.

#ifndef KT1_CORE_HUD_UNIT_PANEL_TILES_H
#define KT1_CORE_HUD_UNIT_PANEL_TILES_H

#include <algorithm>

namespace KT1::Core::HudUnitPanel {

constexpr int STEP = 40, PAD = 4, BASIC = 7;   // DESIGN: dp, gen_hud_skin.py ORD_STEP and ORD_PAD; the basic set's tiles

inline int TileLeft(int index) { return PAD + (BASIC + index) * STEP; }   // from 0; dp
struct BarBox { int width, marginLeft; };
inline BarBox Box(int tiles) {
	const int width = 2 * PAD + (BASIC + tiles) * STEP - 2;   // DESIGN: the tile's own gap
	return {width, -(width / 2)};                             // DESIGN: centred
}

// The queue projects below the build grid. Keep the order bar between
// it and the unit card, using extra space beside the grid on narrow views.
struct Rows {
	int columns, upperColumns, origin, upperOrigin, above, count;
	int Left(int i) const {
		if (i < columns) return PAD + i * STEP;
		const int index = (i - columns) % upperColumns;
		const int length = std::min(upperColumns, count - i + index);
		return upperOrigin - origin + PAD + (upperColumns - length) * STEP / 2 + index * STEP;
	}
	int Top(int i) const {
		const int row = i < columns ? 0 : 1 + (i - columns) / upperColumns;
		return 3 + (above - row) * STEP;
	}
	int Height() const { return 44 + above * STEP; }
};
inline Rows Fit(int count, int viewDp) {
	constexpr int FOOT = 316, BUILD = 224, CARD = 308; // DESIGN: layout-c panel extents with gaps, dp
	const int space = viewDp - CARD - FOOT;
	const int columns = std::clamp((space - 2 * PAD) / STEP, 1, std::max(BASIC, count));
	const int upper = std::max(columns, std::min(BASIC, (viewDp - BUILD - CARD - 2 * PAD) / STEP));
	const int origin = FOOT + (space - Box(columns - BASIC).width) / 2;
	const int upperOrigin = upper == columns ? origin : viewDp - CARD - Box(upper - BASIC).width;
	return {columns, upper, origin, upperOrigin, (std::max(0, count - columns) + upper - 1) / upper, count};
}

} // namespace KT1::Core::HudUnitPanel

#endif
