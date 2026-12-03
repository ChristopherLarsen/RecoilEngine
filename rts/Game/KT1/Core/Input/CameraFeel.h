/* This file is part of the Recoil engine (GPL v2 or later), see LICENSE.html */
// The camera's UI side (LuaUI/Widgets/cam_kardashev.lua, config/camera.lua CAM, lib/strat_zoom.lua, farview_fade.lua): limits,
// zoom keys, the eased turn and the far-view fades. No engine include.

#ifndef KT1_CORE_INPUT_CAMERA_FEEL_H
#define KT1_CORE_INPUT_CAMERA_FEEL_H

#include <algorithm>
#include <cmath>
#include <numbers>

namespace KT1::Core::Input {

// config/camera.lua CAM; the widget's own numbers, the build's values replace them
struct CamValues {
	float fovLongTan = 0.55f;             // DESIGN (2026-11-10)
	float limitFactor = 1.2f;             // DESIGN (2026-11-10)
	float limitMargin = 4.0f;             // DESIGN (2026-11-10): map units
	float keyShare = 0.03f, keyShareFast = 0.1f;   // DESIGN (2026-11-10): of the zoom range a key press
};
inline constexpr float ELMOS_A_UNIT = 8.0f;        // REQ OUT-0001

struct CamLimits { float fov = 0, margin = 1, dMax = 0; };   // fov: degrees
inline float TanV(const CamValues& v, float width, float height) { return v.fovLongTan * height / std::max({width, height, 1.0f}); }   // CAM-001 R1
inline CamLimits LimitsOf(const CamValues& v, float width, float height, float mapX, float mapZ) {
	constexpr float HALF_TURN = 180.0f;   // DESIGN: degrees
	const float tanV = TanV(v, width, height), side = std::max(mapX, mapZ) / ELMOS_A_UNIT;
	const float tanH = v.fovLongTan * width / std::max({width, height, 1.0f});
	CamLimits out;
	out.fov = 2.0f * std::atan(tanV) * HALF_TURN / std::numbers::pi_v<float>;
	out.margin = v.limitFactor * (side + v.limitMargin) / side * std::min(1.0f, tanH / tanV);   // the controller fits the tighter axis; R5 fixes zoom_max by tan_v
	out.dMax = v.limitFactor * (side + v.limitMargin) / (2.0f * tanV) * ELMOS_A_UNIT;           // CAM-001 R5
	return out;
}
// CAM-002 R3: the target distance after a zoom key (dir -1 in, 1 out)
inline float KeyZoom(const CamValues& v, float dMin, float dMax, float u, int dir, bool fast) {
	const float t = dMin * std::pow(dMax / dMin, u);
	return std::clamp(t + static_cast<float>(dir) * (fast ? v.keyShareFast : v.keyShare) * (dMax - dMin), dMin, dMax);
}

inline float WrapAngle(float a) {
	constexpr float PI = std::numbers::pi_v<float>;
	const float m = std::fmod(a + PI, 2.0f * PI);
	return (m < 0.0f ? m + 2.0f * PI : m) - PI;
}
// one frame of the eased turn: lands exactly on the target and stops
inline float EaseTurn(float now, float target, float dt, float tau) {
	constexpr float END = 0.002f, LONGEST = 0.1f;      // DESIGN: rad, the end margin; s
	const float rest = target - now;
	const float r = tau > 0.0f ? (std::abs(rest) + END) * std::exp(-std::min(dt, LONGEST) / tau) - END : 0.0f;
	return r <= 0.0f ? target : target - (rest > 0.0f ? r : -r);
}

// lib/strat_zoom.lua
inline float Smooth(float t) {
	t = std::clamp(t, 0.0f, 1.0f);
	return t * t * (3.0f - 2.0f * t);     // DESIGN: smoothstep
}
inline float IconAlpha(float d) {
	constexpr float SWITCH = 1040.0f;     // REQ CAM-003 v3: elmos
	return Smooth(d - (SWITCH - 1.0f));
}
inline float FarShare(float d, float fit) {            // K: 0 at play zoom, 1 at the whole-map view
	constexpr float START = 1500.0f;      // PLACEHOLDER: elmos
	return fit <= START ? (d >= fit ? 1.0f : 0.0f) : Smooth((d - START) / (fit - START));
}

// lib/farview_fade.lua
inline float FadeAlpha(float iconA, float k, bool focus) {
	constexpr float FOCUS_FAR = 0.4f;     // DESIGN (2026-10-30)
	const float a = 1.0f - (1.0f - FOCUS_FAR) * std::clamp(iconA, 0.0f, 1.0f);
	return focus ? a : a * (1.0f - std::clamp(k, 0.0f, 1.0f));
}
inline bool FadeShown(float a) { return a >= 0.02f; }  // DESIGN (2026-10-30)
inline float RingWidth(float base, float iconA) { return base * (1.0f + 0.6f * std::clamp(iconA, 0.0f, 1.0f)); }   // DESIGN: 1.6 x far out
inline float LineWidth(float base, float iconA) { return std::min(base, base + (1.0f - base) * std::clamp(iconA, 0.0f, 1.0f)); }

} // namespace KT1::Core::Input

#endif
