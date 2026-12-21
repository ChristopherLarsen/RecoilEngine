/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// 07-006: who sees a beam. A hit-scan shot (beam laser, lightning) is drawn for an army only when its far end, the
// point it hits, is in that army's sight; its start being in sight is not enough. Every other projectile keeps the
// engine's rule: seen when it or its next step's position is in sight. Engine-free.
// DS-000265: a shot of the viewer's own side is always seen (PARITY:faf); a point's sight is PointSight.h's, so a torpedo needs
// water vision.

#ifndef KT1_CORE_INTEL_BEAM_SIGHT_H
#define KT1_CORE_INTEL_BEAM_SIGHT_H

namespace KT1::Core::Intel {
	inline bool ShotSeen(bool hitscan, bool startSeen, bool endSeen) {
		return hitscan ? endSeen : (startSeen || endSeen);
	}
	// friendly: its army is the viewer's or an ally of it; start and end: whether the viewer sees its place and the next step's
	// (a beam's far end), asked only when needed
	template<class Start, class End>
	bool ShotSeenBy(bool friendly, bool alwaysVisible, bool hitscan, Start&& start, End&& end) {
		if (friendly || alwaysVisible) return true;
		const bool startSeen = !hitscan && start();
		return ShotSeen(hitscan, startSeen, startSeen || end());
	}
}

#endif
