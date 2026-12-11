/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end, inside a match: the cheats panel.

#ifndef KT1_UI_FRONT_GAME_CHEATS_H
#define KT1_UI_FRONT_GAME_CHEATS_H

namespace KT1::Front {

class Host;
void OpenCheats(Host& host);   // only when the match allows cheats

} // namespace KT1::Front

#endif
