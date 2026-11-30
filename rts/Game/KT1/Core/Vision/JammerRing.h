/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 core: the jammer range ring (D09, the port of game-build gfx_jammer_ring.lua). Engine-free: the radius a unit
// def draws, the ring's and the ripple's opacity, and the ripple's place in its cycle, from the drawn sim time.
// A ring on the ground at the jamming radius of each selected jammer: bright while on, faint while off; while on and
// Reduce motion is off, a ripple runs outward once every `ripplePeriod` seconds, fading as it grows.

#ifndef KT1_CORE_VISION_JAMMER_RING_H
#define KT1_CORE_VISION_JAMMER_RING_H

#include <array>
#include <cmath>

namespace KT1 {
namespace Core {
namespace Vision {

struct JammerRingLook {
	std::array<float, 3> rgb = {0.55f, 0.85f, 1.00f};   // DESIGN: the shock colour family, apart from weapon range colours
	float onAlpha = 0.6f;                                // DESIGN: the ring while the jammer is on
	float offAlpha = 0.25f;                              // DESIGN: the ring while it is off
	float rippleAlpha = 0.35f;                           // DESIGN: the ripple at its centre, fading to 0 at the ring
	float ripplePeriod = 2.5f;                           // DESIGN: seconds for the ripple to run out to the ring
	float ringWidth = 2.0f;                              // DESIGN: line width, pixels
	float rippleWidth = 1.0f;                            // DESIGN: line width, pixels
	int ringSegments = 96;                               // DESIGN: as the Lua's gl.DrawGroundCircle
	int rippleSegments = 64;                             // DESIGN
	float spcRadiusScale = 8.0f;                         // customParams.spc_jam_radius is in map squares (SPC-006): elmos
};

// The radius drawn for a def (gamedata/fx_unit_fx.lua U.JamRadius): spc_jam_radius (map squares) when above 0, else the
// engine's jamming radius when above 0, else none (0).
inline float JamRadius(float spcRadius, float engineRadius, const JammerRingLook& look) {
	if (spcRadius > 0.0f) return spcRadius * look.spcRadiusScale;
	if (engineRadius > 0.0f) return engineRadius;
	return 0.0f;
}

inline float RingAlpha(bool on, const JammerRingLook& look) { return on ? look.onAlpha : look.offAlpha; }

// The ripple's place in its cycle, 0 (centre) .. 1 (the ring), from the drawn sim time: step + fraction at gameSpeed
// steps a second. The Lua's ((frame + offset) / gameSpeed / period) % 1.
inline float RipplePhase(int step, float stepFraction, float gameSpeed, const JammerRingLook& look) {
	if (gameSpeed <= 0.0f || look.ripplePeriod <= 0.0f) return 0.0f;
	const double t = (static_cast<double>(step) + stepFraction) / gameSpeed / look.ripplePeriod;   // KT1 lint: allow double (draw-only ripple phase)
	const double p = t - std::floor(t);   // KT1 lint: allow double (draw-only ripple phase)
	return static_cast<float>(p);
}

// A ripple to draw: its radius and opacity, or none (alpha 0) while off or with Reduce motion
struct Ripple {
	float radius = 0.0f;
	float alpha = 0.0f;
};
inline Ripple RippleOf(float ringRadius, bool on, bool reduceMotion, float phase, const JammerRingLook& look) {
	if (!on || reduceMotion) return {};
	return {ringRadius * phase, look.rippleAlpha * (1.0f - phase)};
}

} // namespace Vision
} // namespace Core
} // namespace KT1

#endif
