/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free. Opt-in looks for visible commanders: their own race's, whatever effect set they borrow.

#ifndef KT1_COMMANDER_FX_H
#define KT1_COMMANDER_FX_H

#include "Game/KT1/Core/FxEvents/FxSamples.h"

namespace KT1::FxDraw {

inline Core::Fx::Faction CommanderFaction(const Core::Fx::UnitDefFx& def)
{
	return (def.flags & Core::Fx::UnitDefFlag::Command) != 0 ? def.race : def.faction;
}

} // namespace KT1::FxDraw

#endif
