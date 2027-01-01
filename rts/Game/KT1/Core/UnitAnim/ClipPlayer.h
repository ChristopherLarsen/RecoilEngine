/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core: the clips a model brings for a job (a construction, later a death), played by role. The clip file is the
// model package's (tools/art/model3d/convert.py), read with the unit's definition; nothing here runs Lua. No engine include: the
// adapter (Rules/UnitScript/UnitScriptClips.cpp) says what the unit does and moves the pieces.
//
// PARITY of the build roles (lua/sim/units/ConstructionUnit.lua, cybran/CLandFactoryUnit.lua, CAirFactoryUnit.lua,
// CSeaFactoryUnit.lua, EffectUtilitiesAeon.lua, UEL0401_script.lua): a fold-out clip plays forward when work starts, holds its end,
// and plays backward from where it is when work ends; a factory's loop freezes when a build stops or is paused and goes on from
// there, except idle naval cranes (ParkLoop below). A clip that follows a build stands at the unit's own fraction complete.

#ifndef KT1_CORE_UNITANIM_CLIP_PLAYER_H
#define KT1_CORE_UNITANIM_CLIP_PLAYER_H

#include <algorithm>
#include <array>
#include <cmath>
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
	bool loop = false;                      // the file's own word; the build roles do not ask it
	std::vector<Track> tracks;
	bool Active() const { return seconds > 0 && !tracks.empty(); }
};

// UNPACK: a weapon that unpacks before it fires, packed at the first pose and ready at the last
// DEATH, DEATH2 to DEATH5 (the original's other death animations), DEATH_LAND (a naval unit killed ashore): the death rule starts them (Core/UnitAnim/DeathClip.h); a living unit never does
// ARMS_DEPLOY, ARMS_STOW: bring a factory's arms from rest to where its build loop starts, and back (ArmsRole)
enum Role : int32_t { NONE = -1, BUILD_OPEN, BUILD_LOOP, BUILD_PROGRESS, DEATH, DEATH_LAND, UNPACK, DEATH2, DEATH3, DEATH4, DEATH5, ARMS_DEPLOY, ARMS_STOW, N_ROLE };   // saved: a new role goes last
constexpr const char* NAMES[N_ROLE] = {"BuildOpen", "BuildLoop", "BuildProgress", "Death", "DeathLand", "Unpack", "Death2", "Death3", "Death4", "Death5", "ArmsDeploy", "ArmsStow"};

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
		if (Has(BUILD_LOOP)) return BUILD_LOOP;
		return Has(UNPACK) ? UNPACK : NONE;
	}
	// a clip of a living unit moves the piece; a death clip's pieces keep their own motion until the unit dies
	bool Owns(int piece) const {
		if (piece < 0) return false;
		for (const int role : {BUILD_OPEN, BUILD_LOOP, BUILD_PROGRESS, UNPACK})
			for (const Track& t : clips[role].tracks) if (t.piece == piece) return true;
		return false;
	}
};

// where a unit is in its clip; saved
struct Head {
	int32_t role = NONE;
	float time = 0;        // clip seconds
	bool posed = false;    // the pieces stand at `time`
	bool held = false;     // stopped for good where it is (Hold)
	std::vector<float> from;   // the offsets the pieces had when the clip started, one a track; empty: no blend
};
constexpr int32_t MAX_BLENDED = 4096;   // DESIGN: more tracks than any model has; a longer list is a broken save
template<class A> void WalkPlace(A& a, Head& h) { a.I(h.role); a.F(h.time); a.B(h.posed); }   // all that the 1228 release saved
template<class A> void Walk(A& a, Head& h) {
	WalkPlace(a, h);
	a.B(h.held);
	int32_t n = static_cast<int32_t>(h.from.size());
	a.I(n);
	h.from.resize(n < 0 || n > MAX_BLENDED ? 0 : n);
	for (float& v : h.from) a.F(v);
}

// clip seconds a second: the clip is stretched to the seconds it lasts in play
inline float Pace(const Clip& clip, float playS) { return playS > 0 ? clip.seconds / playS : 1.0f; }

