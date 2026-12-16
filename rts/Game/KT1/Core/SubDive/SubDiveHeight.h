/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: submarine dive height (03-119), engine-free and tested in Test/SubDive. A normal submarine holds its
// dive depth (normalY) and is lifted only to floor + clearance in shallows. A seabed-following submarine, once
// fully dived, can also sink by up to maxDrop below normalY. Both heights stop at the surface.

#ifndef KT1_CORE_SUBDIVE_SUBDIVE_HEIGHT_H
#define KT1_CORE_SUBDIVE_SUBDIVE_HEIGHT_H

namespace KT1::Core::SubDive {

// maxDrop is zero during a transition and for submarines without the follow flag.
inline float TargetHeight(float floorY, float normalY, float clearance, float maxDrop)
{
	const float aboveFloor = floorY + clearance;

	const float lowest = normalY - maxDrop;
	const float lifted = (aboveFloor > lowest) ? aboveFloor : lowest;
	return (lifted < 0.0f) ? lifted : 0.0f;
}

} // namespace KT1::Core::SubDive

#endif
