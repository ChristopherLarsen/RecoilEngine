/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Quick actions on the score board's figures (LuaUI/lib/relations_ui.lua M.Quick). No engine include.

#ifndef KT1_CORE_HUD_SCORE_QUICK_H
#define KT1_CORE_HUD_SCORE_QUICK_H

namespace KT1::Core::HudScore {

enum class Cell { Material, Power, Units };
enum class Act { None, Give, AskResource, GiveUnits, AskEngineer };

inline Act Quick(Cell cell, bool ctrl, bool shift, bool observer, bool own, bool ally) {
	if (observer || own || !ally) return Act::None;
	if (cell == Cell::Units) return ctrl ? Act::AskEngineer : shift ? Act::GiveUnits : Act::None;
	return ctrl ? Act::AskResource : shift ? Act::Give : Act::None;
}

} // namespace KT1::Core::HudScore

#endif
