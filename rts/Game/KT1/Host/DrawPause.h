/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: whether the game is paused, for draw code (what Spring.GetGameSpeed tells a widget; no other read of it
// is in Host/). No Sim/ include here.

#ifndef KT1_HOST_DRAWPAUSE_H
#define KT1_HOST_DRAWPAUSE_H

namespace KT1::DrawPause {

// the game is paused (a sim that waits for another reason, a capture hold or a slow step, is not)
bool Paused();

} // namespace KT1::DrawPause

#endif
