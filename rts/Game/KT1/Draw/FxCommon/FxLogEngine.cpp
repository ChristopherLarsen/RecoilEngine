/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
// The effect log's engine side: the mod option and the engine log (FxLog.h).
#include "Game/KT1/Draw/FxCommon/FxLog.h"

#include "Game/GameSetup.h"
#include "System/Log/ILog.h"

namespace KT1::FxDraw {

bool LogOn() {
	static const bool on = [] {
		const auto& options = CGameSetup::GetModOptions();
		const auto at = options.find("kt1_fxlog");
		return at != options.end() && at->second == "1";
	}();
	return on;
}

void LogSink(const char* line) {
	LOG("%s", line);
}

} // namespace KT1::FxDraw
