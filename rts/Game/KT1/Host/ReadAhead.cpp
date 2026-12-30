/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */

#include "ReadAhead.h"

#include "System/Config/ConfigHandler.h"
#include "System/Log/ILog.h"

CONFIG(int, KT1DrawReadAhead).defaultValue(0).minimumValue(0).maximumValue(2).description("Looks through all units that prepare a picture (units in view, tracks, the fog's circles) run on all threads. 0 off, 1 on, 2 on and each compared with the plain look.");

namespace KT1::ReadAhead {
namespace {
constexpr int CHECK = 2;        // DESIGN: the setting's value
constexpr int MOST_TOLD = 20;   // DESIGN: log lines a run
int mode = 0;
int told = 0;
bool said = false;
} // namespace

void NextPicture() { mode = configHandler->GetInt("KT1DrawReadAhead"); }

bool For(size_t units) {
	if (mode == 0 || units < FEW) return false;
	if (!said) {
		said = true;
		LOG("[KT1ReadAhead] on: units=%d threads=%d check=%d", static_cast<int>(units), ThreadPool::GetNumThreads(), static_cast<int>(Checks()));
	}
	return true;
}

bool Checks() { return mode == CHECK; }

void Mismatch(const char* look, size_t at) {
	if (told++ >= MOST_TOLD) return;
	LOG_L(L_ERROR, "[KT1ReadAhead] MISMATCH %s at %d", look, static_cast<int>(at));
}

} // namespace KT1::ReadAhead
