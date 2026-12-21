/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// DS-000124: a stored aircraft leaves its carrier from the front of the deck, along the carrier's heading, at its own top
// speed at once (not from the carrier's centre at rest). Flat vectors: the height is the caller's.

#pragma once

namespace KT1::Core::Carry {

struct LaunchPose {
	float x = 0, z = 0;     // where it appears
	float vx = 0, vz = 0;   // its velocity, a frame
	float gx = 0, gz = 0;   // where it flies clear to with no order of its own
};

constexpr float LAUNCH_CLEAR_FRAMES = 60.0f;   // DESIGN: two seconds of flight straight ahead

// (fx, fz): the carrier's flat unit heading; forward: carrier centre to the launch point; speed: elmos a frame
constexpr LaunchPose LaunchFrom(float cx, float cz, float fx, float fz, float forward, float speed)
{
	LaunchPose p;
	p.x = cx + fx * forward;
	p.z = cz + fz * forward;
	p.vx = fx * speed;
	p.vz = fz * speed;
	p.gx = p.x + p.vx * LAUNCH_CLEAR_FRAMES;
	p.gz = p.z + p.vz * LAUNCH_CLEAR_FRAMES;
	return p;
}

} // namespace KT1::Core::Carry
