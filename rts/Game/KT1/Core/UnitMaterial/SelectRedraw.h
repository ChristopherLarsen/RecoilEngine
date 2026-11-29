/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UNITDRAW: which selected units the brightness redraw draws (LUA-FREE D06b, the redraw part; replaces the unit loop
// of LuaUI/Widgets/gfx_select_bright.lua, which keeps the blend state and its place in the frame). Engine-free.

#ifndef KT1_CORE_UNIT_MATERIAL_SELECT_REDRAW_H
#define KT1_CORE_UNIT_MATERIAL_SELECT_REDRAW_H

#include <cstdint>

namespace KT1::Core::UnitMaterial {

constexpr float SELECT_VIEW_RADIUS = 64.0f;   // DESIGN: the widget's view test radius, elmos

// one selected unit
struct SelectRedrawUnit {
	bool asIcon = false;      // the engine draws its icon instead of the model
	bool inLos = false;       // the calling Lua handle's ally team sees it
	bool inView = false;      // a sphere of SELECT_VIEW_RADIUS at its middle is in the camera
	uint32_t drawMask = 0;    // the engine's draw mask
};

// what the calling Lua handle may read (a spectator with full view: no ally team, full read)
struct SelectRedrawReader {
	int allyTeam = -1;
	bool fullRead = false;
};

// the widget's condition: not an icon, visible to this reader in this view, and not masked
inline bool Redraws(const SelectRedrawUnit& unit, const SelectRedrawReader& reader) {
	if (unit.asIcon || !unit.inView || unit.drawMask == 0)
		return false;
	return reader.allyTeam < 0 ? reader.fullRead : unit.inLos;
}

} // namespace KT1::Core::UnitMaterial

#endif
