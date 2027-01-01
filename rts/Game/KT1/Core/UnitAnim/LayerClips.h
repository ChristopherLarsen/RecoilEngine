/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 UnitAnim core: the model's clips that run beside its main one (ClipPlayer.h): a reload, a pump, landing gear, an upgrade. Each
// has its own time, and fades in from the pose it finds. No engine include: the adapter (Rules/UnitScript/UnitScriptLayers.cpp) says
// what the unit does and moves the pieces.
//
// PARITY of when they play (the original's unit scripts): Unit.lua OnStopBeingBuilt (PermOpen, Surface) and OnMotionVertEventChange
// (Surface); SShieldStructureUnit.lua, UEL0307 and UAL0307 (with the shield, and back); the extractors' OnProductionPaused (a loop
// that stands still while off); TConstructionUnit.lua and CConstructionUnit.lua (Water); UEA0107, URA0107, URA0104 (Land, TakeOff);
// FactoryUnit.lua FinishBuildThread (FinishBuildLand); URS0201_script.lua TransformThread (Transform, a ship that walks ashore); Unit.lua OnStartTransportBeamUp and
// OnDetachedFromTransport (Fold, Unfold); an upgrade's clip stands at the new unit's fraction complete.
// DESIGN, the original has neither: CargoOpen opens a transport's clamps and bay doors while it loads or unloads, and shuts them again; DeckLift
// goes to its end and back for each aircraft that leaves a carrier or comes aboard. Both only move what is drawn.

#ifndef KT1_CORE_UNITANIM_LAYER_CLIPS_H
#define KT1_CORE_UNITANIM_LAYER_CLIPS_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include "Game/KT1/Core/UnitAnim/ClipPlayer.h"

