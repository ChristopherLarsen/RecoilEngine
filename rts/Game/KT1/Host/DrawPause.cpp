/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: the pause read for draw code (DrawPause.h; LUA-FREE D15).

#include "Game/KT1/Host/DrawPause.h"

#include "Sim/Misc/GlobalSynced.h"

namespace KT1::DrawPause {

bool Paused() { return gs != nullptr && gs->paused; }

} // namespace KT1::DrawPause
