/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1: units and features whose shadow can't be seen stay out of the shadow map. The shadow map covers a square around
// everything in view, so it takes in objects beside the view whose shadow falls beside it too. Switch: springsetting KT1ShadowCull.

#ifndef KT1_HOST_SHADOW_CULL_H
#define KT1_HOST_SHADOW_CULL_H

class float3;

namespace KT1::ShadowCull {
	void Begin();                               // main thread, before the objects' draw flags are set
	bool Skip(const float3& mid, float radius); // safe on worker threads after Begin
}

#endif
