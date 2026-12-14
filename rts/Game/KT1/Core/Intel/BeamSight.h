/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// 07-006: who sees a beam. A hit-scan shot (beam laser, lightning) is drawn for an army only when its far end, the
// point it hits, is in that army's sight; its start being in sight is not enough. Every other projectile keeps the
// engine's rule: seen when it or its next step's position is in sight. Engine-free.

#ifndef KT1_CORE_INTEL_BEAM_SIGHT_H
#define KT1_CORE_INTEL_BEAM_SIGHT_H

namespace KT1::Core::Intel {
	inline bool ShotSeen(bool hitscan, bool startSeen, bool endSeen) {
		return hitscan ? endSeen : (startSeen || endSeen);
	}
}

#endif
