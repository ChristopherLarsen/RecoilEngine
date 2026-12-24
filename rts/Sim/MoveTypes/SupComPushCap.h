/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

/* SupCom pathing fix (game docs/engine/PATHING-ROOT-CAUSE.md cause 3 and 4): a SupComGroundMoveType unit is moved by its own step
 * and, in the same frame, by the engine collision push. The push is limited so that the step and the push together stay within
 * the original's limit, a multiple of the unit top speed (no visible jump). Included only by SupComGroundMoveType.cpp. */
#ifndef SUPCOM_PUSH_CAP_H
#define SUPCOM_PUSH_CAP_H

#include "Game/KT1/Core/Move/PushCap.h"
#include "System/float3.h"

namespace SupComPushCap {
	using KT1::Core::Move::PushCap::CapPush;         // the limit itself, free of options
	using KT1::Core::Move::PushCap::TOTAL_FRACTION;
	// push: this frame collision push (applied after the step); step: this frame own step; maxSpeed: top speed, elmos per frame
	/// the length a push alone may have
	float Limit(float maxSpeed);
	void Clamp(float3& push, const float3& step, float maxSpeed);
	// mod option supcompushcap (default 1): 0 leaves the push as the engine computes it
	bool On();
	// MOV-021 v1 R4: a unit is in the pushed state while last frame's push exceeds this fraction of its top speed (mod option
	// supcompushclear; default the pack value G0-PATHFOL contact.push_clear_speed_fraction 0.1)
	float PushClearFrac();
	// MOV-021 v1 R1: the push back on a blocked step, as a fraction of top speed (mod option supcompushback; default the
	// original's, PushCap::TICK_SHARE)
	float PushBackFrac();
	// MOV-021 v1 R1: no slide along an obstacle (mod option supcomnoslide, default 1): the engine's own movement no longer takes over
	// a unit refused by a structure
	bool NoSlide();
}

#endif
