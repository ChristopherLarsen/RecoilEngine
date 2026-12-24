/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// 07-006: who sees a shot. A beam is drawn for an army when either of its ends is in that army's sight (PARITY: faf-re
// CEfxBeam.cpp:502-503), any other projectile when it or its next step's position is. Engine-free.
// DS-000265: a shot of the viewer's own side is always seen (PARITY:faf); a point's sight is PointSight.h's, so a torpedo needs
// water vision.

#ifndef KT1_CORE_INTEL_BEAM_SIGHT_H
#define KT1_CORE_INTEL_BEAM_SIGHT_H

namespace KT1::Core::Intel {
	// friendly: its army is the viewer's or an ally of it; start and end: whether the viewer sees its place and the next step's
	// (a beam's far end), the second asked only when needed
	template<class Start, class End>
	bool ShotSeenBy(bool friendly, bool alwaysVisible, Start&& start, End&& end) {
		return friendly || alwaysVisible || start() || end();
	}
	// RR-5: what is drawn of a shot or an effect of the viewer's own side at a place. Its far-view mark always is; a shot's model
	// only inside the playable area (PARITY: faf-re UserEntity.cpp:837-843), an effect that asks for sight only on the map: the sight
	// grid ends there. That test is reached by emitters with EmitIfVisible only (CEfxEmitter.cpp:612, then 599): a layer that never
	// asks is made and drawn off the map too, and never comes here (Core/Projectiles/ParticleRoom.h: LayerAsked, DrawnToItsEnd)
	inline bool OwnShown(bool model, bool onMap, bool inPlayable) { return onMap && (!model || inPlayable); }
}

#endif
