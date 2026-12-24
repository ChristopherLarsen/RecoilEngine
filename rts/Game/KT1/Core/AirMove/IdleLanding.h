/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 idle aircraft, 03-013. Heights are elmos, rates per sim frame.

#pragma once

#include <algorithm>
#include <limits>

#include "Game/KT1/Core/Common/PerStep.h"

namespace KT1::Core::AirMove {

// Winged aircraft circle back. Hovering aircraft with no order brake where
// they are and cannot fly back to the point where the stop was issued.
inline constexpr bool AtIdlePoint(bool winged, bool emptyQueue, float distance, float turnDistance)
{
	return (!winged && emptyQueue) || distance <= turnDistance;
}

// RR-12: an idle hovering aircraft brakes where it is; a goal that a rule keeps for it (a drone called back to its station) is
// flown to all the same, and it comes down only there.
inline constexpr bool HoldsStill(bool idle, bool toSpot, bool emptyQueue, bool ruleGoal)
{
	return idle && !toSpot && emptyQueue && !ruleGoal;
}

// MOV-PAR M-1: the speed (elmos a step) of a winged aircraft lowering onto its idle point `dist` away. It keeps a share of its last
// speed (about 1.5 s to a near stop) and never covers more of the way than it loses, so it slows onto the point. DS-000210: onto
// a chosen spot it keeps its speed until the braking brings it there, so it cannot stop short.
inline constexpr float LandingSpeed(float lastSpeed, float topSpeed, float dist, bool toSpot, int stepsPerSecond)
{
	constexpr float KEEP = 0.95f;         // DESIGN: the share of the speed kept in a step of 30 a second
	constexpr float LEAST_SHARE = 0.1f;   // DESIGN: of the top speed, never stuck at rest
	const float keep = PerStep::Keep(KEEP, stepsPerSecond);
	return std::min(toSpot ? std::max(lastSpeed, topSpeed * LEAST_SHARE) : lastSpeed * keep, dist * (1.0f - keep));
}

// A landing veto also applies to an approach already in progress. DS-000050: a transport hover hold never touches
// down, so the veto (set while cargo is attached) does not stop it lowering to its hover height, as in the original.
inline constexpr bool MayDescend(float delay, bool autoLand, bool dontLand, bool hoverHold = false)
{
	return delay >= 0.0f && autoLand && (!dontLand || hoverHold);
}

enum class IdleDescent { Rate, Decay, Hold };

// MOV-015 R4/R5: the hold interrupts the authored decay curve. The default
// descent speed is a fallback only for aircraft without a decay rate.
inline constexpr IdleDescent DescentProfile(float decay, float holdHeight, float initialHeight)
{
	if (decay <= 0.0f)
		return IdleDescent::Rate;
	return holdHeight > 0.0f && initialHeight > holdHeight ? IdleDescent::Hold : IdleDescent::Decay;
}

enum class Touchdown { Airborne, Retry, Land };

// A mover can coast away from the original spot or arrive after somebody else.
// Check the actual footprint only on the frame it would start blocking.
template<class Clear>
inline Touchdown CheckTouchdown(bool hold, float height, float threshold, Clear clear)
{
	if (hold || height >= threshold)
		return Touchdown::Airborne;
	return clear() ? Touchdown::Land : Touchdown::Retry;
}

// DS-000210: the spot is taken, so look around it, as the original does: square rings two footprints apart, and of the
// first ring with a free spot the one nearest the aircraft. Returns false (x, z unchanged) when none is free.
constexpr int LANDING_SPOTS_TRIED = 900;   // PARITY: Unit::PrepareMove stops after the ring that reaches this many spots

template<class Free>
inline bool FindLandingSpot(float& x, float& z, float unitX, float unitZ, float side, Free free)
{
	const float step = 2.0f * side;   // PARITY: Unit::PrepareMove, twice the longer footprint side
	if (!(step > 0.0f))
		return false;

	int tried = 0;
	for (int ring = 1; tried < LANDING_SPOTS_TRIED; ++ring) {
		float best = std::numeric_limits<float>::infinity();
		float bestX = x, bestZ = z;
		for (int i = -ring; i <= ring; ++i) {
			const int across = (i == -ring || i == ring) ? 1 : 2 * ring;   // whole edges, else only the two ends
			for (int j = -ring; j <= ring; j += across) {
				++tried;
				const float cx = x + i * step, cz = z + j * step;
				const float dx = cx - unitX, dz = cz - unitZ;
				const float d = dx * dx + dz * dz;
				if (d < best && free(cx, cz)) {
					best = d;
					bestX = cx;
					bestZ = cz;
				}
			}
		}
		if (best < std::numeric_limits<float>::infinity()) {
			x = bestX;
			z = bestZ;
			return true;
		}
	}
	return false;
}

// Two landing footprints (centre and half sizes) share ground.
inline constexpr bool SpotsOverlap(float ax, float az, float ahx, float ahz, float bx, float bz, float bhx, float bhz)
{
	const float dx = ax < bx ? bx - ax : ax - bx, dz = az < bz ? bz - az : az - bz;
	return dx < ahx + bhx && dz < ahz + bhz;
}

} // namespace KT1::Core::AirMove
