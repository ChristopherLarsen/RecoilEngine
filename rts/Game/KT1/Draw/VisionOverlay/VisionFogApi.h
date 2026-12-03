/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 draw rule VisionFog: what a synced rule tells it. Nothing without the rule (a headless engine).

#ifndef KT1_DRAW_VISION_FOG_API_H
#define KT1_DRAW_VISION_FOG_API_H

namespace KT1::VisionFogApi {

void GhostGone(int allyTeam, int unit);   // the remembered structure is gone for that army (drawn only for this client's)

} // namespace KT1::VisionFogApi

#endif
