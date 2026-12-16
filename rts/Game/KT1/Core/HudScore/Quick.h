/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Quick actions on the score board's figures (LuaUI/lib/relations_ui.lua M.Quick). No engine include.

#ifndef KT1_CORE_HUD_SCORE_QUICK_H
#define KT1_CORE_HUD_SCORE_QUICK_H

#include "Game/KT1/Core/HudRelations/Rules.h"

#include <string>

namespace KT1::Core::HudScore {

enum class Cell { Material, Power, Units };
enum class Act { None, Give, OfferResource, AskResource, GiveUnits, AskEngineer };

// UI-325: the recipient's storage limits the amount deducted from the giver too.
inline float GiftShare(float stored, float free) {
	return stored > 0.0f ? HudRelations::ShareAmount(stored, free, HudRelations::SHARE) / stored : 0.0f;
}

inline Act Quick(Cell cell, bool ctrl, bool shift, bool observer, bool own, bool ally) {
	if (observer || !ally) return Act::None;
	if (cell == Cell::Units) return own ? Act::None : ctrl ? Act::AskEngineer : shift ? Act::GiveUnits : Act::None;
	if (ctrl) return Act::AskResource;
	if (!shift) return Act::None;
	return own ? Act::OfferResource : Act::Give;
}

inline std::string Request(Cell cell, bool offer, const std::string& recipient) {
	const std::string what = cell == Cell::Units ? "an engineer" : cell == Cell::Material ? "Material" : "Power";
	if (offer) return "I can share " + what;
	return (recipient.empty() ? "Please send " : recipient + ", please send ") + what;
}

} // namespace KT1::Core::HudScore

#endif
