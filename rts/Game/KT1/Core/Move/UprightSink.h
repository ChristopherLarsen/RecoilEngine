/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core: the ride-height drop of an upright or sink-lower ground unit (03-076/078), engine-free and tested in
// Test/Move/UprightSinkTest.cpp. The unit rides at the mean of its corner heights; an upright or sink-lower unit,
// which does not tilt with the ground, is lowered by a share of the corner spread so it does not float on a slope.
// A hover unit takes its hover height instead, and the sink does not apply.

#ifndef KT1_CORE_MOVE_UPRIGHT_SINK_H
#define KT1_CORE_MOVE_UPRIGHT_SINK_H

namespace KT1::Core::Move {

// elmos to subtract from the corner-mean height
inline float UprightSinkDrop(bool hover, bool upright, bool sinkLower, float share, float hMin, float hMax)
{
	if (hover || !(upright || sinkLower))
		return 0.0f;
	return share * (hMax - hMin);
}

} // namespace KT1::Core::Move

#endif
