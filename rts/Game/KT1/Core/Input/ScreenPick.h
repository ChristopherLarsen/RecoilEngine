/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// Screen picking, unit against feature (DS-000055). No engine include.

#ifndef KT1_CORE_INPUT_SCREEN_PICK_H
#define KT1_CORE_INPUT_SCREEN_PICK_H

namespace KT1::Core::Input {

// the original takes props as pick candidates only at a camera zoom of 150 or nearer; further out a unit under
// the cursor is never hidden by a feature in front of it (feature-only pixels still pick the feature)
inline constexpr float PROP_PICK_ZOOM = 150.0f;

inline bool FeatureTakesUnitPick(bool unitHit, float zoom, bool featureNearer) {
	if (!unitHit) return true;
	return zoom <= PROP_PICK_ZOOM && featureNearer;
}

} // namespace KT1::Core::Input

#endif
