/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Host: see HostReset.h.

#include "HostReset.h"

#include "AllowChain.h"
#include "Check.h"
#include "CommandHooks.h"
#include "DisplayEvents.h"
#include "Fakes.h"
#include "KT1Trace.h"
#include "MockPlayers.h"
#include "Game/KT1/Draw/Common/DisplayListen.h"
#include "Game/KT1/Draw/Common/DrawFeed.h"
#include "Phases.h"
#include "SimEvents.h"
#include "SimHooks.h"
#include "SyncState.h"

namespace KT1 {

// In the reverse of start order: what the steps filled first, then what the systems registered at game setup.
void ResetSimHost() {
	DisplayEvents::Reset();
	DisplaySink::ResetListeners();
	DrawFeed::Reset();
	Check::Reset();
	SyncState::Reset();
	AllowChain::Reset();
	SimHooks::Reset();
	CommandHooks::Reset();
	SimEvents::Reset();
	Phases::Reset();
	Fakes::Reset();
	Trace::Reset();
	MockPlayers::Reset();
}

} // namespace KT1
