/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks core: when a dying unit's wreck appears (death-wreck-timing). Shared by the wreck book and the unit script's
// hull hold, so the hull is never removed before its wreck is due. No engine include.
// Reference (read only): the original's Unit.lua DeathThread, StartSinking, SeabedWatcher and PlayAnimationThread.

#ifndef KT1_CORE_WRECKS_DEATHTIMING_H
#define KT1_CORE_WRECKS_DEATHTIMING_H

namespace KT1::Core::Wrecks::Timing {

constexpr float SINK_PER_SCALE_S = 4.0f;            // near the original: StartSinking starts its sinker 4 s per unit of scale
constexpr float SINK_SCALE_MIN = 2.0f, SINK_SCALE_MAX = 7.0f;   // near the original: the scale clamp, so 8-28 s
constexpr float SQUARES_PER_SCALE = 2.0f;           // DESIGN: engine footprint squares per original size unit

// the original's scale: the mean of the blueprint's SizeX and SizeZ, from the engine footprint (xsize, zsize in squares)
inline float SinkScale(int xsize, int zsize) {
	return (static_cast<float>(xsize) + static_cast<float>(zsize)) * 0.5f / SQUARES_PER_SCALE;
}
// how long a unit with no sinking animation takes to reach the sea floor
inline float SinkSeconds(float scale) {
	const float s = scale < SINK_SCALE_MIN ? SINK_SCALE_MIN : (scale > SINK_SCALE_MAX ? SINK_SCALE_MAX : scale);
	return SINK_PER_SCALE_S * s;
}
// a death on land: the wreck waits for the death animation when it is longer than the death delay
// (DeathThread waits the delay, then WaitFor the death animation)
inline float LandSeconds(float delay, float animS) {
	return animS > delay ? animS : delay;
}
// a death over water: a ship with a death animation leaves its wreck when the animation ends (SeabedWatcher stops on
// StopSink); any other sinking unit when its sinker reaches the sea floor
inline float SeaSeconds(float sinkS, float animS, bool ship) {
	return (ship && animS > 0) ? animS : sinkS;
}
// death-motion: a unit with no death clip plays its built-in death motion (fall, collapse or sink) over the whole hold, so
// it is still moving when its wreck appears (the original plays the death animation until the wreck)
inline float MotionSeconds(float delay, float holdS) {
	return holdS > delay ? holdS : delay;
}
// death-motion: a structure with no unit script but a death animation length stays visible until its wreck, playing a
// built-in collapse (sink over water) instead of vanishing at once
inline bool HoldsStructure(bool animated, bool immobile, float animS) {
	return !animated && immobile && animS > 0;
}

} // namespace KT1::Core::Wrecks::Timing

#endif
