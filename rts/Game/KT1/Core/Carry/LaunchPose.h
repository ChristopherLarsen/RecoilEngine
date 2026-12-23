/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// DS-000124: a stored aircraft leaves its carrier from the front of the deck, along the carrier's heading, at its own top
// speed at once (not from the carrier's centre at rest). Flat vectors: the height is the caller's.

#pragma once

#include "Game/KT1/Core/Common/Rate.h"

namespace KT1::Core::Carry {

struct LaunchPose {
	float x = 0, z = 0;     // where it appears
	float vx = 0, vz = 0;   // its velocity, a frame
	float gx = 0, gz = 0;   // where it flies clear to with no order of its own
};

constexpr float LAUNCH_CLEAR_S = 2.0f;   // DESIGN: flight straight ahead

// (fx, fz): the carrier's flat unit heading; forward: carrier centre to the launch point; speed: elmos a frame
inline LaunchPose LaunchFrom(float cx, float cz, float fx, float fz, float forward, float speed)
{
	LaunchPose p;
	p.x = cx + fx * forward;
	p.z = cz + fz * forward;
	p.vx = fx * speed;
	p.vz = fz * speed;
	const float clear = static_cast<float>(Rate::Steps(LAUNCH_CLEAR_S));
	p.gx = p.x + p.vx * clear;
	p.gz = p.z + p.vz * clear;
	return p;
}

} // namespace KT1::Core::Carry
