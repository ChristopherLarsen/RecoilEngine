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

// DESIGN: the first row sits below both side panels. Keep overflow between
// the build and unit cards, growing upward without moving the basic buttons.
struct Rows {
	int columns, upperColumns, upperLeft, above;
	int Left(int i) const {
		if (i < columns) return PAD + i * STEP;
		return upperLeft + (i - columns) % upperColumns * STEP;
	}
	int Top(int i) const {
		const int row = i < columns ? 0 : 1 + (i - columns) / upperColumns;
		return 3 + (above - row) * STEP;
	}
	int Height() const { return 44 + above * STEP; }
};
inline Rows Fit(int count, int viewDp) {
	constexpr int EDGE = 8, BUILD = 220, CARD = 304; // DESIGN: side panels with margins, dp
	const int columns = std::clamp((viewDp - 2 * (EDGE + PAD)) / STEP, BASIC, std::max(BASIC, count));
	const int upper = std::clamp((viewDp - BUILD - CARD - 2 * PAD) / STEP, 1, columns);
	const int left = std::max(PAD, PAD + (columns - upper) * STEP / 2 - (CARD - BUILD) / 2);
	return {columns, upper, left, (std::max(0, count - columns) + upper - 1) / upper};
}

} // namespace KT1::Core::HudUnitPanel

#endif
