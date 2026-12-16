/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 front end, inside a match: the cheats panel.

#ifndef KT1_UI_FRONT_GAME_CHEATS_H
#define KT1_UI_FRONT_GAME_CHEATS_H

namespace KT1::Front {

class Host;
struct CheatPicks {
	int team = -1, tier = 0, category = -1;
	char faction = 0;
};
void OpenCheats(Host& host, CheatPicks& picks);   // only when the match allows cheats

} // namespace KT1::Front

#endif
