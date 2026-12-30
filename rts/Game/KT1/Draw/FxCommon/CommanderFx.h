/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 engine-free. Opt-in looks for visible commanders with short names absent from the generic FX map.

#ifndef KT1_COMMANDER_FX_H
#define KT1_COMMANDER_FX_H

#include <string_view>

#include "Game/KT1/Core/FxEvents/FxSamples.h"

namespace KT1::FxDraw {

inline Core::Fx::Faction CommanderFaction(const Core::Fx::UnitDefFx& def)
{
	using Core::Fx::Faction;
	if (def.faction != Faction::Human || (def.flags & Core::Fx::UnitDefFlag::Command) == 0) return def.faction;
	const std::string_view name(def.name);
	if (name == "ara_cmd_01") return Faction::Arachnid;
	if (name == "y_cmd_01") return Faction::Grey;
	if (name == "z_cmd_01") return Faction::Hadean;
	return def.faction;
}

} // namespace KT1::FxDraw

#endif
