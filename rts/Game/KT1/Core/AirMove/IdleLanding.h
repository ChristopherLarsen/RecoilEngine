/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 idle aircraft, 03-013. Heights are elmos, rates per sim frame.

#pragma once

namespace KT1::Core::AirMove {

// Winged aircraft circle back. Hovering aircraft with no order brake where
// they are and cannot fly back to the point where the stop was issued.
inline constexpr bool AtIdlePoint(bool winged, bool emptyQueue, float distance, float turnDistance)
{
	return (!winged && emptyQueue) || distance <= turnDistance;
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

} // namespace KT1::Core::AirMove
