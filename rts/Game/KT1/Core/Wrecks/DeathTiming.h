/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Wrecks core: when a dying unit's wreck appears (death-wreck-timing). Shared by the wreck book and the unit script's
// hull hold, so the hull is never removed before its wreck is due. No engine include.
// Reference (read only): the original's Unit.lua DeathThread, StartSinking, SeabedWatcher and PlayAnimationThread.

#ifndef KT1_CORE_WRECKS_DEATHTIMING_H
#define KT1_CORE_WRECKS_DEATHTIMING_H

#include <algorithm>
#include <cmath>
#include <string_view>

namespace KT1::Core::Wrecks::Timing {

// PARITY: StartSinking hands 4 x scale to Sinker_script.lua, which waits that many TICKS (WaitTicks), not seconds, before the
// hull lets go. The hull then falls from rest, so the depth decides most of the time.
constexpr float SINK_WAIT_PER_SCALE_S = 0.4f;       // PARITY: 4 ticks of 0.1 s per unit of scale
constexpr float SINK_SCALE_MIN = 2.0f, SINK_SCALE_MAX = 7.0f;   // PARITY: the scale clamp, so 0.8-2.8 s
constexpr float SINK_ACCEL = 0.05f;                 // PARITY: Sinker_proj.bp SinkSpeed, map units/s^2 (its ballistic acceleration)
constexpr float SINK_ACCEL_SPREAD = 0.02f;          // PARITY: Sinker_script.lua, up to this much more or less, at random
constexpr float BLAST_WAIT_S = 0.5f;                // PARITY: DeathThread's random wait before anything else, 0 to this
constexpr float ELMOS_PER_MU = 8.0f;                // DESIGN: the map scale
constexpr float SQUARES_PER_SCALE = 2.0f;           // DESIGN: engine footprint squares per original size unit

// seconds to the nearest whole step, at least one: the wreck book and the hull's hold round alike, or a long hold outlasts its wreck
inline int Steps(float seconds, int stepsPerSecond) {
	constexpr float HALF = 0.5f;   // DESIGN: rounds to the nearest
	return std::max(1, static_cast<int>(std::floor(seconds * static_cast<float>(stepsPerSecond) + HALF)));
}
// how many steps before its wreck is due a hull tells the engine that it may go. PARITY: lua/sim/Unit.lua DestroyUnit: the hull goes one tick (0.1 s) after
// its wreck comes. The engine takes a unit away TAKEN steps after it was told, 0.07 s at 30 steps a second, but 0.2 s at 10
inline int HullLead(int stepsPerSecond) {
	constexpr int TAKEN = 2;       // DESIGN: CUnitHandler::Update queues the unit in the next step and deletes it in the one after
	constexpr float TICK = 0.1f;   // PARITY: one tick
	return std::max(0, TAKEN - Steps(TICK, stepsPerSecond));
}
// the original's scale: the mean of the blueprint's SizeX and SizeZ, from the engine footprint (xsize, zsize in squares)
inline float SinkScale(int xsize, int zsize) {
	return (static_cast<float>(xsize) + static_cast<float>(zsize)) * 0.5f / SQUARES_PER_SCALE;
}
// how far a hull at height y sinks, map units; the water surface is at 0, y and ground are in elmos
inline float SinkDepth(float y, float ground) {
	return std::max(0.0f, std::min(y, 0.0f) - ground) / ELMOS_PER_MU;
}
// the mean wait before a hull with no sinking animation lets go (its wreck's own time has the draw in it, SinkSeconds)
inline float SinkWait(float scale) {
	constexpr float MEAN = 0.5f;
	return BLAST_WAIT_S * MEAN + SINK_WAIT_PER_SCALE_S * std::clamp(scale, SINK_SCALE_MIN, SINK_SCALE_MAX);
}
// how long a unit with no sinking animation takes to reach the sea floor `depth` map units down. blast and accel are the two
// synchronised draws, 0 to 1.
inline float SinkSeconds(float scale, float depth, float blast, float accel) {
	const float wait = BLAST_WAIT_S * blast + SINK_WAIT_PER_SCALE_S * std::clamp(scale, SINK_SCALE_MIN, SINK_SCALE_MAX);
	const float pull = SINK_ACCEL + SINK_ACCEL_SPREAD * (2.0f * accel - 1.0f);
	return wait + std::sqrt(2.0f * depth / pull);
}
// PARITY: lua/sim/Unit.lua:1980-1987 ShallSink: a mobile unit sinks from the Water and Sub layers alone, never in the shallows or on the
// sea floor. layer: Sim/MoveTypes/SupComLayer.h
inline bool Sinks(std::string_view layer) { return layer == "water" || layer == "sub"; }
// PARITY: lua/sim/Unit.lua:1795: the layers whose wrecks keep less
inline bool Wet(std::string_view layer) { return Sinks(layer) || layer == "seabed"; }
// how long a dead hull is held: a sinking one until its wreck is due on the sea floor (`seaS`), any other as its wreck on land
inline float HullSeconds(bool sinks, float delay, float seaS, float landAnimS) {
	if (sinks) return seaS > delay ? seaS : delay;
	return landAnimS > delay ? landAnimS : delay;
}
// A hover or floating-amphibious unit rides the water layer: over water it sinks as a ship does (recheck 02-082 #2). By its eco_mode;
// the engine's floatOnWater is set only for units without a movement class.
inline bool Floats(std::string_view mode) { return mode == "hover" || mode == "floating amphibious"; }
// PARITY: Unit.lua PlayAnimationThread plays a NAVAL unit's death animation only while it sinks: a walking destroyer that dies
// ashore plays none. Our naval units are those whose code says so (T2-NAV-DEST-X is no "surface ship": it also walks).
// A shipyard is a structure (T1-FAC-NAV-Z): its animation plays wherever it stands.
inline bool Naval(std::string_view code) { return code.find("-NAV-") != std::string_view::npos && code.find("FAC-NAV-") == std::string_view::npos; }
// landS: customParams death_land_s, what a naval unit killed ashore plays instead (URS0201 has a script and a clip of its own for it).
// PARITY: AirUnit.lua, an aircraft killed in flight falls and plays none.
inline float LandAnimSeconds(float animS, bool naval, float landS = 0.0f, bool airborne = false) {
	return airborne ? 0.0f : (naval ? landS : animS);
}
// a death on land: the wreck waits for the death animation when it is longer than the death delay
// (DeathThread waits the delay, then WaitFor the death animation)
inline float LandSeconds(float delay, float animS) {
	return animS > delay ? animS : delay;
}
// PARITY: StructureUnit.lua:579-586: a building of size 1 or more is hit until its death animation ends (defaultexplosions.lua:446-451),
// then after 0.3 s comes its blast, and only then its wreck (Unit.lua:2008, :2047). A smaller one's wreck comes as its animation ends.
constexpr float BUILDING_BLAST_SCALE = 1.0f;   // PARITY: StructureUnit.lua:580, the mean of SizeX and SizeZ
constexpr float BUILDING_BLAST_S = 0.4f;       // PARITY: the 0.3 s of :584, after the first look that finds the animation over (up to 0.1 s)
// boxX, boxZ: the unit's own size (its hit box, elmos), as the blast itself is timed (Core/FxEvents/FxLogicUnits.cpp), not its footprint:
// a building on one cell is always narrower than it
inline bool BlastsAfterAnim(bool immobile, float boxX, float boxZ) {
	return immobile && (boxX + boxZ) * 0.5f / ELMOS_PER_MU >= BUILDING_BLAST_SCALE;
}
inline float BuildingSeconds(float animS, bool blastsAfter) { return (blastsAfter && animS > 0) ? animS + BUILDING_BLAST_S : animS; }
// PARITY: Unit.lua SeabedWatcher ends a ship's death animation as soon as the hull touches the sea floor. We have no clips, so
// the unit names when its original touches: `start` seconds plus `perMu` for each map unit of depth (a line through the clip's
// own path). In deep water the animation's end comes first. start 0: not known, the whole animation counts.
struct FloorTouch {
	float start = 0;   // customParams.death_floor_s
	float perMu = 0;   // customParams.death_floor_per_mu
};
inline float ClipSeconds(float animS, FloorTouch touch, float depth) {
	return touch.start > 0 ? std::min(animS, touch.start + touch.perMu * depth) : animS;
}
// the choice Book::ShipSteps makes. A death over water: a ship with a death animation leaves its wreck when the animation ends (SeabedWatcher stops on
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
