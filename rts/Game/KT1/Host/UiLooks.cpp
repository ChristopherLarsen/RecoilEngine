/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#include "UiLooks.h"

#include "Sim/Misc/GlobalSynced.h"
#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"

#include <map>
#include <string>

CONFIG(int, KT1UiLooks).defaultValue(1).minimumValue(0).maximumValue(2).description("Each frame's looks through all units for the sound loops and the name labels: 0 every unit in full, 1 only units that can matter, 2 as 1, compared with 0 and logged. Same sounds and labels.");

namespace KT1::UiLooks {

Mode Now() { return static_cast<Mode>(configHandler->GetInt("KT1UiLooks")); }

void Compared(const char* what, bool same) {
	struct Count { int all = 0, wrong = 0; };
	static std::map<std::string, Count> counts;   // over the process; a log line only
	constexpr int REPORT_EVERY = 500;             // DESIGN: comparisons a line
	Count& c = counts[what];
	c.all++;
	c.wrong += !same;
	if (!same) LOG_L(L_ERROR, "[UiLooks] DIFFERENT %s f=%d", what, gs->frameNum);
	if (c.all % REPORT_EVERY == 0) LOG("[UiLooks] f=%d %s: %d of %d differ", gs->frameNum, what, c.wrong, c.all);
}

} // namespace KT1::UiLooks
