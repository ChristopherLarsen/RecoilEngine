/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Economy: check mode, what the shadow settle would write and grant, under the keys game_eco.lua's stub answers
// (Core/Economy/EconomyReport.h, the replay's definition too).

#include "EconomySystem.h"

#include "Game/KT1/Core/Economy/EconomyReport.h"
#include "Game/KT1/Host/CheckColumns.h"
#include "Sim/Misc/GlobalSynced.h"

namespace KT1::Economy {

void System::Report() {
	Core::Economy::Report(step, world, gs->frameNum % stepsPerHud == 0,
		[](int id) { return CheckColumns{NAME, id}; },
		[](int unit, int sonar, float range) { Check::Native(NAME, "field_range", unit, sonar, 0, range); });
}

} // namespace KT1::Economy
