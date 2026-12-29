/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
// KT1 DESIGN: the authored mast follows the radar's own emission. RadarRetract is RadarDeploy backwards,
// so a switch mid-stroke reverses the same saved activation clock. The old PM rig keeps Radar.h.

#ifndef KT1_CORE_UNITANIM_RADAR_CLIP_H
#define KT1_CORE_UNITANIM_RADAR_CLIP_H

#include "Game/KT1/Core/UnitAnim/LayerClips.h"
#include "Game/KT1/Core/UnitAnim/Radar.h"

namespace KT1::Core::UnitAnim::RadarClip {

constexpr int UP = 1;   // DESIGN: Y
struct Head {   // R5 pieces outside the PM rig. Derived from the model, never saved.
	int lift, tilt, feed;
	int slides[N_RADAR_PETAL];
};

inline bool Fits(const ClipPlayer::Clip& clip, const RadarSaved& rig, const Head& head) {
	if (!clip.Active() || clip.loop || LayerClips::EndsAtRest(clip)) return false;
	constexpr int X_AXIS = 0, Z_AXIS = 2;
	const auto has = [&](int piece, int axis, bool turn) {
		return piece >= 0 && ClipPlayer::Find(clip, piece, axis, turn) != nullptr;
	};
	const auto turns = [&](int piece) { return has(piece, X_AXIS, true) && has(piece, UP, true) && has(piece, Z_AXIS, true); };
	const auto* spin = ClipPlayer::Find(clip, rig.pieces[RD_SPIN], UP, true);
	if (!spin || spin->keys.empty() || spin->keys.back().value != 0.0f) return false;
	for (int i = 0; i < N_RADAR_MAST; ++i)
		if (!has(rig.pieces[i], UP, false)) return false;
	if (!has(head.lift, UP, false) || !has(head.tilt, X_AXIS, true) || !turns(head.feed)) return false;
	for (int i = 0; i < N_RADAR_PETAL; ++i) {
		if (!turns(rig.pieces[RD_PETAL0 + i]) || !has(head.slides[i], Z_AXIS, false)) return false;
		// DESIGN: only slides 2 and 5 travel straight along Z.
		if (i != 1 && i != 4 && !has(head.slides[i], X_AXIS, false)) return false;
	}
	return true;
}

// Only a PM save has a moving radar and an unused activation layer. Capture even an idle target once,
// so the old motors are removed and a disabled, nearly stowed mast fades closed without first rising.
inline bool TakeLegacy(LayerClips::Layer& layer, const RadarState& old, float end, bool open) {
	if (layer.posed || old.phase == DP_STOWED) return false;
	layer.posed = true;
	layer.time = open ? end : 0.0f;
	return true;
}

enum class Action { Pose, Sweep, Home, Wait };

// The clip owns yaw until fully open. Turn home before folding. A restart during that turn resumes the sweep.
inline Action Step(LayerClips::Layer& layer, float end, float step, bool emitting, bool spinning, bool turning, bool resumed) {
	if (resumed) {   // Upgrade at zero is the deployed pose, even if it started part way through a stroke
		layer.time = end;
		return Action::Pose;
	}
	if (layer.time >= end && layer.posed && !LayerClips::Fading(layer)) {
		if (emitting) return Action::Sweep;
		if (spinning) return Action::Home;
		if (turning) return Action::Wait;
	}
	layer.time = LayerClips::Toward(layer.time, end, step, emitting);
	return Action::Pose;
}

} // namespace KT1::Core::UnitAnim::RadarClip

#endif
