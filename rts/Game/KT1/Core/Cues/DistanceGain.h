/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// KT1 Core/Cues: DistanceGain - how loud a world sound is by its distance from the listener (rr-050). Sound only.
//   PARITY: the original's sound settings (SupCom.xgs), its two "Distance" volume curves: points in map units and centibels, straight
//   between them. Every weapon bank uses the first; the impact, explosion and destruction banks the second.

#ifndef KT1_CORE_CUES_DISTANCE_GAIN_H
#define KT1_CORE_CUES_DISTANCE_GAIN_H

#include <cmath>
#include <cstddef>
#include <iterator>

namespace KT1::Core::Cues {

enum class SoundCurve : unsigned char { Weapon, Blast };

struct CurvePoint { float distance, centibels; };

inline constexpr CurvePoint WEAPON_CURVE[] = {{0.0f, -11.0f}, {543.0f, -1049.6f}, {2506.2f, -1560.4f}, {4565.8f, -2500.0f}, {6501.2f, -9600.0f}};
inline constexpr CurvePoint BLAST_CURVE[] = {
	{0.0f, 30.1f}, {87.2f, -5.0f}, {326.7f, -648.1f}, {3101.7f, -2800.0f}, {4863.5f, -4145.8f}, {6129.0f, -9600.0f}};

// past the last point its value holds (-96 dB: silent)
template<std::size_t N>
constexpr float Centibels(const CurvePoint (&curve)[N], float distance) {
	if (!(distance > curve[0].distance)) return curve[0].centibels;
	for (std::size_t i = 1; i < N; ++i) {
		if (distance > curve[i].distance) continue;
		const float t = (distance - curve[i - 1].distance) / (curve[i].distance - curve[i - 1].distance);
		return curve[i - 1].centibels + t * (curve[i].centibels - curve[i - 1].centibels);
	}
	return curve[N - 1].centibels;
}

// the factor on a source's gain; mapUnits: listener to sound
inline float DistanceGain(SoundCurve curve, float mapUnits) {
	const float cb = curve == SoundCurve::Blast ? Centibels(BLAST_CURVE, mapUnits) : Centibels(WEAPON_CURVE, mapUnits);
	return std::pow(10.0f, cb / 2000.0f);
}

} // namespace KT1::Core::Cues

#endif
