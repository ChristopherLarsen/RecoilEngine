/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 host: DrawSight.h.

#include "DrawSight.h"

#include "Game/GlobalUnsynced.h"
#include "Sim/Misc/LosHandler.h"
#include "System/float3.h"

namespace KT1::DrawSight {

bool PosSeen(float x, float y, float z) {
	if (gu->spectatingFullView) return true;
	return losHandler != nullptr && losHandler->InLos(float3(x, y, z), gu->myAllyTeam);
}

} // namespace KT1::DrawSight