inline void Start(Head& h, Role role) { h = {}; h.role = role; }
// a clip that takes over from any pose: `now` is the pieces' offsets, one a track in the clip's order. What each one stands off the
// clip's first key is carried into the clip, a turn the short way round.
constexpr float BLEND_S = 0.3f;   // DESIGN: the pose it took over fades into the clip over this time, so that nothing jumps
inline float Wrapped(float degrees) { return degrees - 360.0f * std::floor(degrees / 360.0f + 0.5f); }   // DESIGN: degrees, half a circle either way
// One orientation has two sets of the engine's angles (the model turns about z, then x, then y): (x, y, z) and (180 - x, y + 180, z + 180). A
// clip's exporter may give either, and a fade between them would swing the piece right round. `now` holds the tracks' values; a piece
// that all three turns move takes the set nearer to the clip's own at `time`.
inline void NearerAngles(const Clip& clip, float time, std::vector<float>& now) {
	constexpr size_t AXES = 3;
	constexpr float HALF = 180.0f;   // DESIGN: degrees
	for (size_t i = 0; i < clip.tracks.size() && i < now.size(); ++i) {
		if (!clip.tracks[i].turn || clip.tracks[i].axis != 0) continue;
		size_t at[AXES] = {i, now.size(), now.size()};
		for (size_t k = 0; k < clip.tracks.size() && k < now.size(); ++k)
			if (clip.tracks[k].turn && clip.tracks[k].piece == clip.tracks[i].piece) at[clip.tracks[k].axis] = k;
		if (at[1] == now.size() || at[2] == now.size()) continue;
		const float other[AXES] = {HALF - now[at[0]], now[at[1]] + HALF, now[at[2]] + HALF};
		float asIs = 0, turned = 0;
		for (size_t a = 0; a < AXES; ++a) {
			const float want = AraCommander::Sample(clip.tracks[at[a]].keys, time);
			asIs += std::fabs(Wrapped(now[at[a]] - want));
			turned += std::fabs(Wrapped(other[a] - want));
		}
		if (turned < asIs) for (size_t a = 0; a < AXES; ++a) now[at[a]] = other[a];
	}
}
inline void StartFrom(Head& h, Role role, const Clip& clip, std::vector<float> now) {
	NearerAngles(clip, 0.0f, now);
	constexpr float CIRCLE = 360.0f;
	Start(h, role);
	h.from.assign(clip.tracks.size(), 0.0f);
	for (size_t i = 0; i < h.from.size() && i < now.size(); ++i) {
		const Track& t = clip.tracks[i];
		float off = now[i] - (t.keys.empty() ? 0.0f : t.keys.front().value);
		if (t.turn) off -= CIRCLE * std::floor(off / CIRCLE + 0.5f);   // DESIGN: half a circle either way
		h.from[i] = off;
	}
}
// What a track shows at `time`: its own value and what is left of the pose the clip took over. DESIGN: what a piece was turned to
// about its upright axis stays (an aimed turret or a twisted body falls the way it faces).
inline float Shown(const Head& h, const Clip& clip, size_t track, float time) {
	constexpr int UPRIGHT = 1;
	const Track& t = clip.tracks[track];
	const float value = AraCommander::Sample(t.keys, time);
	if (track >= h.from.size()) return value;
	return value + h.from[track] * ((t.turn && t.axis == UPRIGHT && h.role != ARMS_STOW) ? 1.0f : std::max(0.0f, 1.0f - time / BLEND_S));
}
// stops the clip for good in the pose it shows
inline void Hold(Head& h) { h.held = true; }
inline bool AtEnd(const Head& h, const Clip& clip) { return h.time >= clip.seconds; }

