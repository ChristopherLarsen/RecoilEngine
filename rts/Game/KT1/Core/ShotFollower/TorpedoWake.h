/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
#ifndef KT1_CORE_SHOTFOLLOWER_TORPEDO_WAKE_H
#define KT1_CORE_SHOTFOLLOWER_TORPEDO_WAKE_H

namespace KT1::Core::ShotFollower {

// DESIGN: an ordnance hull is only a few tenths of an elmo across. At the
// naval review camera (~11 px/elmo), aim for a 1-4 px bubble before fading.
// Scale growth too, or the stock expansion overtakes the hull in a few steps.
// Only the torpedo emitter uses this factor. Other bubble sources share its atlas.
constexpr float TorpedoBubbleScale(bool kt1Fx) {
	return kt1Fx ? 1.0f / 16.0f : 1.0f;
}

} // namespace KT1::Core::ShotFollower

#endif
