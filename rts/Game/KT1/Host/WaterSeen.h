/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: the part of the picture in which water can be seen (Core/DrawHost/WaterWindow.h). The water pass copies the picture and
// its depth and draws a reflection first; that is only needed where there is water. Switch: springsetting KT1WaterSeen.

#ifndef KT1_HOST_WATER_SEEN_H
#define KT1_HOST_WATER_SEEN_H

#include "Game/KT1/Core/DrawHost/WaterWindow.h"

struct SRectangle;

namespace KT1::WaterSeen {
	void Reset();                                    // the water renderer is made: forget the ground of the map before
	void HeightsChanged(const SRectangle& corners);  // the drawn ground changed
	// main thread, once a picture before the water is drawn, with the player's camera active; the whole view with the switch off
	Core::DrawHost::WaterWindow Now();
}

#endif
