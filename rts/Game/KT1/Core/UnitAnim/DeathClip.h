/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core: the rules of a model's own death clip (roles Death, Death2 to Death5 and DeathLand of Core/UnitAnim/ClipPlayer.h, which reads and
// steps it): when it plays, how fast, and how far a sinking hull is lowered under it.
// The adapter is Rules/UnitScript/UnitScriptClips.cpp. No engine include.
//
// PARITY (Unit.lua OnKilled, PlayAnimationThread, SeabedWatcher; AirUnit.lua OnKilled): a unit plays its death animation only when
// more than half built, a naval unit's only while it sinks, a flying aircraft falls without one. A hover killed over water plays it
// while it sinks (Unit.lua:1725, ShallSink() or not NAVAL).

#ifndef KT1_CORE_UNITANIM_DEATH_CLIP_H
#define KT1_CORE_UNITANIM_DEATH_CLIP_H

#include <algorithm>
#include <cmath>

#include "Game/KT1/Core/UnitAnim/ClipPlayer.h"

namespace KT1::Core::UnitAnim::DeathClip {

constexpr float MIN_BUILT = 0.5f;   // PARITY: Unit.lua OnKilled; customParams death_clip_built for a unit with a share of its own

struct Facts {
	bool naval = false;       // Wrecks Timing::Naval
	bool overWater = false;
	bool sinks = false;       // it sinks as a hull does (a hover over water too)
	bool airborne = false;
	float built = 1.0f;
	float minBuilt = MIN_BUILT;
	int clip = 1;             // which death this is (Core/Wrecks/DeathVariants.h): 1 Death, 2 Death2, to 5 Death5
};
inline bool Whole(const Facts& f) { return f.built >= 1.0f || f.built > f.minBuilt; }

// the role of a drawn death's number
inline ClipPlayer::Role RoleOf(int clip) {
	switch (clip) {
		case 2: return ClipPlayer::DEATH2;
		case 3: return ClipPlayer::DEATH3;
		case 4: return ClipPlayer::DEATH4;
		case 5: return ClipPlayer::DEATH5;
		default: return ClipPlayer::DEATH;
	}
}
// the clip this death plays; NONE: the built-in motion
inline ClipPlayer::Role Pick(const ClipPlayer::Set& set, const Facts& f) {
	if (f.airborne || !Whole(f)) return ClipPlayer::NONE;
	if (f.naval && !f.overWater) return set.Has(ClipPlayer::DEATH_LAND) ? ClipPlayer::DEATH_LAND : ClipPlayer::NONE;
	const ClipPlayer::Role role = RoleOf(f.clip);
	if (set.Has(role)) return role;
	return set.Has(ClipPlayer::DEATH) ? ClipPlayer::DEATH : ClipPlayer::NONE;   // DESIGN: a model without that clip dies by its first
}
inline bool Is(int role) {
	return role == ClipPlayer::DEATH || role == ClipPlayer::DEATH_LAND || (role >= ClipPlayer::DEATH2 && role <= ClipPlayer::DEATH5);
}
// clip seconds a second: the clip lasts as long as the death drawn does. `seconds` 0: no variants, as authored
inline float Pace(const ClipPlayer::Clip& clip, int role, float seconds) {
	return (role == ClipPlayer::DEATH_LAND || !(seconds > 0)) ? 1.0f : clip.seconds / seconds;
}

// a sinking hull's way down; saved
struct Fall {
	float depth = 0;           // the way to the sea floor, elmos; 0: the hull stays where it is
	float start = 0;           // seconds before it goes down (customParams death_floor_s); below 0: after so many it falls from rest
	float seconds = 0;         // the whole hold: the hull is on the floor when it ends
	float shift = 0;           // where the hull stood above the unit at the kill, elmos (row MO6); it is gone as the hull lands
};
// the step the unit was killed at, from what is saved: the hull goes at `deathStep`, `seconds` after it
inline int KilledAt(const Fall& f, int deathStep, float stepsPerSecond) {
	constexpr float HALF = 0.5f;   // DESIGN: rounds to the nearest step
	return deathStep - static_cast<int>(f.seconds * stepsPerSecond + HALF);
}
template<class A> void Walk(A& a, Fall& f) { a.F(f.depth); a.F(f.start); a.F(f.seconds); }

// How far down a sinking hull is, elmos, `t` seconds after the kill. The clip only rolls and pitches it. PARITY: the hull passes each
// depth when the original's does (death_floor_s + death_floor_per_mu x depth, the line the wreck is timed by) and rests on the
// floor as its wreck comes.
inline float Lowered(const Fall& f, float t) {
	if (!(f.depth > 0) || !(f.seconds > 0)) return 0.0f;
	const float wait = std::fabs(f.start);
	const float start = wait < f.seconds ? wait : 0.0f;
	const float share = std::clamp((t - start) / (f.seconds - start), 0.0f, 1.0f);
	const float way = f.start < 0 ? share * share : share;   // PARITY: Sinker_script.lua, a steady pull from rest
	return f.depth * way - f.shift * (1.0f - way);
}

} // namespace KT1::Core::UnitAnim::DeathClip

#endif
