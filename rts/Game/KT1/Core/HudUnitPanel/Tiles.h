/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The order bar's second set of tiles, packed after the basic set (code/LuaUI/Widgets/hud_unitpanel.lua). No engine include.

#ifndef KT1_CORE_HUD_UNIT_PANEL_TILES_H
#define KT1_CORE_HUD_UNIT_PANEL_TILES_H

namespace KT1::Core::HudUnitPanel {

constexpr int STEP = 40, PAD = 4, BASIC = 7;   // DESIGN: dp, gen_hud_skin.py ORD_STEP and ORD_PAD; the basic set's tiles

inline int TileLeft(int index) { return PAD + (BASIC + index) * STEP; }   // from 0; dp
struct BarBox { int width, marginLeft; };
inline BarBox Box(int tiles) {
	const int width = 2 * PAD + (BASIC + tiles) * STEP - 2;   // DESIGN: the tile's own gap
	return {width, -(width / 2)};                             // DESIGN: centred
}

} // namespace KT1::Core::HudUnitPanel

#endif
