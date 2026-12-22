/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core: the rules of a model's own death clip (roles Death and DeathLand of Core/UnitAnim/ClipPlayer.h, which reads and
// steps it): when it plays, how it takes over from the pose the unit died in, and how far a sinking hull is lowered under it.
// The adapter is Rules/UnitScript/UnitScriptClips.cpp. No engine include.
//
// PARITY (Unit.lua OnKilled, PlayAnimationThread, SeabedWatcher; AirUnit.lua OnKilled): a unit plays its death animation only when
// more than half built, a naval unit's only while it sinks, a flying aircraft falls without one.

#ifndef KT1_CORE_UNITANIM_DEATH_CLIP_H
#define KT1_CORE_UNITANIM_DEATH_CLIP_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "Game/KT1/Core/UnitAnim/ClipPlayer.h"

namespace KT1::Core::UnitAnim::DeathClip {

constexpr float MIN_BUILT = 0.5f;   // PARITY: Unit.lua OnKilled; customParams death_clip_built for a unit with a share of its own
constexpr float BLEND_S = 0.3f;     // DESIGN: the pose it died in fades into the clip over this time

struct Facts {
	bool naval = false;       // Wrecks Timing::Naval
	bool overWater = false;
	bool sinks = false;       // it sinks as a hull does (a hover over water too)
	bool airborne = false;
	float built = 1.0f;
	float minBuilt = MIN_BUILT;
};
inline bool Whole(const Facts& f) { return f.built >= 1.0f || f.built > f.minBuilt; }

// the clip this death plays; NONE: the built-in motion
inline ClipPlayer::Role Pick(const ClipPlayer::Set& set, const Facts& f) {
	if (f.airborne || !Whole(f) || (f.sinks && !f.naval)) return ClipPlayer::NONE;
	const ClipPlayer::Role role = (f.naval && !f.overWater) ? ClipPlayer::DEATH_LAND : ClipPlayer::DEATH;
	return set.Has(role) ? role : ClipPlayer::NONE;
}
inline bool Is(int role) { return role == ClipPlayer::DEATH || role == ClipPlayer::DEATH_LAND; }

// what the death took over; saved
struct Fall {
	std::vector<float> from;   // by track: how far the piece stood from its rest, degrees or elmos
	float depth = 0;           // the way to the sea floor, elmos; 0: the hull stays where it is
	float start = 0;           // seconds before it goes down (customParams death_floor_s)
	float seconds = 0;         // the whole hold: the hull is on the floor when it ends
};
template<class A> void Walk(A& a, Fall& f, uint32_t count) {
	f.from.resize(count);
	for (float& v : f.from) a.F(v);
	a.F(f.depth); a.F(f.start); a.F(f.seconds);
}

// an angle in degrees, folded to (-180, 180]: the pose it died in fades the short way round
inline float Fold(float degrees) {
	constexpr float FULL = 360.0f, HALF = 180.0f;   // DESIGN: math constants
	degrees = std::fmod(degrees, FULL);
	if (degrees > HALF) return degrees - FULL;
	return degrees <= -HALF ? degrees + FULL : degrees;
}

// A track's offset from rest `time` seconds into the clip. The clip starts at rest, the unit where it died, so nothing jumps.
// DESIGN: what a piece was turned to about its upright axis stays (an aimed turret or a twisted body falls the way it faces).
inline float Offset(const ClipPlayer::Track& track, float from, float time) {
	constexpr int UPRIGHT = 1;
	const float left = (track.turn && track.axis == UPRIGHT) ? 1.0f : std::max(0.0f, 1.0f - time / BLEND_S);
	return AraCommander::Sample(track.keys, time) + from * left;
}

// How far down a sinking hull is, elmos, `t` seconds after the kill. The clip only rolls and pitches it. PARITY: the hull passes each
// depth when the original's does (death_floor_s + death_floor_per_mu x depth, the line the wreck is timed by) and rests on the
// floor as its wreck comes.
inline float Lowered(const Fall& f, float t) {
	if (!(f.depth > 0) || !(f.seconds > 0)) return 0.0f;
	const float start = f.start < f.seconds ? std::max(0.0f, f.start) : 0.0f;
	return f.depth * std::clamp((t - start) / (f.seconds - start), 0.0f, 1.0f);
}

} // namespace KT1::Core::UnitAnim::DeathClip

#endif
