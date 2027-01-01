/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Data: see EcoScaleLoad.h.

#include "EcoScaleLoad.h"

#include <string>

#include "Config.h"
#include "DataEngine.h"
#include "Game/GameSetup.h"
#include "Game/KT1/Core/Common/EcoScale.h"
#include "System/Log/ILog.h"

namespace KT1::Data {

void LoadEcoScale() {
	constexpr char NAME[] = "ecoscale";
	Core::EcoScale scale;
	std::string text;
	if (gameSetup != nullptr && ReadText(NAME, text)) {
		const Report report = ParseInto(text, GameStrictness(), scale);
		Log(NAME, report);
		if (!scale.Valid()) LOG_L(L_ERROR, "[KT1] %s: the factors must be above 0 and at most 1", PathOf(NAME).c_str());
	}
	Core::SetEcoScale(scale);
	LOG("[KT1] EcoScale mass=%g energy=%g", Core::Eco().mass, Core::Eco().energy);
}

} // namespace KT1::Data
