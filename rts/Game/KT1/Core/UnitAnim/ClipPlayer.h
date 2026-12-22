/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core: the clips a model brings for a job (a construction, later a death), played by role. The clip file is the
// model package's (tools/art/model3d/convert.py), read with the unit's definition; nothing here runs Lua. No engine include: the
// adapter (Rules/UnitScript/UnitScriptClips.cpp) says what the unit does and moves the pieces.
//
// PARITY of the build roles (lua/sim/units/ConstructionUnit.lua, cybran/CLandFactoryUnit.lua, CAirFactoryUnit.lua,
// CSeaFactoryUnit.lua, EffectUtilitiesAeon.lua, UEL0401_script.lua): a fold-out clip plays forward when work starts, holds its end,
// and plays backward from where it is when work ends; a factory's loop freezes when a build stops or is paused and goes on from
// there; a clip that follows a build stands at the unit's own fraction complete.

#ifndef KT1_CORE_UNITANIM_CLIP_PLAYER_H
#define KT1_CORE_UNITANIM_CLIP_PLAYER_H

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

#include "Game/KT1/Core/UnitAnim/AraCommander.h"

namespace KT1::Core::UnitAnim::ClipPlayer {

struct Track {
	int piece = -1;
	int axis = 0;
	bool turn = true;                       // else a move, elmos
	std::vector<AraCommander::Key> keys;    // offsets from rest; degrees or elmos
};
struct Clip {
	float seconds = 0;
	std::vector<Track> tracks;
	bool Active() const { return seconds > 0 && !tracks.empty(); }
};

// DEATH, DEATH_LAND (a naval unit killed ashore): the death rule starts them (Core/UnitAnim/DeathClip.h); a living unit never does
enum Role : int32_t { NONE = -1, BUILD_OPEN, BUILD_LOOP, BUILD_PROGRESS, DEATH, DEATH_LAND, N_ROLE };
constexpr const char* NAMES[N_ROLE] = {"BuildOpen", "BuildLoop", "BuildProgress", "Death", "DeathLand"};

struct Set {
	std::array<Clip, N_ROLE> clips;
	float playS = 0;      // customParams clip_seconds: the seconds the build clip lasts in play; 0: as authored
	bool aims = false;    // customParams clip_aim: a build arm that aims once unfolded, and turns back before it folds
	bool Has(int role) const { return role >= 0 && role < N_ROLE && clips[role].Active(); }
	bool Any() const {
		return std::any_of(clips.begin(), clips.end(), [](const Clip& c) { return c.Active(); });
	}
	// the clip that owns the pieces now; a unit under construction holds the first pose of the clip it will work with
	Role Pick(bool beingBuilt) const {
		if (beingBuilt && Has(BUILD_PROGRESS)) return BUILD_PROGRESS;
		if (Has(BUILD_OPEN)) return BUILD_OPEN;
		return Has(BUILD_LOOP) ? BUILD_LOOP : NONE;
	}
	// a build clip moves this piece, so the generic work motion leaves it alone. A death clip owns nothing while the unit lives.
	bool Owns(int piece) const {
		if (piece < 0) return false;
		for (int role = BUILD_OPEN; role < DEATH; ++role)
			for (const Track& t : clips[role].tracks) if (t.piece == piece) return true;
		return false;
	}
};

// where a unit is in its clip; saved
struct Head {
	int32_t role = NONE;
	float time = 0;        // clip seconds
	bool posed = false;    // the pieces stand at `time`
};
template<class A> void Walk(A& a, Head& h) { a.I(h.role); a.F(h.time); a.B(h.posed); }

// clip seconds a second: the clip is stretched to the seconds it lasts in play
inline float Pace(const Clip& clip, float playS) { return playS > 0 ? clip.seconds / playS : 1.0f; }

inline void Start(Head& h, Role role) { h = {role, 0.0f, false}; }
inline bool AtEnd(const Head& h, const Clip& clip) { return h.time >= clip.seconds; }

// once, held at either end; less than half a step from an end is at the end, so the clip lasts the nearest whole number of steps
inline void StepOnce(Head& h, const Clip& clip, float step, bool forward) {
	constexpr float HALF = 0.5f;   // DESIGN: rounds to the nearest step
	h.time += forward ? step : -step;
	if (forward && h.time > clip.seconds - step * HALF) h.time = clip.seconds;
	if (!forward && h.time < step * HALF) h.time = 0;
}
// round and round while it runs; else it stands where it is
inline void StepLoop(Head& h, const Clip& clip, float step, bool run) {
	if (!run) return;
	h.time += step;
	while (h.time >= clip.seconds) h.time -= clip.seconds;
}
// driven from outside, 0 to 1
inline void Follow(Head& h, const Clip& clip, float share) { h.time = std::clamp(share, 0.0f, 1.0f) * clip.seconds; }

inline const Track* Find(const Clip& clip, int piece, int axis, bool turn) {
	for (const Track& t : clip.tracks) if (t.piece == piece && t.axis == axis && t.turn == turn) return &t;
	return nullptr;
}

} // namespace KT1::Core::UnitAnim::ClipPlayer

#endif
