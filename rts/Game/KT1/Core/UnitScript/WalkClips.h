/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitScript: a unit (of any locomotion) that plays its model's own Walk, TurnLeft and TurnRight clips (customParams walk_clips) in place
// of the generic leg cycle. A unit that also walks afloat may bring WalkWater and WaterPose: it strides with the one and stands in the
// other on the water, and goes over from the land clips to these, and back, by its share of the layer change.

#ifndef KT1_CORE_UNIT_SCRIPT_WALK_CLIPS_H
#define KT1_CORE_UNIT_SCRIPT_WALK_CLIPS_H

#include <cmath>
#include <vector>

#include "Game/KT1/Core/UnitAnim/ClipPlayer.h"

namespace KT1::Core::UnitScript::WalkClips {

using UnitAnim::ClipPlayer::Clip;
using UnitAnim::ClipPlayer::Track;
enum Which { WALK, TURN_LEFT, TURN_RIGHT, COUNT, REST = COUNT };
constexpr const char* NAMES[COUNT] = {"Walk", "TurnLeft", "TurnRight"};
enum Afloat { WALK_WATER, WATER_POSE, N_AFLOAT };
constexpr const char* AFLOAT_NAMES[N_AFLOAT] = {"WalkWater", "WaterPose"};

// one axis of one piece that any of the clips moves, and its track in each; -1: that clip leaves it at rest
struct Joint {
	int piece = -1, axis = 0;
	bool turn = true;
	int land[COUNT] = {-1, -1, -1};
	int afloat[N_AFLOAT] = {-1, -1};
};

// all three or none: a model or a file short of one keeps the generic cycle
struct Set {
	Clip clips[COUNT];
	Clip afloat[N_AFLOAT];                              // both or none
	std::vector<Joint> joints;                          // Join: filled only with both
	float rate = 0;                                     // the original's Display.AnimationWalkRate; 0: none named
	// The original plays the walk at rate x speed / MaxSpeed clip seconds a second, which is one clip loop for this far gone.
	float Stride(float vmax) const { return vmax * clips[WALK].seconds / rate; }
	// Turning on the spot the original plays at a quarter of the rate; with no rate the turn clips run in real time.
	float TurnPace() const { return rate > 0 ? 0.25f * rate : 1.0f; }
	bool Active() const {
		for (const Clip& c : clips)
			if (c.seconds <= 0 || c.tracks.empty()) return false;
		return true;
	}
	bool HasWater() const { return !joints.empty(); }
	// A clip with a rate is posed every sim frame. Once a 0.1 s tick is too seldom: a short loop gets under four poses and plays a false,
	// slower step (film L22018), and between the poses of a longer one the feet cut the corner through the ground (playtest bug 10: up to
	// 0.8 elmos for loops of 0.45 to 1.6 s with every joint in step, under 0.1 at every frame).
	bool Fine(int which) const { return rate > 0 && which < COUNT; }
	// The clips do not all move the same pieces. What one leaves out has to go back to rest, so the poses are made over all of them.
	void Join() {
		joints.clear();
		if (!Active()) return;
		for (const Clip& c : afloat) if (!c.Active()) return;
		const auto add = [this](const Clip& clip, int which, bool water) {
			for (size_t i = 0; i < clip.tracks.size(); ++i) {
				const Track& t = clip.tracks[i];
				size_t at = 0;
				while (at < joints.size() && !(joints[at].piece == t.piece && joints[at].axis == t.axis && joints[at].turn == t.turn)) ++at;
				if (at == joints.size()) {
					Joint joint;
					joint.piece = t.piece; joint.axis = t.axis; joint.turn = t.turn;
					joints.push_back(joint);
				}
				(water ? joints[at].afloat : joints[at].land)[which] = static_cast<int>(i);
			}
		};
		for (int c = 0; c < COUNT; ++c) add(clips[c], c, false);
		for (int c = 0; c < N_AFLOAT; ++c) add(afloat[c], c, true);
	}
};

// turnRate: radians a second, the heading rising to the left
inline Which Pick(bool moving, bool turning, float turnRate) {
	if (moving) return WALK;
	if (!turning) return REST;
	return turnRate > 0 ? TURN_LEFT : TURN_RIGHT;
}

// the walk follows the distance walked (phase 0..1, one clip a stride); a turn on the spot the clock, at the set's pace
inline float TimeIn(const Clip& clip, Which which, float phase, float clock, float turnPace = 1.0f) {
	return which == WALK ? phase * clip.seconds : std::fmod(clock * turnPace, clip.seconds);
}

// The way a turn goes from `now` to `to`, radians, 0 to pi. The script system keeps a piece's angle at 0 to 2 pi and turns it the short
// way, so the plain difference of an angle below rest is a whole turn too much: that joint got there in one frame and the others of the
// leg in three, which put a foot up to 4.8 elmos into the ground (playtest bug 10).
inline float TurnWay(float to, float now) {
	constexpr float TAU = 6.283185307179586f;
	const float way = std::fabs(to - now);
	const float rest = way - TAU * std::floor(way / TAU);
	return rest > 0.5f * TAU ? TAU - rest : rest;
}

// the phase `s` seconds after a tick left it at `phase`, at `rate` strides a second (below 0 backwards)
inline float PhaseAfter(float phase, float rate, float s) {
	const float at = phase + rate * s;
	return at - std::floor(at);
}

// Where a joint of a set with water clips stands, off its rest: `landTime` in the land clip `which`, `phase` (0..1) of the stride
// afloat, `share` of the way from the land pose (0) to the water pose (1). A turn on the spot strides afloat too: there is no turn
// clip for it. PARITY: SRL0310_script.lua OnLayerChange and OnMotionHorzEventChange: a walk of its own on each layer.
// DESIGN: standing afloat is the still WaterPose; the original stops its walk in mid stride.
inline float Offset(const Set& set, const Joint& joint, Which which, float landTime, float phase, float share) {
	const auto at = [](const Clip& clip, int track, float time) {
		return track < 0 ? 0.0f : UnitAnim::AraCommander::Sample(clip.tracks[track].keys, time);
	};
	const float land = which == REST ? 0.0f : at(set.clips[which], joint.land[which], landTime);
	if (share <= 0) return land;
	const Afloat own = which == REST ? WATER_POSE : WALK_WATER;
	const float water = at(set.afloat[own], joint.afloat[own], own == WATER_POSE ? 0.0f : phase * set.afloat[own].seconds);
	return share >= 1 ? water : land + (water - land) * share;
}

} // namespace KT1::Core::UnitScript::WalkClips

#endif
