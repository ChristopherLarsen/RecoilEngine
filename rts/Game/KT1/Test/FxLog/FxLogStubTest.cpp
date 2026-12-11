/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
// The tests have no engine log: the effect log is off (FxLog.h).
#include "Game/KT1/Draw/FxCommon/FxLog.h"

namespace KT1::FxDraw {

bool LogOn() { return false; }
void LogSink(const char*) {}

} // namespace KT1::FxDraw
