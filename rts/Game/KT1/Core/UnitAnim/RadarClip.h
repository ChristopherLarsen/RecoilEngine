/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */
// KT1 DESIGN: the authored mast follows the radar's own emission. RadarRetract is RadarDeploy backwards,
// so a switch mid-stroke reverses the same saved activation clock. The old PM rig keeps Radar.h.

#ifndef KT1_CORE_UNITANIM_RADAR_CLIP_H
#define KT1_CORE_UNITANIM_RADAR_CLIP_H

#include "Game/KT1/Core/UnitAnim/LayerClips.h"
#include "Game/KT1/Core/UnitAnim/Radar.h"

namespace KT1::Core::UnitAnim::RadarClip {

constexpr int UP = 1;   // DESIGN: Y
inline bool Fits(const ClipPlayer::Clip& clip, const RadarSaved& rig) {
	if (!clip.Active() || clip.loop || LayerClips::EndsAtRest(clip)) return false;
	const auto* spin = ClipPlayer::Find(clip, rig.pieces[RD_SPIN], UP, true);
	if (!spin || spin->keys.empty() || spin->keys.back().value != 0.0f) return false;
	for (int i = 0; i < N_RADAR_MAST; ++i)
		if (!ClipPlayer::Find(clip, rig.pieces[i], UP, false)) return false;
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