// once, held at either end; less than half a step from an end is at the end, so the clip lasts the nearest whole number of steps
inline void StepOnce(Head& h, const Clip& clip, float step, bool forward) {
	constexpr float HALF = 0.5f;   // DESIGN: rounds to the nearest step
	if (h.held) return;
	h.time += forward ? step : -step;
	if (forward && h.time > clip.seconds - step * HALF) h.time = clip.seconds;
	if (!forward && h.time < step * HALF) h.time = 0;
}
// round and round while it runs; else it stands where it is
inline void StepLoop(Head& h, const Clip& clip, float step, bool run) {
	if (!run || h.held) return;
	h.time += step;
	while (h.time >= clip.seconds) h.time -= clip.seconds;
}
// DESIGN: after release, return a naval crane along its authored stroke to the
// nearer rest key. Do not sweep through another work cycle over the departing hull.
// Allow at most 1.5 s for the half-cycle, including the long T1 loop. The saved
// clock is sufficient to resume a build or continue parking after a load.
// Report forward travel even on the final wrap to zero for the animation probe.
inline bool ParkLoop(Head& h, const Clip& clip, float step, float dt) {
	constexpr float HALF = 0.5f, RETURN_S = 1.5f;
	if (h.held || h.time <= 0.0f) return false;
	const bool forward = h.time >= clip.seconds * HALF;
	StepOnce(h, clip, std::max(step, clip.seconds * HALF * dt / RETURN_S), forward);
	if (h.time == clip.seconds) h.time = 0.0f;
	return forward;
}
// driven from outside, 0 to 1
inline void Follow(Head& h, const Clip& clip, float share) { h.time = std::clamp(share, 0.0f, 1.0f) * clip.seconds; }

// the unpack clip goes to where the weapon's unpack stands (0 packed, 1 ready), which moves in the animation's own longer steps: no
// faster than the unpack itself, a frame at a time, so it is at an end no later than one of those steps after the weapon
inline void Approach(Head& h, const Clip& clip, float share, float step) {
	if (h.held) return;
	const float to = std::clamp(share, 0.0f, 1.0f) * clip.seconds;
	h.time = h.time < to ? std::min(to, h.time + step) : std::max(to, h.time - step);
}

// A build loop that starts away from rest needs the two clips that lead to it and back: the one ends where the loop starts, the other starts
// there, and both have rest at their far end. Each moves every piece that the loop moves.
inline bool ArmsFit(const Set& set) {
	constexpr float SAME = 0.05f;   // DESIGN: degrees or elmos, one pose
	if (!set.Has(BUILD_LOOP) || !set.Has(ARMS_DEPLOY) || !set.Has(ARMS_STOW)) return false;
	const Clip& loop = set.clips[BUILD_LOOP];
	const auto meets = [&](const Clip& clip, bool atEnd) {
		const auto near = [](float a, float b) { return std::fabs(a - b) <= SAME; };
		if (clip.tracks.size() != loop.tracks.size()) return false;
		return std::all_of(loop.tracks.begin(), loop.tracks.end(), [&](const Track& l) {
			const auto t = std::find_if(clip.tracks.begin(), clip.tracks.end(), [&](const Track& c) { return c.piece == l.piece && c.axis == l.axis && c.turn == l.turn; });
			if (t == clip.tracks.end() || t->keys.empty() || l.keys.empty()) return false;
			const float there = atEnd ? t->keys.back().value : t->keys.front().value, rest = atEnd ? t->keys.front().value : t->keys.back().value;
			return near(there, l.keys.front().value) && near(there, l.keys.back().value) && near(rest, 0.0f);
		});
	};
	return meets(set.clips[ARMS_DEPLOY], true) && meets(set.clips[ARMS_STOW], false);
}
// which of the three plays next. At rest the arms stand at the first pose of ARMS_DEPLOY
inline Role ArmsRole(const Head& h, const Set& set, bool work) {
	switch (h.role) {
		case ARMS_DEPLOY: return work && AtEnd(h, set.clips[ARMS_DEPLOY]) ? BUILD_LOOP : ARMS_DEPLOY;
		case BUILD_LOOP: return work ? BUILD_LOOP : ARMS_STOW;
		case ARMS_STOW: return AtEnd(h, set.clips[ARMS_STOW]) ? ARMS_DEPLOY : ARMS_STOW;
		default: return ARMS_DEPLOY;
	}
}

inline const Track* Find(const Clip& clip, int piece, int axis, bool turn) {
	for (const Track& t : clip.tracks) if (t.piece == piece && t.axis == axis && t.turn == turn) return &t;
	return nullptr;
}

} // namespace KT1::Core::UnitAnim::ClipPlayer

#endif