namespace KT1::Core::UnitAnim::LayerClips {

using ClipPlayer::Clip;
using ClipPlayer::Track;

enum Role : int32_t { RELOAD, FINISH_LAND, ACTIVATE, OPEN, PERM_OPEN, SURFACE, WATER, LAND, TAKE_OFF, UPGRADE, TRANSFORM, FOLD, UNFOLD, CARGO, DECK, N_ROLE };   // saved in this order: a new role goes last
constexpr const char* NAMES[N_ROLE] = {"Reload", "FinishBuildLand", "Activate", "Open", "PermOpen", "Surface", "Water", "Land", "TakeOff", "Upgrade", "Transform", "Fold", "Unfold", "CargoOpen", "DeckLift"};

// how a clip's time goes. NONE: no clip. ONCE: when the unit is built, held at its first pose until then. HELD: forward while
// wanted, backward while not. LOOP: round while wanted, else it stands. BUILT: with the end of the unit's own construction (BuiltTime).
// The rest are one role's own (the functions below).
enum class Drive : uint8_t { NONE, ONCE, HELD, LOOP, BUILT, OWN };

struct Set {
	std::array<Clip, N_ROLE> clips;
	std::array<Drive, N_ROLE> drives{};
	std::array<float, N_ROLE> paces{};   // clip seconds a second; 0: as authored
	float Pace(int role) const { return paces[role] > 0 ? paces[role] : 1.0f; }
	bool Has(int role) const { return role >= 0 && role < N_ROLE && drives[role] != Drive::NONE; }
	bool Any() const { return std::any_of(drives.begin(), drives.end(), [](Drive d) { return d != Drive::NONE; }); }
	bool Moves(int role, int piece) const {
		if (piece < 0 || !Has(role)) return false;
		return std::any_of(clips[role].tracks.begin(), clips[role].tracks.end(), [piece](const Track& t) { return t.piece == piece; });
	}
	// the generic motion (door, activation, landing gear) leaves such a piece alone, also while its clip stands
	bool Owns(int piece) const {
		if (piece < 0) return false;
		for (const int role : {ACTIVATE, OPEN, PERM_OPEN, LAND, TAKE_OFF, CARGO, DECK}) if (Moves(role, piece)) return true;
		return false;
	}
};

inline bool EndsAtRest(const Clip& clip) {
	constexpr float SAME = 0.01f;   // DESIGN: degrees or elmos, one pose
	return std::all_of(clip.tracks.begin(), clip.tracks.end(), [](const Track& t) { return t.keys.empty() || std::fabs(t.keys.back().value) <= SAME; });
}

// a clip's place; saved
struct Layer {
	float time = 0;            // clip seconds
	bool posed = false;        // the pieces have stood at `time`
	bool live = false;         // it moved the pieces in the last step; else others may have moved them since
	float age = 0;             // seconds since it took the pieces over
	std::vector<float> from;   // what each track stood off the clip then; empty: nothing to fade
};
template<class A> void Walk(A& a, Layer& l) {
	a.F(l.time); a.B(l.posed); a.B(l.live); a.F(l.age);
	int32_t n = static_cast<int32_t>(l.from.size());
	a.I(n);
	l.from.resize(n < 0 || n > ClipPlayer::MAX_BLENDED ? 0 : n);
	for (float& v : l.from) a.F(v);
}

// all of a unit's layers and what drives them; saved
struct State {
	std::vector<Layer> layers;   // N_ROLE, or none: a unit without such clips
	int32_t leaving = -1;        // the product a factory lets out
	bool salvo = false;          // the reload weapon has fired and its salvo has not ended
	bool reloading = false;
	int32_t hidden = 0;          // bit k: the carried missile k is gone
	int32_t still = 0;           // bit k: missile k still hangs on during this reload, so its clamp stays shut
	bool bay = false;            // the bay doors are wanted open
	bool aimed = false;          // a weapon of the unit has had a target
	bool folds = false;          // the cargo's clip goes towards the folded pose
	float foldWait = 0;          // seconds since it was picked up or set down, until the clip turns round
	bool deck = false;           // the deck lift is on its way to its end
};
// `roles`: how many the record has. The clips an older one lacks stand at their start and leave the pieces alone.
constexpr int32_t ROLES_BEFORE_FOLD = FOLD, ROLES_BEFORE_CARGO = CARGO;
template<class A> void Walk(A& a, State& s, int32_t roles = N_ROLE) {
	int32_t n = s.layers.empty() ? 0 : roles;
	a.I(n);
	s.layers.resize(n == roles ? N_ROLE : 0);
	if (n != roles) return;
	for (int32_t k = 0; k < roles; ++k) Walk(a, s.layers[k]);
	for (int32_t k = roles; k < N_ROLE; ++k) { s.layers[k] = {}; s.layers[k].posed = true; }
	a.I(s.leaving); a.B(s.salvo); a.B(s.reloading); a.I(s.hidden); a.I(s.still); a.B(s.bay); a.B(s.aimed);
	if (roles > ROLES_BEFORE_FOLD) { a.B(s.folds); a.F(s.foldWait); }
	else { s.folds = false; s.foldWait = 0; }
	if (roles > ROLES_BEFORE_CARGO) a.B(s.deck);
	else s.deck = false;
}

// A ship with legs (Transform: 0 afloat, its end standing ashore). Its walk clips are made on the standing pose, so they play only
// there, and when it stops the layer holds that pose, not the model's rest pose, which is the floating one.
enum class Legs { FOLDED, MOVING, STANDING };
inline Legs LegsOf(float time, float seconds) { return time <= 0 ? Legs::FOLDED : (time < seconds ? Legs::MOVING : Legs::STANDING); }

// one step towards an end; less than half a step from it is at it, so a clip lasts the nearest whole number of steps
inline float Toward(float time, float seconds, float step, bool forward) {
	constexpr float HALF = 0.5f;   // DESIGN: rounds to the nearest step
	time += forward ? step : -step;
	if (time > seconds - step * HALF && forward) return seconds;
	return (!forward && time < step * HALF) ? 0.0f : time;
}
inline float Round(float time, float seconds, float step) {
	time += step;
	while (time >= seconds) time -= seconds;
	return time;
}
inline float Next(Drive drive, float time, float seconds, float step, bool want) {
	switch (drive) {
		case Drive::ONCE: return want ? Toward(time, seconds, step, true) : time;
		case Drive::HELD: return Toward(time, seconds, step, want);
		case Drive::LOOP: return want ? Round(time, seconds, step) : time;
		default: return time;
	}
}

// PARITY: EffectUtilitiesAeon.lua CreateAeonColossusBuildingEffectsThread: the clip runs over the last fifth of the build, slowly at first
inline float BuiltTime(float progress, float seconds) {
	constexpr float FROM = 0.8f;   // PARITY: the share built when it begins
	const float p = std::clamp((progress - FROM) / (1.0f - FROM), 0.0f, 1.0f);
	return p * p * p * seconds;
}

// A hull that dives and comes up. PARITY: Unit.lua OnMotionVertEventChange: backward from the start of the dive, forward once it is up.
// `calm`: it neither sinks nor rises
inline float SurfaceTime(float time, float seconds, float step, bool under, bool sinks, bool calm) {
	if (under) return 0.0f;
	if (sinks) return Toward(time, seconds, step, false);
	return time > 0 || calm ? Toward(time, seconds, step, true) : time;
}

// the upgrade's clip: at the new unit's fraction complete; a cancelled one runs back to the first pose
constexpr float UPGRADE_BACK_S = 2.0f;   // DESIGN: seconds the whole clip would take back
inline float UpgradeTime(float time, float seconds, float step, bool upgrading, float share) {
	const float to = upgrading ? std::clamp(share, 0.0f, 1.0f) * seconds : 0.0f;
	return to >= time ? to : std::max(to, time - step * seconds / UPGRADE_BACK_S);
}

// Landing gear with a clip each way. PARITY: URA0107_script.lua: down plays Land, an aborted landing plays it back, and what has
// landed goes up with TakeOff. Without a TakeOff clip Land runs back.
struct Gear { float land = 0, takeOff = 0; bool rising = false; };
inline Gear GearStep(Gear g, float landS, float takeOffS, float step, bool down) {
	if (down) {
		if (g.rising) { g.land = landS * (1.0f - g.takeOff / takeOffS); g.takeOff = 0; g.rising = false; }
		g.land = Toward(g.land, landS, step, true);
		return g;
	}
	if (!g.rising && takeOffS > 0 && g.land >= landS) { g.rising = true; g.takeOff = 0; }
	if (!g.rising) { g.land = Toward(g.land, landS, step, false); return g; }
	g.takeOff = Toward(g.takeOff, takeOffS, step, true);
	if (g.takeOff >= takeOffS) g = {};
	return g;
}

// The cargo's Fold and Unfold. PARITY: without an Unfold clip it is open at once: Unit.lua:4725-4751 plays the fold clip again at rate -1,
// and a clip starts at time 0, where a rate under 0 holds it (faf-re animation/CAnimationManipulator.cpp:1322-1349, 1541)
inline Gear CargoStep(Gear g, float foldS, float unfoldS, float step, bool folds) {
	if (!folds && !(unfoldS > 0)) return {};
	return GearStep(g, foldS, unfoldS, step, folds);
}

// Which way the cargo's clip goes. PARITY: Unit.lua TransportAnimationThread: WaitSeconds(.5) before the clip, picked up or set down.
// DESIGN: one set down again within the wait does not fold at all
constexpr float FOLD_WAIT_S = 0.5f;   // PARITY: the same
inline bool FoldTurns(bool folds, float& wait, float step, bool carried) {
	if (carried == folds) { wait = 0; return folds; }
	wait = Toward(wait, FOLD_WAIT_S, step, true);
	if (wait < FOLD_WAIT_S) return folds;
	wait = 0;
	return carried;
}

// A carried missile is gone once its share of the salvo has left: `gone` of `size` shots, `n` missiles. Bits of `hidden`.
inline int32_t Fired(int gone, int size, int n) {
	int32_t bits = 0;
	for (int k = 0; k < n; ++k) if (gone * n >= (k + 1) * size) bits |= 1 << k;
	return bits;
}

// The layer takes its pieces over: `off` is what each track stands off the clip now. A clip the unit is born with takes over nothing.
inline void Take(Layer& l, const Clip& clip, std::vector<float> off) {
	constexpr float CIRCLE = 360.0f;
	l.age = 0;
	l.live = true;
	l.from.clear();
	if (!l.posed) return;
	for (size_t i = 0; i < off.size() && i < clip.tracks.size(); ++i)
		if (clip.tracks[i].turn) off[i] -= CIRCLE * std::floor(off[i] / CIRCLE + 0.5f);   // DESIGN: half a circle either way
	l.from = std::move(off);
}
inline bool Fading(const Layer& l) { return !l.from.empty() && l.age < ClipPlayer::BLEND_S; }
inline float Shown(const Layer& l, const Clip& clip, size_t track) {
	const float value = AraCommander::Sample(clip.tracks[track].keys, l.time);
	return track < l.from.size() ? value + l.from[track] * std::max(0.0f, 1.0f - l.age / ClipPlayer::BLEND_S) : value;
}

} // namespace KT1::Core::UnitAnim::LayerClips

#endif
